// Deja Vu: Done Again — widescreen PC remaster of Deja Vu (NES).
//
// usage: dejavu [ROM] [--scale N] [--save FILE] [--extract-assets] [--config FILE]
//
// ROM        your Deja Vu (USA) dump. You only need it once: the game keeps what it needs from it in
//            dejavu_assets.dat next to the program. Without one the game looks for that file there and
//            here, then for "Deja Vu (USA).nes" here and there (or opens a file picker on Windows).
// --scale    the window's size, in times the picture (default: 3)
// --save     the save file, the game's 8 KB of save RAM (default: saves/dejavu.sav next to the program,
//            or dejavu.sav here if there's one and that isn't there yet).
// --extract-assets  make dejavu_assets.dat from the dump, and stop
// --config   the settings file (default: dejavu.user.ini next to the program, or else dejavu.ini there;
//            with neither, the defaults).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apu.h"
#include "assets.h"
#include "config.h"
#include "funcs.h"
#include "nes_hw.h"
#include "platform.h"
#include "pointer.h"
#include "ppu_render.h"
#include "save_file.h"
#include "text_fixes.h"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commdlg.h>
#endif

enum {
  kSaveCheckFrames = 60,  // how often to see if the save RAM has changed
  kDefaultScale = 3,
  kAudioRate = 48000,
  kFrameCycles = 29780,     // CPU cycles a frame, and half a cycle more
};

#define kDefaultRomName "Deja Vu (USA).nes"

_Static_assert(sizeof(g_nes.sram) == kSaveSize, "the save file is the save RAM");

static uint16_t picture[kScreenWidth * kScreenHeight];
static uint32_t palette_rgb[kPpuColors];
static uint32_t picture_rgb[kScreenWidth * kScreenHeight];
static int16_t audio[4096];
static GameData game_data;
int fix_text;         // the settings' FixText
int mouse_and_touch;  // the settings' MouseAndTouch
static int show_errors;  // playing in a window: an error that stops the game has to be seen

static void draw_picture(void) {
  ppu_render_frame(picture);
}

// Says what stopped the game. Whoever double-clicked the program would never see the console's text.
static void report_error(const char *message) {
  fprintf(stderr, "dejavu: %s\n", message);
  if(show_errors) {
    platform_show_error(message);
  }
}

// Where the program is, from how it was started: "dir/name", or "" if it was only "name".
static void program_dir(const char *argv0, char *dir, size_t size) {
  const char *end = strrchr(argv0, '/');
#ifdef _WIN32
  const char *back = strrchr(argv0, '\\');
  end = back && (!end || back > end) ? back : end;
#endif
  size_t len = end ? (size_t)(end - argv0) + 1 : 0;
  snprintf(dir, size, "%.*s", (int)len, argv0);
}

// Gets the game's data from the dump named, or else the pack or a dump where they are usually kept. A
// dump is kept as a pack next to the program unless a good one is there already. Returns 0, or -1
// after saying why on stderr.
static int load_game_data(const char *rom_path, const char *dir) {
  char pack[1024], err[1200], beside[1024], message[1400];
  snprintf(pack, sizeof(pack), "%s%s", dir, kAssetsPackName);
  AssetsResult beside_program = assets_read(pack, &game_data, err, sizeof(err));
  if(beside_program == kAssetsBad) {
    fprintf(stderr, "dejavu: %s; a dump will replace it\n", err);
  }
  int have_pack = beside_program == kAssetsOk;
  if(rom_path) {
    AssetsResult r = assets_read(rom_path, &game_data, err, sizeof(err));
    if(r != kAssetsOk) {
      snprintf(message, sizeof(message), "%s: this needs your own Deja Vu (USA) ROM", err);
      report_error(message);
      return -1;
    }
  } else if(!have_pack) {
    // Here as well as beside the program, for a pack or a dump someone has moved.
    AssetsResult r = assets_read(kAssetsPackName, &game_data, err, sizeof(err));
    if(r == kAssetsOk) {
      return 0;
    }
    if(r == kAssetsBad) {
      fprintf(stderr, "dejavu: %s; a dump will replace it\n", err);
    }
    snprintf(beside, sizeof(beside), "%s%s", dir, kDefaultRomName);
    r = assets_read(kDefaultRomName, &game_data, err, sizeof(err));
    if(r == kAssetsMissing) {
      r = assets_read(beside, &game_data, err, sizeof(err));
    }
#ifdef _WIN32
    if(r == kAssetsMissing && show_errors) {
      char picked[MAX_PATH] = {0};
      OPENFILENAMEA ofn = {0};
      ofn.lStructSize = sizeof(ofn);
      ofn.lpstrFilter = "NES ROMs (*.nes)\0*.nes\0All Files (*.*)\0*.*\0";
      ofn.lpstrFile = picked;
      ofn.nMaxFile = sizeof(picked);
      ofn.lpstrTitle = "Select Deja Vu (USA) NES ROM";
      ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
      if(GetOpenFileNameA(&ofn)) {
        r = assets_read(picked, &game_data, err, sizeof(err));
      }
    }
#endif
    if(r == kAssetsMissing) {
      snprintf(message, sizeof(message),
               "this needs your own Deja Vu (USA) ROM. Put it next to the program, named \"%s\", and start "
               "the game again; it keeps what it needs in %s. Or name it once: dejavu path/to/rom.nes",
               kDefaultRomName, pack);
      report_error(message);
      return -1;
    }
    if(r == kAssetsBad) {
      report_error(err);
      return -1;
    }
  }
  if(!have_pack) {
    // Not being able to write it costs nothing but needing the dump next time.
    if(assets_write_pack(pack, &game_data, err, sizeof(err))) {
      fprintf(stderr, "dejavu: %s\n", err);
    } else {
      printf("dejavu: kept the game's data in %s; you don't need the ROM from now on\n", pack);
    }
  }
  return 0;
}

// The settings, from the file named, or else dejavu.user.ini or dejavu.ini next to the program. Only a
// file named and not there is an error: the game has its defaults. Returns 0, or -1 after saying why.
static int load_settings(const char *path, const char *dir) {
  DvConfig config = {.fix_bugs = 1, .fix_text = 1, .mouse_and_touch = 1};
  char err[1200], name[1100];
  if(path) {
    if(config_read(path, &config, err, sizeof(err))) {
      report_error(err);
      return -1;
    }
  } else {
    snprintf(name, sizeof(name), "%s%s", dir, "dejavu.user.ini");
    if(config_read(name, &config, err, sizeof(err))) {
      snprintf(name, sizeof(name), "%s%s", dir, "dejavu.ini");
      config_read(name, &config, err, sizeof(err));
    }
  }
  g_fix_bugs = config.fix_bugs;
  fix_text = config.fix_text;
  mouse_and_touch = config.mouse_and_touch;
  return 0;
}

// Where the save goes unless --save says: a folder of its own next to the program. A dejavu.sav here,
// from before there was one, stays in use until there's a save in the folder.
static const char *default_save_path(const char *dir) {
  static char path[1024];
  snprintf(path, sizeof(path), "%ssaves", dir);
  char file[1100];
  snprintf(file, sizeof(file), "%s/dejavu.sav", path);
  FILE *f = fopen(file, "rb");
  if(!f && (f = fopen("dejavu.sav", "rb"))) {
    fclose(f);
    return "dejavu.sav";
  }
  if(f) {
    fclose(f);
  }
  save_file_make_dir(path);  // if it can't be made, the first write says so
  snprintf(path, sizeof(path), "%.1000s", file);
  return path;
}

// Says what went wrong with the save file; the game carries on, and the next try may work.
static void update_save(const char *path) {
  char err[1200];
  if(save_file_update(path, g_nes.sram, err, sizeof(err))) {
    fprintf(stderr, "dejavu: %s\n", err);
  }
}

static void usage(FILE *f) {
  fprintf(f, "usage: dejavu [ROM] [--scale N] [--save FILE] [--extract-assets] [--config FILE]\n"
             "keys: arrows, X = A, Z = B, Enter = Start, right Shift = Select; or a game controller\n");
}

int main(int argc, char **argv) {
  const char *rom_path = NULL, *save_path = NULL, *config_path = NULL;
  int scale = kDefaultScale, extract_only = 0;
  for(int i = 1; i < argc; i++) {
    const char *arg = argv[i];
    if(!strcmp(arg, "--help")) {
      usage(stdout);
      return 0;
    }
    if(!strcmp(arg, "--extract-assets")) {
      extract_only = 1;
    } else if(arg[0] != '-') {
      rom_path = arg;
    } else if(i + 1 >= argc) {
      usage(stderr);
      return 2;
    } else if(!strcmp(arg, "--scale")) {
      scale = atoi(argv[++i]);
    } else if(!strcmp(arg, "--save")) {
      save_path = argv[++i];
    } else if(!strcmp(arg, "--config")) {
      config_path = argv[++i];
    } else {
      usage(stderr);
      return 2;
    }
  }
  if(scale < 1) {
    usage(stderr);
    return 2;
  }

  show_errors = !extract_only;

  char dir[1024];
  program_dir(argv[0], dir, sizeof(dir));
  if(load_settings(config_path, dir)) {
    return 1;
  }
  if(load_game_data(rom_path, dir)) {
    return 1;
  }
  if(extract_only) {
    return 0;
  }
  g_pointer_on = mouse_and_touch;

  if(fix_text) {  // after the pack is written: it stays the player's own data
    char fix_err[256];
    if(text_fixes_apply(game_data.prg, fix_err, sizeof(fix_err)) < 0) {
      report_error(fix_err);
      return 1;
    }
  }
  if(dv_boot(game_data.prg, game_data.chr)) {
    report_error("can't start the game's coroutine");
    return 1;
  }
  if(!save_path) {
    save_path = default_save_path(dir);
  }
  char err[1200];
  if(save_file_load(save_path, g_nes.sram, err, sizeof(err))) {
    report_error(err);
    return 1;
  }
  emu_set_frame_hook(draw_picture);
  ppu_make_palette(palette_rgb);
  if(platform_open(scale)) {
    report_error("can't open the window");
    return 1;
  }
  usage(stdout);
  platform_open_audio(kAudioRate);
  if(g_pointer_on) {
    printf("mouse: left = A, right = B; Esc lets the mouse go, and a click takes it back\n");
    platform_capture_mouse();
  }
  apu_reset(kAudioRate, audio, sizeof(audio) / sizeof(audio[0]));

  int status = 0;
  uint8_t pad = 0;
  for(long frame = 0; ; frame++) {
    g_nes.pad[0] = pad | pointer_pad();
    if(emu_run_frame(err, sizeof(err))) {
      char message[1300];
      snprintf(message, sizeof(message), "frame %ld: %s", frame, err);
      report_error(message);
      status = 1;
      break;
    }
    // The driver writes the sound registers in the NMI, at the start of the frame, whatever else the
    // game does in it. (The log can't overflow: the driver writes at most 17 a frame.)
    for(uint32_t i = 0; i < g_nes.apu_count && i < kApuLogMax; i++) {
      apu_write(g_nes.apu_log[i].addr, g_nes.apu_log[i].value);
    }
    g_nes.apu_count = 0;
    apu_run(kFrameCycles + (uint32_t)(frame & 1));
    size_t samples = apu_take_samples();
    platform_queue_audio(audio, samples);
    if(frame % kSaveCheckFrames == 0) {
      update_save(save_path);
    }
    pointer_draw(picture);
    for(int i = 0; i < kScreenWidth * kScreenHeight; i++) {
      picture_rgb[i] = palette_rgb[picture[i] & (kPpuColors - 1)];
    }
    if(!platform_frame(picture_rgb, &pad, NULL)) {
      break;
    }
  }
  update_save(save_path);
  platform_close();
  return status;
}