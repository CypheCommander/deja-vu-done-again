#include <stdlib.h>
#include <math.h>
// The platform on SDL2 (zlib license, not part of this repo: tools/fetch_sdl2.py).
#include "platform.h"

#include <stdio.h>
#include <string.h>

#include "nes_hw.h"
#include "pointer.h"
#include "ppu_render.h"
#include "variables.h"

#define SDL_MAIN_HANDLED
#include <SDL.h>

extern char g_remaster_inv_header[16];
extern char g_remaster_inv_rows[7][16];
extern int g_remaster_coin_value[7];
extern int g_remaster_lit_cmd;
extern int g_remaster_lit_entry;

enum {
  kPictureWidth = 256,
  kPictureHeight = 240,
  kWideWidth = 426,
  kWideOffsetX = (kWideWidth - kPictureWidth) / 2,
  kStickDeadZone = 16000,
  kPadA = 0x01, kPadB = 0x02, kPadSelect = 0x04, kPadStart = 0x08,
  kPadUp = 0x10, kPadDown = 0x20, kPadLeft = 0x40, kPadRight = 0x80,
  kAudioChunk = 512,
  kAudioTargetFrames = 3,
  kAudioMaxFrames = 10,
  kPointerChrAddress = 3 * 0x400 + 0x3A0,
};

static const double kFramesPerSecond = 60.0988;

static SDL_Window *window;
static SDL_Renderer *renderer;
static SDL_Texture *texture;
static SDL_Texture *cursor_texture;
static SDL_Texture *custom_notepad_tex;
static SDL_Texture *custom_typewriter_tex;
static SDL_Texture *custom_bullet_tex;
static SDL_GameController *controller;
static Uint64 next_frame;
static SDL_AudioDeviceID audio;
static unsigned audio_rate;
static int audio_started;
static int mouse_captured;
static int layout_mode;
static int wide_cursor_x = kWideWidth / 2;
static int wide_cursor_y = kPictureHeight / 2;
static int wide_cursor_seen = 0;
static int mouse_moved_this_frame = 0;
static Uint32 window_open_ticks = 0;
static Uint32 title_entered_ticks = 0;
static int title_skip_pulse = 0;
static int title_wait_release = 0;
static int mouse_a_pulse = 0;
static int text_dismiss_cooldown = 0;
static uint8_t prev_inv_page_guard = 0xFF;

static int selected_inv_page = -1;
static int selected_inv_row = -1;

static const SDL_Rect kSrcScene    = { 16,  32, 112, 112 };
static const SDL_Rect kSrcCommands = { 16, 156, 224,  76 };

static const SDL_Rect kDstScene    = {  0,   0, 240, 240 };
static const SDL_Rect kDstInv      = {234,   0, 192, 171 };
static const SDL_Rect kDstCommands = {234, 172, 192,  68 };

static const SDL_Rect kSrcDialogLeft  = {  0,  0, 112, 240 };
static const SDL_Rect kSrcDialogRight = {112,  0, 144, 240 };
static const SDL_Rect kDstDialogLeft  = {  0,  0, 112, 240 };
static const SDL_Rect kDstDialogRight = {230,  0, 196, 240 };

static const uint8_t kFont5x7[][5] = {
  [' ' - 32] = {0x00,0x00,0x00,0x00,0x00},
  ['!' - 32] = {0x00,0x00,0x5F,0x00,0x00},
  ['"' - 32] = {0x00,0x07,0x00,0x07,0x00},
  ['#' - 32] = {0x14,0x7F,0x14,0x7F,0x14},
  [36  - 32] = {0x24,0x2A,0x7F,0x2A,0x12},
  ['%' - 32] = {0x23,0x13,0x08,0x64,0x62},
  ['&' - 32] = {0x36,0x49,0x55,0x22,0x50},
  [39  - 32] = {0x00,0x05,0x03,0x00,0x00},
  ['(' - 32] = {0x00,0x1C,0x22,0x41,0x00},
  [')' - 32] = {0x00,0x41,0x22,0x1C,0x00},
  ['*' - 32] = {0x14,0x08,0x3E,0x08,0x14},
  ['+' - 32] = {0x08,0x08,0x3E,0x08,0x08},
  [',' - 32] = {0x00,0x50,0x30,0x00,0x00},
  ['-' - 32] = {0x08,0x08,0x08,0x08,0x08},
  ['.' - 32] = {0x00,0x60,0x60,0x00,0x00},
  ['/' - 32] = {0x20,0x10,0x08,0x04,0x02},
  ['0' - 32] = {0x3E,0x51,0x49,0x45,0x3E},
  ['1' - 32] = {0x00,0x42,0x7F,0x40,0x00},
  ['2' - 32] = {0x42,0x61,0x51,0x49,0x46},
  ['3' - 32] = {0x21,0x41,0x45,0x4B,0x31},
  ['4' - 32] = {0x18,0x14,0x12,0x7F,0x10},
  ['5' - 32] = {0x27,0x45,0x45,0x45,0x39},
  ['6' - 32] = {0x3C,0x4A,0x49,0x49,0x30},
  ['7' - 32] = {0x01,0x71,0x09,0x05,0x03},
  ['8' - 32] = {0x36,0x49,0x49,0x49,0x36},
  ['9' - 32] = {0x06,0x49,0x49,0x29,0x1E},
  [':' - 32] = {0x00,0x36,0x36,0x00,0x00},
  [';' - 32] = {0x00,0x56,0x36,0x00,0x00},
  ['<' - 32] = {0x08,0x14,0x22,0x41,0x00},
  ['=' - 32] = {0x14,0x14,0x14,0x14,0x14},
  ['>' - 32] = {0x00,0x41,0x22,0x14,0x08},
  ['?' - 32] = {0x02,0x01,0x51,0x09,0x06},
  ['A' - 32] = {0x7E,0x11,0x11,0x11,0x7E},
  ['B' - 32] = {0x7F,0x49,0x49,0x49,0x36},
  ['C' - 32] = {0x3E,0x41,0x41,0x41,0x22},
  ['D' - 32] = {0x7F,0x41,0x41,0x22,0x1C},
  ['E' - 32] = {0x7F,0x49,0x49,0x49,0x41},
  ['F' - 32] = {0x7F,0x09,0x09,0x09,0x01},
  ['G' - 32] = {0x3E,0x41,0x49,0x49,0x7A},
  ['H' - 32] = {0x7F,0x08,0x08,0x08,0x7F},
  ['I' - 32] = {0x00,0x41,0x7F,0x41,0x00},
  ['J' - 32] = {0x20,0x40,0x41,0x3F,0x01},
  ['K' - 32] = {0x7F,0x08,0x14,0x22,0x41},
  ['L' - 32] = {0x7F,0x40,0x40,0x40,0x40},
  ['M' - 32] = {0x7F,0x02,0x0C,0x02,0x7F},
  ['N' - 32] = {0x7F,0x04,0x08,0x10,0x7F},
  ['O' - 32] = {0x3E,0x41,0x41,0x41,0x3E},
  ['P' - 32] = {0x7F,0x09,0x09,0x09,0x06},
  ['Q' - 32] = {0x3E,0x41,0x51,0x21,0x5E},
  ['R' - 32] = {0x7F,0x09,0x19,0x29,0x46},
  ['S' - 32] = {0x46,0x49,0x49,0x49,0x31},
  ['T' - 32] = {0x01,0x01,0x7F,0x01,0x01},
  ['U' - 32] = {0x3F,0x40,0x40,0x40,0x3F},
  ['V' - 32] = {0x1F,0x20,0x40,0x20,0x1F},
  ['W' - 32] = {0x3F,0x40,0x38,0x40,0x3F},
  ['X' - 32] = {0x63,0x14,0x08,0x14,0x63},
  ['Y' - 32] = {0x07,0x08,0x70,0x08,0x07},
  ['Z' - 32] = {0x61,0x51,0x49,0x45,0x43},
};

static void draw_text(int x, int y, const char *str, uint8_t r, uint8_t g, uint8_t b, int scale) {
  SDL_SetRenderDrawColor(renderer, r, g, b, 255);
  for(int i = 0; str[i]; i++) {
    unsigned ch = (unsigned char)str[i];
    if(ch >= 'a' && ch <= 'z') ch -= 32;
    if(ch < 32 || ch > 'Z') ch = ' ';
    const uint8_t *glyph = kFont5x7[ch - 32];
    for(int col = 0; col < 5; col++) {
      uint8_t bits = glyph[col];
      for(int row = 0; row < 7; row++) {
        if(bits & (1 << row)) {
          SDL_Rect px = {x + i * (6 * scale) + col * scale, y + row * scale, scale, scale};
          SDL_RenderFillRect(renderer, &px);
        }
      }
    }
  }
}

static char decode_nes_char(uint8_t t) {
  if(t == 0x7E || t == 0xDE || t == 0xFF || t == 0x16 || t == 0x56) return ' ';
  switch(t) {
    case 0xA1: return '.';
    case 0xD8: return ',';
    case 0xD5: return '"';
    case 0xCD: return 39;
    case 0xD7: return '(';
    case 0xCC: return ')';
    case 0x8B: return '?';
    case 0x8A: return 1;
    case 0xA4: return ',';
    case 0xA5: return '-';
    case 0xCB: return '-';
    case 0xD6: return ':';
    case 0xD9: return '/';
    case 0xDA: return 36;
    default: break;
  }
  if(t >= 0xB1 && t <= 0xCA) return (char)('A' + (t - 0xB1));
  if(t >= 0x80 && t <= 0x89) return (char)('0' + (t - 0x80));
  if(t >= 0x17 && t <= 0x30) return (char)('A' + (t - 0x17));
  if(t >= 0x31 && t <= 0x3A) return (char)('0' + (t - 0x31));
  if(t >= 0x57 && t <= 0x70) return (char)('A' + (t - 0x57));
  if(t >= 0x8B && t <= 0xA4) return (char)('A' + (t - 0x8B));
  switch(t) {
    case 0x3B: return '.';
    case 0x3C: return ',';
    case 0x3D: return 39;
    case 0x3E: return '-';
    case 0x3F: return '!';
    case 0x40: return '?';
    case 0x41: return 36;
    case 0x42: return ':';
    default: return ' ';
  }
}

static void read_rom_name(uint8_t name_idx, char *out, size_t out_size) {
  if(out_size < 9) return;
  const uint8_t *bank2 = g_nes.prg + 2 * 0x4000;
  size_t offset = (0x8D00 - 0x8000) + (size_t)name_idx * 8u;
  int pos = 0;
  for(int i = 0; i < 8; i++) {
    uint8_t b = bank2[offset + (size_t)i];
    if(b == 0xFF) break;
    out[pos++] = decode_nes_char(b);
  }
  while(pos > 0 && out[pos - 1] == ' ') pos--;
  out[pos] = '\0';
}

static void resolve_slot_name(uint8_t slot_val, int page, int row, char *out, size_t out_size) {
  uint8_t item_num = slot_val;
  if(page >= 1) {
    const uint8_t *bank6 = g_nes.prg + 6 * 0x4000;
    const uint8_t *bank7 = g_nes.prg + 7 * 0x4000;
    uint8_t tbl = bank7[(0xC557 - 0xC000) + ((slot_val >> 5) & 0x07)];
    uint8_t obj = (tbl == 3) ? slot_val : (slot_val & 0x1F);
    uint8_t base = bank6[(0xAD70 - 0x8000) + tbl];
    item_num = (uint8_t)(base + obj);
    if(tbl == 3) {
      int grp = -1;
      if((item_num >= 0x3D && item_num <= 0x43) || item_num == 0x49) grp = 0;
      else if(item_num == 0x4A || (item_num >= 0x4F && item_num <= 0x53)) grp = 1;
      else if(item_num == 0x54) grp = 2;
      else if(item_num >= 0x55 && item_num <= 0x57) grp = 3;
      else if(item_num == 0x58 || item_num == 0x59) grp = 4;
      else if(item_num == 0x5A) grp = 5;
      else if(item_num == 0x5B || item_num == 0x5C) grp = 6;
      if(grp >= 0) {
        item_num = bank6[(0xAD22 - 0x8000) + grp];
      }
    }
  }
  read_rom_name(item_num, out, out_size);
  if(page >= 1 && strcmp(out, "COIN") == 0) {
    int c_count = (page >= 2) ? (int)coins : (row >= 0 && row < 7 ? g_remaster_coin_value[row] : 7);
    snprintf(out, out_size, "COIN=%d", c_count);
  } else if(!out[0]) {
    snprintf(out, out_size, "ITEM %02X", item_num);
  }
}

static void resolve_page_header_sync(char *out, size_t out_size) {
  out[0] = '\0';
  if(inventory_page == 0) {
    read_rom_name(0xBE, out, out_size);
    if(!out[0]) snprintf(out, out_size, "ADDRESS");
  } else if(inventory_page == 1) {
    uint8_t c_idx = (uint8_t)(current_container * 2);
    uint8_t c_tbl = container_stack[c_idx];
    uint8_t c_obj = container_stack[c_idx + 1];
    if(c_tbl == 0xFF) {
      read_rom_name(0xBF, out, out_size);
    } else {
      const uint8_t *bank6 = g_nes.prg + 6 * 0x4000;
      uint8_t base = bank6[(0xAD70 - 0x8000) + (c_tbl & 0x07)];
      read_rom_name((uint8_t)(base + c_obj), out, out_size);
    }
    if(!out[0]) snprintf(out, out_size, "COAT");
  } else {
    read_rom_name(0xBD, out, out_size);
    if(!out[0]) snprintf(out, out_size, "GOODS");
  }
}

static int is_slot_selected(int page, int row, uint8_t slot_val) {
  if(g_remaster_lit_cmd == 0x05 || g_remaster_lit_cmd == 0x06) {
    return 0;
  }
  if(page >= 1 && (event_flags[0] & 0x80)) {
    const uint8_t *bank7 = g_nes.prg + 7 * 0x4000;
    uint8_t tbl = bank7[(0xC557 - 0xC000) + ((slot_val >> 5) & 0x07)];
    uint8_t obj = (tbl == 3) ? slot_val : (slot_val & 0x1F);
    if(switch_key[0] == tbl && switch_key[1] == obj) {
      return 1;
    }
  }
  if(selected_inv_page == page && selected_inv_row == row && screen_area == 2) {
    return 1;
  }
  return 0;
}

static void draw_notebook_page_contents(int x0, int y0, int w,
                                        const char *hdr, int page_num,
                                        const char rows[7][24],
                                        const uint8_t row_valid[7],
                                        const uint8_t row_sel[7],
                                        int hovered_row) {
  draw_text(x0 + 44, y0 + 6, hdr, 32, 26, 22, 2);

  char page_str[16];
  snprintf(page_str, sizeof(page_str), "P.%d", page_num);
  draw_text(x0 + w - 42, y0 + 10, page_str, 110, 96, 80, 1);

  for(int row = 0; row < 7; row++) {
    if(!row_valid[row]) {
      continue;
    }
    int row_y = y0 + 34 + row * 19;

    if(row == hovered_row) {
      SDL_Rect hi = {x0 + 41, row_y - 3, w - 60, 13};
      SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
      SDL_SetRenderDrawColor(renderer, 180, 145, 70, 65);
      SDL_RenderFillRect(renderer, &hi);
    }

    SDL_Rect ind_box = {x0 + w - 28, row_y - 1, 9, 9};
    SDL_SetRenderDrawColor(renderer, 46, 38, 32, 255);
    SDL_RenderDrawRect(renderer, &ind_box);
    if(row_sel[row]) {
      SDL_Rect ind_fill = {ind_box.x + 1, ind_box.y + 1, 7, 7};
      SDL_SetRenderDrawColor(renderer, 16, 14, 12, 255);
      SDL_RenderFillRect(renderer, &ind_fill);
    }

    SDL_Rect bullet = {x0 + 44, row_y + 2, 3, 3};
    SDL_SetRenderDrawColor(renderer, 150, 60, 48, 255);
    SDL_RenderFillRect(renderer, &bullet);

    draw_text(x0 + 52, row_y, rows[row], 26, 24, 22, 1);
  }
}

static void render_remastered_notebook(void) {
  static int initialized = 0;
  static int last_page = -1;
  static uint8_t last_container = 0xFF;
  static Uint32 wipe_start = 0;
  static int wipe_dir = 1;
  static char old_hdr[16];
  static int old_page_num = 1;
  static char old_rows[7][24];
  static uint8_t old_valid[7];
  static uint8_t old_sel[7];

  int x0 = kDstInv.x, y0 = kDstInv.y, w = kDstInv.w, h = kDstInv.h;

  char cur_hdr[16] = {0};
  resolve_page_header_sync(cur_hdr, sizeof(cur_hdr));
  int cur_page_num = (int)inventory_page + 1;

  static uint8_t last_selected_slot_val = 0xFF;
  if(selected_inv_page == (int)inventory_page && selected_inv_row >= 0 && selected_inv_row < 7) {
    uint8_t cur_val = address_book[inventory_page * 7 + selected_inv_row];
    if(cur_val == 0xFF || (last_selected_slot_val != 0xFF && cur_val != last_selected_slot_val)) {
      selected_inv_page = -1;
      selected_inv_row = -1;
      last_selected_slot_val = 0xFF;
    } else {
      last_selected_slot_val = cur_val;
    }
  } else {
    last_selected_slot_val = 0xFF;
  }

  int active_lit_row = -1;
  int is_take_or_leave = (g_remaster_lit_cmd == 0x05 || g_remaster_lit_cmd == 0x06);
  if(!is_take_or_leave) {
    for(int row = 0; row < 7; row++) {
      uint8_t slot_val = address_book[inventory_page * 7 + row];
      if(slot_val != 0xFF && is_slot_selected(inventory_page, row, slot_val)) {
        active_lit_row = row;
        break;
      }
    }
  } else {
    for(int row = 0; row < 7; row++) {
      uint8_t slot_val = address_book[inventory_page * 7 + row];
      if(slot_val != 0xFF && is_slot_selected(inventory_page, row, slot_val)) {
        active_lit_row = row;
        break;
      }
    }
  }

  char cur_rows[7][24] = {{0}};
  uint8_t cur_valid[7] = {0};
  uint8_t cur_sel[7] = {0};
  for(int row = 0; row < 7; row++) {
    uint8_t slot_val = address_book[inventory_page * 7 + row];
    if(slot_val != 0xFF) {
      cur_valid[row] = 1;
      cur_sel[row] = (row == active_lit_row) ? 1 : 0;
      resolve_slot_name(slot_val, inventory_page, row, cur_rows[row], sizeof(cur_rows[row]));
    }
  }

  if(!initialized) {
    initialized = 1;
    last_page = (int)inventory_page;
    last_container = current_container;
    memcpy(old_hdr, cur_hdr, sizeof(old_hdr));
    old_page_num = cur_page_num;
    memcpy(old_rows, cur_rows, sizeof(old_rows));
    memcpy(old_valid, cur_valid, sizeof(old_valid));
    memcpy(old_sel, cur_sel, sizeof(old_sel));
  } else if((int)inventory_page != last_page || current_container != last_container) {
    wipe_dir = ((int)inventory_page > last_page || current_container > last_container) ? 1 : -1;
    wipe_start = SDL_GetTicks();
    last_page = (int)inventory_page;
    last_container = current_container;
  }

  if(custom_notepad_tex) {
    SDL_RenderCopy(renderer, custom_notepad_tex, NULL, &kDstInv);
  } else {
    SDL_Rect inv_bg = {x0 + 6, y0, w - 6, h};
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderFillRect(renderer, &inv_bg);

    SDL_Rect paper = {x0 + 15, y0, w - 15, h};
    SDL_SetRenderDrawColor(renderer, 236, 226, 198, 255);
    SDL_RenderFillRect(renderer, &paper);

    SDL_SetRenderDrawColor(renderer, 176, 62, 58, 255);
    SDL_RenderDrawLine(renderer, paper.x + 22, paper.y + 2, paper.x + 22, paper.y + paper.h - 3);
    SDL_RenderDrawLine(renderer, paper.x + 4, paper.y + 25, paper.x + paper.w - 5, paper.y + 25);
    SDL_RenderDrawLine(renderer, paper.x + 4, paper.y + 25, paper.x + paper.w - 5, paper.y + 25);

    for(int r = 0; r < 10; r++) {
      int ry = y0 + 11 + r * 16;
      SDL_Rect hole = {paper.x + 6, ry, 5, 5};
      SDL_SetRenderDrawColor(renderer, 28, 24, 20, 255);
      SDL_RenderFillRect(renderer, &hole);
      SDL_Rect wire_dark = {x0 + 6, ry + 1, 14, 3};
      SDL_SetRenderDrawColor(renderer, 110, 116, 124, 255);
      SDL_RenderFillRect(renderer, &wire_dark);
      SDL_Rect wire_hi = {x0 + 7, ry + 1, 12, 1};
      SDL_SetRenderDrawColor(renderer, 205, 212, 220, 255);
      SDL_RenderFillRect(renderer, &wire_hi);
    }

    for(int row = 0; row < 7; row++) {
      int line_y = y0 + 43 + row * 19;
      SDL_SetRenderDrawColor(renderer, 130, 162, 196, 255);
      SDL_RenderDrawLine(renderer, paper.x + 26, line_y, paper.x + paper.w - 8, line_y);
    }
  }

  int hovered_row = -1;
  if(wide_cursor_x >= kDstInv.x && wide_cursor_x < kDstInv.x + kDstInv.w &&
     wide_cursor_y >= y0 + 27 && wide_cursor_y < y0 + 160) {
    hovered_row = (wide_cursor_y - (y0 + 27)) / 19;
  }

  const Uint32 kWipeDurationMs = 180;
  Uint32 elapsed = (wipe_start != 0) ? (SDL_GetTicks() - wipe_start) : kWipeDurationMs;

  if(wipe_start != 0 && elapsed < kWipeDurationMs) {
    int page_x = x0 + 38;
    int page_y = y0;
    int page_w = w - 38;
    int page_h = h;
    int wipe_px = (int)((elapsed * (Uint32)page_w) / kWipeDurationMs);

    SDL_Rect old_clip, new_clip;
    int seam_x;
    if(wipe_dir >= 0) {
      // Forward page turn: new page wipes in from right to left
      seam_x = page_x + page_w - wipe_px;
      old_clip = (SDL_Rect){page_x, page_y, page_w - wipe_px, page_h};
      new_clip = (SDL_Rect){seam_x, page_y, wipe_px, page_h};
    } else {
      // Backward page turn: new page wipes in from left to right
      seam_x = page_x + wipe_px;
      new_clip = (SDL_Rect){page_x, page_y, wipe_px, page_h};
      old_clip = (SDL_Rect){seam_x, page_y, page_w - wipe_px, page_h};
    }

    if(old_clip.w > 0) {
      SDL_RenderSetClipRect(renderer, &old_clip);
      draw_notebook_page_contents(x0, y0, w, old_hdr, old_page_num, old_rows, old_valid, old_sel, -1);
    }
    if(new_clip.w > 0) {
      SDL_RenderSetClipRect(renderer, &new_clip);
      draw_notebook_page_contents(x0, y0, w, cur_hdr, cur_page_num, cur_rows, cur_valid, cur_sel, hovered_row);
    }
    SDL_RenderSetClipRect(renderer, NULL);

    // Subtle page-turn crease / shadow line at the wipe edge
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 90, 74, 56, 140);
    SDL_RenderDrawLine(renderer, seam_x, page_y + 2, seam_x, page_y + page_h - 3);
    SDL_SetRenderDrawColor(renderer, 252, 246, 228, 180);
    SDL_RenderDrawLine(renderer, seam_x + (wipe_dir >= 0 ? 1 : -1), page_y + 2, seam_x + (wipe_dir >= 0 ? 1 : -1), page_y + page_h - 3);
  } else {
    wipe_start = 0;
    memcpy(old_hdr, cur_hdr, sizeof(old_hdr));
    old_page_num = cur_page_num;
    memcpy(old_rows, cur_rows, sizeof(old_rows));
    memcpy(old_valid, cur_valid, sizeof(old_valid));
    memcpy(old_sel, cur_sel, sizeof(old_sel));
    draw_notebook_page_contents(x0, y0, w, cur_hdr, cur_page_num, cur_rows, cur_valid, cur_sel, hovered_row);
  }
}

static void render_remastered_commands(void) {
  static int saved_nib_r = 0;
  static int saved_nib_col = 0;
  if(split_nametable == 0 && text_window_drawn == 0) {
    saved_nib_r = 0;
    saved_nib_col = 0;
  }
  if(split_nametable != 0 || text_window_drawn != 0) {
    int x0 = kDstCommands.x, y0 = kDstCommands.y, w = kDstCommands.w, h = kDstCommands.h;

    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_Rect cmd_bg = {x0 + 6, y0, w - 6, h}; SDL_RenderFillRect(renderer, &cmd_bg);

    SDL_Rect card = {x0 + 6, y0, w - 6, h};
    SDL_SetRenderDrawColor(renderer, 236, 226, 198, 255);
    SDL_RenderFillRect(renderer, &card);

    SDL_SetRenderDrawColor(renderer, 96, 132, 168, 255);
    SDL_RenderDrawRect(renderer, &card);
    SDL_SetRenderDrawColor(renderer, 176, 62, 58, 255);
    SDL_RenderDrawLine(renderer, card.x + 4, card.y + 2, card.x + card.w - 5, card.y + 2);
    SDL_RenderDrawLine(renderer, card.x + 4, card.y + 4, card.x + card.w - 5, card.y + 4);

    for(int r = 0; r < 4; r++) {
      int line_y = card.y + 8 + r * 14;
      SDL_SetRenderDrawColor(renderer, 130, 162, 196, 255);
      SDL_RenderDrawLine(renderer, card.x + 10, line_y + 10, card.x + card.w - 10, line_y + 10);

      char line[53];
      int pos = 0;
      int last_non_space = -1;
      for(int c = 0; c < 26 && pos < 51; c++) {
        uint8_t tile = text_window[26 + r * 52 + c];
        char ch = (tile == 0x7E || tile == 0xDE || tile == 0xFF) ? ' ' : decode_nes_char(tile);
        if(ch == 1) {
          line[pos++] = '!';
          line[pos++] = '!';
          last_non_space = pos - 1;
        } else {
          line[pos++] = ch;
          if(ch != ' ') last_non_space = pos - 1;
        }
      }
      line[last_non_space + 1] = '\0';
      if(line[0]) {
        draw_text(card.x + 12, line_y, line, 26, 24, 22, 1);
      }
    }

    // Live typewriter carriage/nib tracking:
    int last_text_r = 0;
    int has_any_text = 0;
    for(int r = 0; r < 4; r++) {
      for(int c = 0; c < 26; c++) {
        uint8_t t = text_window[26 + r * 52 + c];
        if(t != 0x7E && t != 0xDE && t != 0xFF && t != 0x16 && t != 0x56) {
          last_text_r = r;
          has_any_text = 1;
          break;
        }
      }
    }

    int target_r = last_text_r;
    int visual_col = 0;
    int eng_r = (int)text_row;
    if(eng_r < 0) eng_r = 0;
    if(eng_r > 3) eng_r = 3;

    if(!has_any_text) {
      target_r = saved_nib_r;
      visual_col = saved_nib_col;
    } else if(text_window_drawn != 0 && eng_r > last_text_r) {
      target_r = eng_r;
      visual_col = 0;
      saved_nib_r = target_r;
      saved_nib_col = visual_col;
    } else {
      int end_c = 0;
      for(int c = 0; c < 26; c++) {
        uint8_t t = text_window[26 + target_r * 52 + c];
        if(t != 0x7E && t != 0xDE && t != 0xFF && t != 0x16 && t != 0x56) {
          end_c = c + 1;
        }
      }
      for(int c = 0; c < end_c; c++) {
        uint8_t tile = text_window[26 + target_r * 52 + c];
        visual_col += (tile == 0x8A) ? 2 : 1;
      }
      saved_nib_r = target_r;
      saved_nib_col = visual_col;
    }

    int nib_x = card.x + 12 + visual_col * 6;
    int nib_y = card.y + 12 + target_r * 16 + 8;
    if(nib_x > card.x + card.w - 16) nib_x = card.x + card.w - 16;

    // Subtle vertical bob while actively typing
    int bob = (!text_fast && text_window_drawn != 0 && ((SDL_GetTicks() / 60) % 2 == 0)) ? -1 : 0;

    if(custom_typewriter_tex) {
      SDL_Rect dst_tw = {nib_x - 2, nib_y + bob - 1, 10, 10};
      SDL_RenderCopy(renderer, custom_typewriter_tex, NULL, &dst_tw);
    } else {
      // Built-in noir metallic typewriter typebar / fountain nib matching the parchment UI
      SDL_Rect base = {nib_x, nib_y + bob + 4, 7, 4};
      SDL_SetRenderDrawColor(renderer, 58, 62, 70, 255);
      SDL_RenderFillRect(renderer, &base);
      SDL_SetRenderDrawColor(renderer, 26, 24, 22, 255);
      SDL_RenderDrawRect(renderer, &base);

      // Tapered silver/steel nib tip pointing up toward the active character
      SDL_SetRenderDrawColor(renderer, 198, 204, 212, 255);
      SDL_RenderDrawLine(renderer, nib_x + 1, nib_y + bob + 3, nib_x + 5, nib_y + bob + 3);
      SDL_RenderDrawLine(renderer, nib_x + 2, nib_y + bob + 2, nib_x + 4, nib_y + bob + 2);
      SDL_RenderDrawPoint(renderer, nib_x + 3, nib_y + bob + 1);

      // Crimson ink accent dot on the nib
      SDL_SetRenderDrawColor(renderer, 176, 62, 58, 255);
      SDL_RenderDrawPoint(renderer, nib_x + 3, nib_y + bob + 3);
    }

    // Blinking crimson continue triangle at bottom-right when a page finishes typing
    if((SDL_GetTicks() / 300) % 2 == 0) {
      int ax = card.x + card.w - 16;
      int ay = card.y + card.h - 11;
      SDL_SetRenderDrawColor(renderer, 176, 62, 58, 255);
      for(int row = 0; row < 4; row++) {
        SDL_RenderDrawLine(renderer, ax + row, ay + row, ax + 6 - row, ay + row);
      }
    }
    return;
  }

  int x0 = kDstCommands.x, y0 = kDstCommands.y, w = kDstCommands.w, h = kDstCommands.h;

  SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
  SDL_Rect cmd_bg = {x0 + 6, y0, w - 6, h}; SDL_RenderFillRect(renderer, &cmd_bg);

  SDL_Rect card = {x0 + 6, y0, w - 6, h};
  SDL_SetRenderDrawColor(renderer, 236, 226, 198, 255);
  SDL_RenderFillRect(renderer, &card);

  SDL_SetRenderDrawColor(renderer, 96, 132, 168, 255);
  SDL_RenderDrawRect(renderer, &card);

  int col_w = card.w / 4;
  int row_h = card.h / 4;

  for(int c = 1; c < 4; c++) {
    SDL_RenderDrawLine(renderer, card.x + c * col_w, card.y, card.x + c * col_w, card.y + card.h - 1);
  }
  for(int r = 1; r < 4; r++) {
    SDL_RenderDrawLine(renderer, card.x, card.y + r * row_h, card.x + 2 * col_w, card.y + r * row_h);
  }
  SDL_RenderDrawLine(renderer, card.x + 2 * col_w, card.y + row_h, card.x + 3 * col_w, card.y + row_h);
  SDL_RenderDrawLine(renderer, card.x + 3 * col_w, card.y + 2 * row_h, card.x + card.w - 1, card.y + 2 * row_h);
  SDL_RenderDrawLine(renderer, card.x + 3 * col_w, card.y + 3 * row_h, card.x + card.w - 1, card.y + 3 * row_h);

  struct CmdCell { const char *label; int col; int row; uint8_t cmd_id; };
  static const struct CmdCell kCells[] = {
    {"EXAM.", 0, 0, 0x00},
    {"SPEAK", 0, 1, 0x01},
    {"HIT",   0, 2, 0x02},
    {"OPEN",  1, 0, 0x03},
    {"CLOSE", 0, 3, 0x04},
    {"TAKE",  1, 1, 0x05},
    {"LEAVE", 1, 2, 0x06},
    {"USE",   1, 3, 0x07},
    {"SELF",  3, 2, 0x08},
    {"SAVE",  3, 3, 0x09},
    {"MOVE",  2, 0, 0x0A},
  };

  for(int i = 0; i < (int)(sizeof(kCells) / sizeof(kCells[0])); i++) {
    int cx = card.x + kCells[i].col * col_w;
    int cy = card.y + kCells[i].row * row_h;
    int cw = (kCells[i].col == 3) ? (card.w - 3 * col_w) : col_w;

    if(wide_cursor_x >= cx && wide_cursor_x < cx + cw &&
       wide_cursor_y >= cy && wide_cursor_y < cy + row_h) {
      SDL_Rect hi = {cx + 1, cy + 1, cw - 2, row_h - 2};
      SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
      SDL_SetRenderDrawColor(renderer, 180, 145, 70, 65);
      SDL_RenderFillRect(renderer, &hi);
    }

    SDL_Rect box = {cx + 3, cy + 4, 8, 8};
    SDL_SetRenderDrawColor(renderer, 46, 38, 32, 255);
    SDL_RenderDrawRect(renderer, &box);
    if(g_remaster_lit_cmd == (int)kCells[i].cmd_id) {
      SDL_Rect fill = {box.x + 1, box.y + 1, 6, 6};
      SDL_SetRenderDrawColor(renderer, 16, 14, 12, 255);
      SDL_RenderFillRect(renderer, &fill);
    }
    draw_text(cx + 13, cy + 5, kCells[i].label, 26, 24, 22, 1);
  }

  int ex_x = card.x + 2 * col_w + 4;
  int ex_y = card.y + row_h + 3;
  int ex_w = col_w - 8;
  int ex_h = row_h * 3 - 6;
  SDL_Rect exit_bg = {ex_x, ex_y, ex_w, ex_h};
  SDL_SetRenderDrawColor(renderer, 142, 136, 114, 255);
  SDL_RenderFillRect(renderer, &exit_bg);
  SDL_SetRenderDrawColor(renderer, 64, 58, 48, 255);
  SDL_RenderDrawRect(renderer, &exit_bg);

  int freq[256] = {0};
  uint8_t bg_tile = 0x00;
  int max_count = 0;
  for(int tr = 0; tr < 5; tr++) {
    for(int tc = 0; tc < 5; tc++) {
      uint8_t t = g_nes.ciram[(23 + tr) * 32 + (17 + tc)];
      int c = ++freq[t];
      if(c > max_count) {
        max_count = c;
        bg_tile = t;
      }
    }
  }

  int inner_x = ex_x + 2;
  int inner_y = ex_y + 2;
  int inner_w = ex_w - 4;
  int inner_h = ex_h - 4;
  for(int tr = 0; tr < 5; tr++) {
    for(int tc = 0; tc < 5; tc++) {
      uint8_t t = g_nes.ciram[(23 + tr) * 32 + (17 + tc)];
      if(t != bg_tile && t != 0xFF && t != 0x90 && t != 0xA0) {
        int tx0 = inner_x + tc * inner_w / 5;
        int ty0 = inner_y + tr * inner_h / 5;
        int tx1 = inner_x + (tc + 1) * inner_w / 5;
        int ty1 = inner_y + (tr + 1) * inner_h / 5;
        SDL_Rect tile_rect = {tx0, ty0, tx1 - tx0, ty1 - ty0};
        SDL_SetRenderDrawColor(renderer, 36, 86, 158, 255);
        SDL_RenderFillRect(renderer, &tile_rect);
        SDL_SetRenderDrawColor(renderer, 236, 226, 198, 255);
        SDL_RenderDrawRect(renderer, &tile_rect);
      }
    }
  }

  int nx0 = card.x + 3 * col_w;
  int ny0 = card.y;
  int nw = card.w - 3 * col_w;

  SDL_Rect prev_box = {nx0 + 6, ny0 + 3, 8, 8};
  SDL_Rect next_box = {nx0 + nw - 14, ny0 + 3, 8, 8};
  SDL_SetRenderDrawColor(renderer, 46, 38, 32, 255);
  SDL_RenderDrawRect(renderer, &prev_box);
  SDL_RenderDrawRect(renderer, &next_box);
  if(g_remaster_lit_cmd == 0x0B) {
    SDL_Rect f = {prev_box.x + 1, prev_box.y + 1, 6, 6};
    SDL_SetRenderDrawColor(renderer, 16, 14, 12, 255);
    SDL_RenderFillRect(renderer, &f);
  }
  if(g_remaster_lit_cmd == 0x0C) {
    SDL_Rect f = {next_box.x + 1, next_box.y + 1, 6, 6};
    SDL_SetRenderDrawColor(renderer, 16, 14, 12, 255);
    SDL_RenderFillRect(renderer, &f);
  }

  SDL_Rect bk_l = {nx0 + nw / 2 - 9, ny0 + 3, 9, 13};
  SDL_Rect bk_r = {nx0 + nw / 2,     ny0 + 3, 9, 13};
  SDL_SetRenderDrawColor(renderer, 250, 246, 234, 255);
  SDL_RenderFillRect(renderer, &bk_l);
  SDL_RenderFillRect(renderer, &bk_r);
  SDL_SetRenderDrawColor(renderer, 46, 38, 32, 255);
  SDL_RenderDrawRect(renderer, &bk_l);
  SDL_RenderDrawRect(renderer, &bk_r);

  draw_text(nx0 + 6, ny0 + 13, "<", 26, 24, 22, 1);
  draw_text(nx0 + nw - 12, ny0 + 13, ">", 26, 24, 22, 1);
  draw_text(nx0 + (nw - 24) / 2, ny0 + 22, "NOTE", 26, 24, 22, 1);
}

static int detect_layout_mode(void) {
  if(g_nes.split_on) {
    return 1;
  }
  // Scan rows 15..26 of CIRAM for "FILE" (works regardless of exact row or CHR bank)
  for(int r = 15; r <= 26; r++) {
    char line[33];
    for(int c = 0; c < 32; c++) {
      line[c] = decode_nes_char(g_nes.ciram[r * 32 + c]);
    }
    line[32] = '\0';
    if(strstr(line, "FILE") != NULL) {
      return 3;
    }
  }
  // Also detect Title / File Select via the bullet cursor sprite in OAM (x: 115..160, y: 140..215)
  for(int i = 0; i < 64; i++) {
    uint8_t sy = g_nes.oam[i * 4 + 0];
    uint8_t sx = g_nes.oam[i * 4 + 3];
    if(sx >= 115 && sx <= 160 && sy >= 140 && sy <= 215) {
      return 3;
    }
  }
  int blank_right = 0;
  int blank_left = 0;
  for(int r = 6; r <= 12; r++) {
    uint8_t tr = g_nes.ciram[r * 32 + 24];
    uint8_t tl = g_nes.ciram[r * 32 + 2];
    if(tr == 0xFF || tr == 0x90 || tr == 0xA0) {
      blank_right++;
    }
    if(tl == 0xFF || tl == 0x90 || tl == 0xA0) {
      blank_left++;
    }
  }
  return (blank_right >= 5 && blank_left < 5) ? 2 : 0;
}


static void draw_bullet_icon(int x, int y, int w, int h) {
  if(custom_bullet_tex) {
    SDL_Rect dst = {x, y, w, h};
    SDL_RenderCopy(renderer, custom_bullet_tex, NULL, &dst);
    return;
  }
  // Built-in noir brass .38 cartridge sprite (replaceable via assets/ui/bullet_cursor.bmp)
  int rim_w = 3;
  int case_w = w - rim_w - 6;
  if(case_w < 6) case_w = 6;
  int body_y = y + 2;
  int body_h = h - 4;

  // Cartridge rim (left)
  SDL_Rect rim = {x, body_y - 1, rim_w, body_h + 2};
  SDL_SetRenderDrawColor(renderer, 184, 142, 52, 255);
  SDL_RenderFillRect(renderer, &rim);

  // Brass casing
  SDL_Rect casing = {x + rim_w + 1, body_y, case_w, body_h};
  SDL_SetRenderDrawColor(renderer, 218, 174, 72, 255);
  SDL_RenderFillRect(renderer, &casing);
  SDL_SetRenderDrawColor(renderer, 248, 224, 138, 255);
  SDL_RenderDrawLine(renderer, casing.x, casing.y + 1, casing.x + casing.w - 1, casing.y + 1);
  SDL_SetRenderDrawColor(renderer, 146, 108, 34, 255);
  SDL_RenderDrawLine(renderer, casing.x, casing.y + casing.h - 1, casing.x + casing.w - 1, casing.y + casing.h - 1);

  // Copper/lead bullet nose (right)
  int tip_x = casing.x + casing.w;
  SDL_Rect nose1 = {tip_x, body_y + 1, 3, body_h - 2};
  SDL_SetRenderDrawColor(renderer, 186, 104, 56, 255);
  SDL_RenderFillRect(renderer, &nose1);
  SDL_Rect nose2 = {tip_x + 3, body_y + 2, 2, body_h - 4};
  SDL_SetRenderDrawColor(renderer, 214, 136, 82, 255);
  SDL_RenderFillRect(renderer, &nose2);
}

static void render_remastered_title_screen(void) {
  // Mask the entire widescreen canvas black so no original NES save-select tiles bleed through
  SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
  SDL_RenderClear(renderer);

  // Left side: full un-sliced "Deja Vu" logo and whiskey glass + revolver table art
  static const SDL_Rect kSrcTitleLogo  = {  8,  16, 160, 104 };
  static const SDL_Rect kDstTitleLogo  = { 14,  12, 184, 120 };
  // Crop table width to 116px (x: 8..124) so it excludes the old NES bullet sprite at x=128
  static const SDL_Rect kSrcTitleTable = {  8, 136, 116, 104 };
  static const SDL_Rect kDstTitleTable = { 14, 136, 133, 104 };

  // Upper-right: cropped strictly to "A Nightmare Comes True .."
  static const SDL_Rect kSrcTitleSub   = {112,  88, 144,  48 };
  static const SDL_Rect kDstTitleSub   = {210,  42, 202,  67 };

  SDL_RenderCopy(renderer, texture, &kSrcTitleLogo, &kDstTitleLogo);
  // Mask out the ".. A Nightm" text bleed in the empty lower-right corner under the diagonal logo
  SDL_Rect logo_mask = { 74, 92, 126, 42 };
  SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
  SDL_RenderFillRect(renderer, &logo_mask);

  SDL_RenderCopy(renderer, texture, &kSrcTitleTable, &kDstTitleTable);
  SDL_RenderCopy(renderer, texture, &kSrcTitleSub, &kDstTitleSub);

  // Lower-right: Widescreen File Select panel (FILE 1 / FILE 2 / FILE 3)
  int px = 216, py = 136, pw = 196, ph = 90;
  SDL_Rect panel = {px, py, pw, ph};
  SDL_SetRenderDrawColor(renderer, 18, 16, 14, 255);
  SDL_RenderFillRect(renderer, &panel);
  SDL_SetRenderDrawColor(renderer, 184, 142, 52, 255);
  SDL_RenderDrawRect(renderer, &panel);
  SDL_SetRenderDrawColor(renderer, 96, 76, 36, 255);
  SDL_RenderDrawLine(renderer, px + 6, py + 18, px + pw - 7, py + 18);

  draw_text(px + 12, py + 6, "SELECT CASE FILE", 218, 174, 72, 1);

  int base_row = 19;
  for(int r = 15; r <= 24; r++) {
    char line[33];
    for(int c = 0; c < 32; c++) {
      line[c] = decode_nes_char(g_nes.ciram[r * 32 + c]);
    }
    line[32] = '\0';
    if(strstr(line, "FILE") != NULL) {
      base_row = r;
      break;
    }
  }

  // Support both mouse hover and controller/keyboard D-pad navigation with Save File 1 highlighted by default
  static int pad_nav_active = 1;
  static int last_mx = -1, last_my = -1;
  static int init_oam_y = -1;

  int cur_oam_y = -1;
  for(int i = 0; i < 64; i++) {
    uint8_t sy = g_nes.oam[i * 4 + 0];
    uint8_t sx = g_nes.oam[i * 4 + 3];
    if(sx >= 115 && sx <= 165 && sy >= 136 && sy <= 215) {
      cur_oam_y = (int)sy;
      break;
    }
  }

  if(cur_oam_y < 0) {
    init_oam_y = -1;
    pad_nav_active = 1;
  } else {
    if(init_oam_y < 0) {
      init_oam_y = cur_oam_y;
      pad_nav_active = 1;
    } else if(cur_oam_y != init_oam_y) {
      pad_nav_active = 1;
      init_oam_y = cur_oam_y;
    }
  }

  if(wide_cursor_seen && (wide_cursor_x != last_mx || wide_cursor_y != last_my)) {
    last_mx = wide_cursor_x;
    last_my = wide_cursor_y;
    pad_nav_active = 0;
  }

  int hovered_slot = -1;
  if(pad_nav_active && cur_oam_y >= 0) {
    int rel = (cur_oam_y - (base_row * 8 - 2) + 8) / 16;
    if(rel < 0) rel = 0;
    if(rel > 2) rel = 2;
    hovered_slot = rel;
  } else if(wide_cursor_seen &&
            wide_cursor_x >= px + 4 && wide_cursor_x < px + pw - 4) {
    for(int s = 0; s < 3; s++) {
      int row_y = py + 25 + s * 20;
      if(wide_cursor_y >= row_y - 4 && wide_cursor_y < row_y + 16) {
        hovered_slot = s;
        break;
      }
    }
  }

  for(int s = 0; s < 3; s++) {
    int row_y = py + 25 + s * 20;
    int nr = base_row + s * 2;

    char status[12] = {0};
    int spos = 0;
    if(nr < 30) {
      for(int c = 25; c < 31; c++) {
        char ch = decode_nes_char(g_nes.ciram[nr * 32 + c]);
        if(ch != ' ' || spos > 0) {
          status[spos++] = ch;
        }
      }
    }
    while(spos > 0 && status[spos - 1] == ' ') spos--;
    status[spos] = '\0';
    if(!status[0]) snprintf(status, sizeof(status), "NEW");

    int is_active = (s == hovered_slot);
    if(is_active) {
      SDL_Rect row_hi = {px + 6, row_y - 3, pw - 12, 16};
      SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
      SDL_SetRenderDrawColor(renderer, 218, 174, 72, 48);
      SDL_RenderFillRect(renderer, &row_hi);

      int bob = ((SDL_GetTicks() / 180) % 2 == 0) ? 1 : 0;
      draw_bullet_icon(px + 12 + bob, row_y - 1, 18, 12);
    }

    char label[16];
    snprintf(label, sizeof(label), "FILE %d", s + 1);
    if(is_active) {
      draw_text(px + 38, row_y + 1, label, 248, 224, 118, 1);
      draw_text(px + pw - 48, row_y + 1, status, 245, 240, 228, 1);
    } else {
      draw_text(px + 38, row_y + 1, label, 186, 168, 112, 1);
      draw_text(px + pw - 48, row_y + 1, status, 168, 164, 156, 1);
    }
  }
}

static void map_nes_to_wide(int nx, int ny, int *wx, int *wy) {
  if(layout_mode == 0) {
    *wx = ((kWideWidth - kPictureWidth) / 2) + nx;
    *wy = ny;
    return;
  }
  if(layout_mode == 2) {
    if(nx < kSrcDialogRight.x) {
      int denom = kSrcDialogLeft.w > 0 ? kSrcDialogLeft.w : 1;
      *wx = nx * kDstDialogRight.x / denom;
    } else {
      int denom = kSrcDialogRight.w > 0 ? kSrcDialogRight.w : 1;
      *wx = kDstDialogRight.x + (nx - kSrcDialogRight.x) * kDstDialogRight.w / denom;
    }
    *wy = ny;
    return;
  }
  if(layout_mode == 3) {
    int slot = 0;
    if(ny >= 0xB4) slot = 2;
    else if(ny >= 0xA4) slot = 1;
    *wx = 260;
    *wy = 136 + 25 + slot * 20 + 6;
    return;
  }

  // layout_mode == 1: Exact inverse of map_wide_to_nes()
  // 1. Left Room Scene (native X: 0x10..0x7F, Y: 0x20..0x8F)
  if(nx < 0x80 && ny >= 0x18 && ny < 0x94) {
    int sx = nx - kSrcScene.x;
    int sy = ny - kSrcScene.y;
    if(sx < 0) sx = 0;
    if(sx >= kSrcScene.w) sx = kSrcScene.w - 1;
    if(sy < 0) sy = 0;
    if(sy >= kSrcScene.h) sy = kSrcScene.h - 1;
    *wx = kDstScene.x + sx * kDstScene.w / kSrcScene.w;
    *wy = kDstScene.y + sy * kDstScene.h / kSrcScene.h;
    return;
  }

  // 2. Upper-Right Notebook Items (native X: 0x88..0xF0, Y: 0x20..0x8F -> 7 rows starting at 0x24, step 0x10)
  if(nx >= 0x84 && ny < 0x94) {
    int row = (ny - 0x20) / 0x10;
    if(row < 0) row = 0;
    if(row > 6) row = 6;
    *wx = kDstInv.x + 88;
    *wy = kDstInv.y + 36 + row * 19;
    return;
  }

  // 3. Lower-Right Command / Exits / Page-Arrow Card
  int card_x = kDstCommands.x + 6;
      int card_y = kDstCommands.y;
      int card_w = kDstCommands.w - 6;
      int card_h = kDstCommands.h;
  int col_w = card_w / 4;
  int row_h = card_h / 4;

  // Column 0 commands (EXAM., SPEAK, HIT, CLOSE): native nx ~ 0x28 (< 0x48), ny = 0xA4 + row*0x10
  if(nx < 0x48) {
    int row = (ny - 0x9C) / 0x10;
    if(row < 0) row = 0;
    if(row > 3) row = 3;
    *wx = card_x + col_w / 2;
    *wy = card_y + row * row_h + row_h / 2;
    return;
  }

  // Column 1 commands (OPEN, TAKE, LEAVE, USE): native nx ~ 0x68 (0x48..0x83), ny = 0xA4 + row*0x10
  if(nx < 0x84) {
    int row = (ny - 0x9C) / 0x10;
    if(row < 0) row = 0;
    if(row > 3) row = 3;
    *wx = card_x + col_w + col_w / 2;
    *wy = card_y + row * row_h + row_h / 2;
    return;
  }

  // Column 2: MOVE (row 0, ny < 0xB2) or EXITS box (rows 1..3, nx = 0x86..0xB7, ny = 0xB6..0xE4)
  if(nx < 0xBC) {
    if(ny < 0xB2) {
      *wx = card_x + 2 * col_w + col_w / 2;
      *wy = card_y + row_h / 2;
    } else {
      int ex_x = card_x + 2 * col_w + 4;
      int ex_y = card_y + row_h + 3;
      int ex_w = col_w - 8;
      int ex_h = row_h * 3 - 6;
      int rx = nx - 0x86;
      int ry = ny - 0xB6;
      if(rx < 0) rx = 0;
      if(rx > (0xB8 - 0x86)) rx = (0xB8 - 0x86);
      if(ry < 0) ry = 0;
      if(ry > (0xE5 - 0xB6)) ry = (0xE5 - 0xB6);
      *wx = ex_x + rx * ex_w / (0xB8 - 0x86);
      *wy = ex_y + ry * ex_h / (0xE5 - 0xB6);
    }
    return;
  }

  // Column 3: Page arrows < / > (ny < 0xBC), SELF (ny ~ 0xC4), SAVE (ny >= 0xCE)
  int col3_w = card_w - 3 * col_w;
  if(ny < 0xBC) {
    int is_right = (nx >= 0xD4) ? 1 : 0;
    *wx = card_x + 3 * col_w + (is_right ? (col3_w * 3 / 4) : (col3_w / 4));
    *wy = card_y + row_h;
  } else if(ny < 0xCE) {
    *wx = card_x + 3 * col_w + col3_w / 2;
    *wy = card_y + 2 * row_h + row_h / 2;
  } else {
    *wx = card_x + 3 * col_w + col3_w / 2;
    *wy = card_y + 3 * row_h + row_h / 2;
  }
}
static void build_cursor_texture(void) {
  uint32_t palette[kPpuColors];
  ppu_make_palette(palette);
  static const uint8_t kCursorColors[4] = {0, 0x0F, 0x26, 0x36};
  uint32_t pixels[16 * 16] = {0};
  const uint8_t *tiles = g_nes.chr + kPointerChrAddress;
  for(int tile = 0; tile < 4; tile++) {
    const uint8_t *pattern = tiles + tile * 16;
    for(int row = 0; row < 8; row++) {
      int y = (tile >> 1) * 8 + row;
      for(int col = 0; col < 8; col++) {
        int x = (tile & 1) * 8 + col;
        int bit = 7 - col;
        int color = ((pattern[row] >> bit) & 1) | (((pattern[row + 8] >> bit) & 1) << 1);
        if(color) {
          pixels[y * 16 + x] = 0xFF000000u | palette[kCursorColors[color]];
        }
      }
    }
  }
  cursor_texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, 16, 16);
  if(cursor_texture) {
    SDL_SetTextureBlendMode(cursor_texture, SDL_BLENDMODE_BLEND);
    SDL_UpdateTexture(cursor_texture, NULL, pixels, 16 * (int)sizeof(uint32_t));
  }
}

static void load_custom_assets(void) {
  SDL_Surface *bmp = SDL_LoadBMP("assets/ui/notepad.bmp");
  if(bmp) {
    custom_notepad_tex = SDL_CreateTextureFromSurface(renderer, bmp);
    SDL_FreeSurface(bmp);
  }
  SDL_Surface *tw = SDL_LoadBMP("assets/ui/typewriter_cursor.bmp");
  if(tw) {
    custom_typewriter_tex = SDL_CreateTextureFromSurface(renderer, tw);
    if(custom_typewriter_tex) {
      SDL_SetTextureBlendMode(custom_typewriter_tex, SDL_BLENDMODE_BLEND);
    }
    SDL_FreeSurface(tw);
  }
  SDL_Surface *bl = SDL_LoadBMP("assets/ui/bullet_cursor.bmp");
  if(bl) {
    custom_bullet_tex = SDL_CreateTextureFromSurface(renderer, bl);
    if(custom_bullet_tex) {
      SDL_SetTextureBlendMode(custom_bullet_tex, SDL_BLENDMODE_BLEND);
    }
    SDL_FreeSurface(bl);
  }
}

static int map_wide_to_nes(int wx, int wy, int *nx, int *ny) {
  if(layout_mode == 0) {
    int x = wx - kWideOffsetX;
    *nx = x < 0 ? 0 : x >= kPictureWidth ? kPictureWidth - 1 : x;
    *ny = wy < 0 ? 0 : wy >= kPictureHeight ? kPictureHeight - 1 : wy;
    return 1;
  }
  if(layout_mode == 2) {
    if(wx < kDstDialogRight.x) {
      int sx = kSrcDialogLeft.x + wx * kSrcDialogLeft.w / (kDstDialogRight.x > 0 ? kDstDialogRight.x : 1);
      if(sx >= kSrcDialogLeft.w) sx = kSrcDialogLeft.w - 1;
      *nx = sx;
      *ny = wy < 0 ? 0 : wy >= kPictureHeight ? kPictureHeight - 1 : wy;
    } else {
      int sx = kSrcDialogRight.x + (wx - kDstDialogRight.x) * kSrcDialogRight.w / kDstDialogRight.w;
      if(sx < kSrcDialogRight.x) sx = kSrcDialogRight.x;
      if(sx >= kPictureWidth) sx = kPictureWidth - 1;
      *nx = sx;
      *ny = wy < 0 ? 0 : wy >= kPictureHeight ? kPictureHeight - 1 : wy;
    }
    return 1;
  }
  if(layout_mode == 3) {
    // Only accept clicks directly inside the three FILE 1 / FILE 2 / FILE 3 rows (px=216..412, row_y=161+s*20)
    if(wx < 220 || wx >= 408) {
      return 0;
    }
    int slot = -1;
    for(int s = 0; s < 3; s++) {
      int row_y = 136 + 25 + s * 20;
      if(wy >= row_y - 4 && wy < row_y + 16) {
        slot = s;
        break;
      }
    }
    if(slot < 0) {
      return 0;
    }
    *nx = 0xB8;
    *ny = 0x9C + slot * 0x10;
    return 1;
  }
  if(split_nametable != 0 || text_window_drawn != 0) {
    *nx = 0x80;
    *ny = 0xC0;
    return 1;
  }
  if(wx < 240) {
    if(wy < kDstScene.y || wy >= kDstScene.y + kDstScene.h) {
      return 0;
    }
    int sx = kSrcScene.x + (wx - kDstScene.x) * kSrcScene.w / kDstScene.w;
    int sy = kSrcScene.y + (wy - kDstScene.y) * kSrcScene.h / kDstScene.h;
    if(sx < kSrcScene.x) sx = kSrcScene.x;
    if(sx >= kSrcScene.x + kSrcScene.w) sx = kSrcScene.x + kSrcScene.w - 1;
    if(sy < kSrcScene.y) sy = kSrcScene.y;
    if(sy >= kSrcScene.y + kSrcScene.h - 4) sy = kSrcScene.y + kSrcScene.h - 4;
    *nx = sx;
    *ny = sy;
    return 1;
  }
  if(wy < 171) {
    int row = (wy - (kDstInv.y + 27)) / 19;
    if(row < 0) row = 0;
    if(row > 6) row = 6;
    *nx = 0xA8;
    *ny = 0x24 + row * 0x10;
    return 1;
  }
  int card_x = kDstCommands.x + 6;
      int card_y = kDstCommands.y;
      int card_w = kDstCommands.w - 6;
      int card_h = kDstCommands.h;
  int col_w = card_w / 4;
  int row_h = card_h / 4;

  int col = (wx - card_x) / col_w;
  int row = (wy - card_y) / row_h;
  if(col < 0) col = 0;
  if(col > 3) col = 3;
  if(row < 0) row = 0;
  if(row > 3) row = 3;

  if(col == 0) {
    *nx = 0x28;
    *ny = 0xA4 + row * 0x10;
    return 1;
  }
  if(col == 1) {
    *nx = 0x68;
    *ny = 0xA4 + row * 0x10;
    return 1;
  }
  if(col == 2) {
    if(row == 0) {
      *nx = 0x98;
      *ny = 0xA4;
      return 1;
    }
    int inner_x = card_x + 2 * col_w + 6;
    int inner_y = card_y + row_h + 5;
    int inner_w = col_w - 12;
    int inner_h = row_h * 3 - 10;
    int tc = (wx - inner_x) * 5 / (inner_w > 0 ? inner_w : 1);
    int tr = (wy - inner_y) * 5 / (inner_h > 0 ? inner_h : 1);
    if(tc < 0) tc = 0;
    if(tc > 4) tc = 4;
    if(tr < 0) tr = 0;
    if(tr > 4) tr = 4;
    *nx = 0x88 + tc * 8 + 4;
    *ny = 0xB8 + tr * 8 + 4;
    return 1;
  }
  if(row <= 1) {
    int nx0 = card_x + 3 * col_w;
    int nw = card_w - 3 * col_w;
    *nx = (wx < nx0 + nw / 2) ? 0xCC : 0xE4;
    *ny = 0xA8;
    return 1;
  }
  if(row == 2) {
    *nx = 0xD8;
    *ny = 0xCC;
    return 1;
  }
  *nx = 0xD8;
  *ny = 0xDC;
  return 1;
}

static int g_res_index;
static int g_fullscreen;
static void load_user_config(void);
static void apply_display_settings(void);

int platform_open(int scale) {
  SDL_SetMainReady();
  if(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER)) {
    fprintf(stderr, "dejavu: can't start SDL: %s\n", SDL_GetError());
    return -1;
  }
  (void)scale;
  load_user_config();
  Uint32 win_flags = SDL_WINDOW_RESIZABLE | (g_fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
  window = SDL_CreateWindow("D\xC3\xA9j\xC3\xA0 Vu: Done Again", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                            1280, 720, win_flags);
  if(!window) {
    fprintf(stderr, "dejavu: can't open a window: %s\n", SDL_GetError());
    return -1;
  }
  apply_display_settings();
  renderer = SDL_CreateRenderer(window, -1, 0);
  if(!renderer) {
    fprintf(stderr, "dejavu: can't draw in the window: %s\n", SDL_GetError());
    return -1;
  }
  SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
  SDL_RenderSetLogicalSize(renderer, kWideWidth, kPictureHeight);
  SDL_RenderSetIntegerScale(renderer, SDL_FALSE);
  texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
                              kPictureWidth, kPictureHeight);
  if(!texture) {
    fprintf(stderr, "dejavu: can't make the picture's texture: %s\n", SDL_GetError());
    return -1;
  }
  build_cursor_texture();
  load_custom_assets();
  window_open_ticks = SDL_GetTicks();
  next_frame = SDL_GetPerformanceCounter();
  return 0;
}

void platform_open_audio(unsigned sample_rate) {
  SDL_AudioSpec want = {0};
  want.freq = (int)sample_rate;
  want.format = AUDIO_S16SYS;
  want.channels = 1;
  want.samples = kAudioChunk;
  if(SDL_InitSubSystem(SDL_INIT_AUDIO)) {
    fprintf(stderr, "dejavu: no sound: %s\n", SDL_GetError());
    return;
  }
  audio = SDL_OpenAudioDevice(NULL, 0, &want, NULL, 0);
  if(!audio) {
    fprintf(stderr, "dejavu: no sound: %s\n", SDL_GetError());
    return;
  }
  audio_rate = sample_rate;
}

static unsigned audio_waiting(void) {
  return SDL_GetQueuedAudioSize(audio) / sizeof(int16_t);
}

static int g_master_volume = 100; // 0..100 shared across music and SFX

void platform_queue_audio(const int16_t *samples, size_t count) {
  if(!audio) {
    return;
  }
  unsigned frame = audio_rate / 60;
  if(audio_waiting() > frame * kAudioMaxFrames) {
    SDL_ClearQueuedAudio(audio);
    SDL_PauseAudioDevice(audio, 1);
    audio_started = 0;
  }
  if(g_master_volume >= 100) {
    SDL_QueueAudio(audio, samples, (Uint32)(count * sizeof(int16_t)));
  } else if(g_master_volume <= 0) {
    static int16_t silence[2048] = {0};
    size_t rem = count;
    while(rem > 0) {
      size_t chunk = rem > 2048 ? 2048 : rem;
      SDL_QueueAudio(audio, silence, (Uint32)(chunk * sizeof(int16_t)));
      rem -= chunk;
    }
  } else {
    static int16_t scaled[2048];
    size_t offset = 0;
    while(offset < count) {
      size_t chunk = (count - offset) > 2048 ? 2048 : (count - offset);
      for(size_t i = 0; i < chunk; i++) {
        scaled[i] = (int16_t)(((int32_t)samples[offset + i] * g_master_volume) / 100);
      }
      SDL_QueueAudio(audio, scaled, (Uint32)(chunk * sizeof(int16_t)));
      offset += chunk;
    }
  }
  if(!audio_started && audio_waiting() >= frame * kAudioTargetFrames) {
    SDL_PauseAudioDevice(audio, 0);
    audio_started = 1;
  }
}

void platform_show_error(const char *message) {
#if defined(NDEBUG) && defined(_WIN32)
  SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Deja Vu", message, NULL);
#else
  (void)message;
#endif
}

static SDL_Scancode g_key_up     = SDL_SCANCODE_UP;
static SDL_Scancode g_key_down   = SDL_SCANCODE_DOWN;
static SDL_Scancode g_key_left   = SDL_SCANCODE_LEFT;
static SDL_Scancode g_key_right  = SDL_SCANCODE_RIGHT;
static SDL_Scancode g_key_a      = SDL_SCANCODE_X;
static SDL_Scancode g_key_b      = SDL_SCANCODE_Z;
static int g_controller_style_xbox = 0; // 0 = Nintendo (B=Confirm, A=Cancel), 1 = Xbox (A=Confirm, B=Cancel)
static int g_joystick_as_mouse     = 0; // Checkbox state for analog stick mouse control (hooked up next)
static uint8_t g_ignore_pad_until_release = 0;
static int g_ignore_next_mouse_up = 0;

static uint8_t read_buttons(void) {
  const Uint8 *keys = SDL_GetKeyboardState(NULL);
  uint8_t pad = 0;
  if(keys[g_key_a]) pad |= kPadA;
  if(keys[g_key_b]) pad |= kPadB;
  if(keys[SDL_SCANCODE_RSHIFT]) pad |= kPadSelect;
  if(keys[g_key_up]) pad |= kPadUp;
  if(keys[g_key_down]) pad |= kPadDown;
  if(keys[g_key_left]) pad |= kPadLeft;
  if(keys[g_key_right]) pad |= kPadRight;
  if(controller) {
    SDL_GameControllerButton confirm_btn = g_controller_style_xbox
      ? SDL_CONTROLLER_BUTTON_A : SDL_CONTROLLER_BUTTON_B;
    SDL_GameControllerButton cancel_btn = g_controller_style_xbox
      ? SDL_CONTROLLER_BUTTON_B : SDL_CONTROLLER_BUTTON_A;
    if(SDL_GameControllerGetButton(controller, confirm_btn)) pad |= kPadA;
    if(SDL_GameControllerGetButton(controller, cancel_btn)) pad |= kPadB;
    if(SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_BACK)) pad |= kPadSelect;
    if(SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_DPAD_UP)) pad |= kPadUp;
    if(SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_DPAD_DOWN)) pad |= kPadDown;
    if(SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_DPAD_LEFT)) pad |= kPadLeft;
    if(SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) pad |= kPadRight;
    if(!g_joystick_as_mouse) {
      int x = SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_LEFTX);
      int y = SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_LEFTY);
      if(y < -kStickDeadZone) pad |= kPadUp;
      if(y > kStickDeadZone) pad |= kPadDown;
      if(x < -kStickDeadZone) pad |= kPadLeft;
      if(x > kStickDeadZone) pad |= kPadRight;
    }
  }
  return pad;
}

static void write_screenshot(const char *path) {
  int width, height;
  SDL_GetRendererOutputSize(renderer, &width, &height);
  SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormat(0, width, height, 32, SDL_PIXELFORMAT_ARGB8888);
  if(surface && !SDL_RenderReadPixels(renderer, NULL, SDL_PIXELFORMAT_ARGB8888, surface->pixels,
                                      surface->pitch)) {
    SDL_SaveBMP(surface, path);
  }
  SDL_FreeSurface(surface);
}

static void confine_mouse(void) {
  int x1, y1, x2, y2;
  SDL_RenderLogicalToWindow(renderer, 0, 0, &x1, &y1);
  SDL_RenderLogicalToWindow(renderer, kWideWidth, kPictureHeight, &x2, &y2);
  SDL_Rect rect = {x1, y1, x2 - x1, y2 - y1};
  SDL_SetWindowMouseRect(window, &rect);
}

static void set_mouse_captured(int captured) {
  mouse_captured = captured;
  SDL_ShowCursor(SDL_DISABLE);
  if(captured) {
    confine_mouse();
  } else {
    SDL_SetWindowMouseRect(window, NULL);
    pointer_button(0, 0);
    pointer_button(1, 0);
  }
  SDL_SetWindowMouseGrab(window, captured ? SDL_TRUE : SDL_FALSE);
}

void platform_capture_mouse(void) {
  set_mouse_captured(1);
}

static void update_wide_cursor(int wx, int wy) {
  wide_cursor_x = wx < 0 ? 0 : wx >= kWideWidth ? kWideWidth - 1 : wx;
  wide_cursor_y = wy < 0 ? 0 : wy >= kPictureHeight ? kPictureHeight - 1 : wy;
  wide_cursor_seen = 1;
  mouse_moved_this_frame = 1;
}

static void pointer_event(const SDL_Event *event) {
  switch(event->type) {
    case SDL_MOUSEMOTION:
      if(mouse_captured && event->motion.which != SDL_TOUCH_MOUSEID) {
        int nx, ny;
        update_wide_cursor(event->motion.x, event->motion.y);
        map_wide_to_nes(event->motion.x, event->motion.y, &nx, &ny);
        pointer_move(nx, ny);
      }
      break;
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP:
      if(g_pointer_on && !mouse_captured && event->type == SDL_MOUSEBUTTONDOWN &&
         event->button.which != SDL_TOUCH_MOUSEID) {
        set_mouse_captured(1);
      } else if(mouse_captured && event->button.which != SDL_TOUCH_MOUSEID) {
        int down = event->type == SDL_MOUSEBUTTONDOWN;
        if(event->button.button == SDL_BUTTON_LEFT) {
          if(down) {
            if(SDL_GetTicks() - window_open_ticks < 250) {
              break;
            }
            if(layout_mode == 0) {
              title_skip_pulse = 3;
              break;
            }
            if(layout_mode == 3 && title_wait_release) {
              break;
            }
            int nx, ny;
            update_wide_cursor(event->button.x, event->button.y);
            int text_active = (layout_mode == 2 || (layout_mode == 1 && (split_nametable != 0 || text_window_drawn != 0 || text_keep_open != 0)));
            if(text_active || text_dismiss_cooldown > 0) {
              // Narrative/journal/dialog text box is active or animating inventory update:
              // advance text via kPadA and flush pointer clicks so the next container item isn't auto-taken
              mouse_a_pulse = 4;
              text_dismiss_cooldown = 45;
              pointer_button(0, 0);
            } else {
              if(layout_mode == 1 && split_nametable == 0 && text_window_drawn == 0 &&
                 event->button.x >= kDstInv.x && event->button.y < 171) {
                int r = (event->button.y - (kDstInv.y + 27)) / 19;
                if(r >= 0 && r < 7 && address_book[inventory_page * 7 + r] != 0xFF) {
                  selected_inv_page = (int)inventory_page;
                  selected_inv_row = r;
                }
              } else if(layout_mode == 1 && event->button.y >= 172) {
                selected_inv_page = -1;
                selected_inv_row = -1;
              }
              if(map_wide_to_nes(event->button.x, event->button.y, &nx, &ny)) {
                pointer_move(nx, ny);
              }
              pointer_button(0, 1);
            }
          } else {
            pointer_button(0, 0);
          }
        } else if(event->button.button == SDL_BUTTON_RIGHT) {
          pointer_button(1, down);
        }
      }
      break;
    case SDL_FINGERDOWN:
    case SDL_FINGERMOTION:
    case SDL_FINGERUP: {
      long long id = (long long)event->tfinger.fingerId;
      int wx = (int)(event->tfinger.x * kWideWidth);
      int wy = (int)(event->tfinger.y * kPictureHeight);
      int nx, ny;
      update_wide_cursor(wx, wy);
      map_wide_to_nes(wx, wy, &nx, &ny);
      if(event->type == SDL_FINGERDOWN) {
        pointer_finger_down(id, nx, ny);
      } else if(event->type == SDL_FINGERMOTION) {
        pointer_finger_move(id, nx, ny);
      } else {
        pointer_finger_up(id, nx, ny);
      }
      break;
    }
    case SDL_KEYDOWN:
      if(mouse_captured && event->key.keysym.scancode == SDL_SCANCODE_ESCAPE) {
        set_mouse_captured(0);
      }
      break;
    case SDL_WINDOWEVENT:
      if(mouse_captured && event->window.event == SDL_WINDOWEVENT_SIZE_CHANGED) {
        confine_mouse();
      }
      break;
    default:
      break;
  }
}

static int g_settings_open = 0;
static int g_settings_quit = 0;
static int g_settings_page = 0; // 0 = Main Settings, 1 = Configure Controls, 2 = About
static int g_settings_cursor = 0;
static int g_controls_cursor = 0;
static int g_waiting_for_key = -1; // 0..5 while capturing key rebind
static int g_res_index = 1; // 0: 854x480 (2x), 1: 1280x720 (3x), 2: 1708x960 (4x), 3: 1920x1080
static int g_fullscreen = 0;
static char g_settings_notice[56] = "";
static int g_settings_notice_timer = 0;

static const struct {
  int w;
  int h;
  const char *label;
} kResPresets[] = {
  {  854,  480, "854X480 (2X)" },
  { 1280,  720, "1280X720 (3X)" },
  { 1708,  960, "1708X960 (4X)" },
  { 1920, 1080, "1920X1080 (HD)" }
};
enum { kNumResPresets = 4, kNumSettingsItems = 8, kNumControlsItems = 10 };

static void scancode_upper_label(SDL_Scancode sc, char *buf, size_t len) {
  const char *raw = SDL_GetScancodeName(sc);
  if(!raw || !raw[0]) {
    snprintf(buf, len, "KEY %d", (int)sc);
    return;
  }
  size_t i = 0;
  for(; raw[i] && i + 1 < len; i++) {
    char c = raw[i];
    if(c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    buf[i] = c;
  }
  buf[i] = '\0';
}

static SDL_Scancode *control_key_ptr(int idx) {
  switch(idx) {
    case 0: return &g_key_up;
    case 1: return &g_key_down;
    case 2: return &g_key_left;
    case 3: return &g_key_right;
    case 4: return &g_key_a;
    case 5: return &g_key_b;
    default: return NULL;
  }
}

static int controls_row_y(int idx, int my) {
  // Rows 0..6 sit under "KEYBOARD CONTROLS" (0..5 keys, 6 = RESET DEFAULTS)
  // Rows 7..8 sit under "CONTROLLER OPTIONS" (7 = BUTTON STYLE, 8 = JOYSTICK AS MOUSE)
  // Row 9 is BACK TO SETTINGS
  if(idx < 7) {
    return my + 30 + idx * 13;
  } else if(idx < 9) {
    return my + 132 + (idx - 7) * 13;
  } else {
    return my + 162;
  }
}

static void save_user_config(void) {
  extern int g_fix_bugs;
  extern int fix_text;
  extern int mouse_and_touch;
  FILE *f = fopen("dejavu.ini", "w");
  if(!f) return;
  if(!g_fix_bugs || !fix_text || !mouse_and_touch) {
    fprintf(f, "[Features]\n");
    if(!g_fix_bugs) {
      fprintf(f, "FixBugs=0\n");
    }
    if(!fix_text) {
      fprintf(f, "FixText=0\n");
    }
    if(!mouse_and_touch) {
      fprintf(f, "MouseAndTouch=0\n");
    }
    fprintf(f, "\n");
  }
  fprintf(f, "[Display]\n");
  fprintf(f, "resolution=%d\n", g_res_index);
  fprintf(f, "fullscreen=%d\n\n", g_fullscreen);
  fprintf(f, "[Audio]\n");
  fprintf(f, "volume=%d\n\n", g_master_volume);
  fprintf(f, "[Controls]\n");
  fprintf(f, "key_up=%d\n", (int)g_key_up);
  fprintf(f, "key_down=%d\n", (int)g_key_down);
  fprintf(f, "key_left=%d\n", (int)g_key_left);
  fprintf(f, "key_right=%d\n", (int)g_key_right);
  fprintf(f, "key_a=%d\n", (int)g_key_a);
  fprintf(f, "key_b=%d\n", (int)g_key_b);
  fprintf(f, "controller_style_xbox=%d\n", g_controller_style_xbox);
  fprintf(f, "joystick_as_mouse=%d\n", g_joystick_as_mouse);
  fclose(f);
}

static void load_user_config(void) {
  FILE *f = fopen("dejavu.ini", "r");
  if(!f) return;
  char line[128];
  while(fgets(line, sizeof(line), f)) {
    char *eq = strchr(line, '=');
    if(!eq) continue;
    *eq = '\0';
    char *key = line;
    while(*key == ' ' || *key == '\t') key++;
    char *end_key = eq;
    while(end_key > key && (end_key[-1] == ' ' || end_key[-1] == '\t')) {
      *--end_key = '\0';
    }
    char *val_end = NULL;
    int val = (int)strtol(eq + 1, &val_end, 10);
    if(val_end == eq + 1) continue;

    if(strcmp(key, "resolution") == 0 && val >= 0 && val < kNumResPresets) {
      g_res_index = val;
    } else if(strcmp(key, "fullscreen") == 0) {
      g_fullscreen = val ? 1 : 0;
    } else if(strcmp(key, "volume") == 0 && val >= 0 && val <= 100) {
      g_master_volume = val;
    } else if(strcmp(key, "key_up") == 0 && val > 0 && val < SDL_NUM_SCANCODES) {
      g_key_up = (SDL_Scancode)val;
    } else if(strcmp(key, "key_down") == 0 && val > 0 && val < SDL_NUM_SCANCODES) {
      g_key_down = (SDL_Scancode)val;
    } else if(strcmp(key, "key_left") == 0 && val > 0 && val < SDL_NUM_SCANCODES) {
      g_key_left = (SDL_Scancode)val;
    } else if(strcmp(key, "key_right") == 0 && val > 0 && val < SDL_NUM_SCANCODES) {
      g_key_right = (SDL_Scancode)val;
    } else if(strcmp(key, "key_a") == 0 && val > 0 && val < SDL_NUM_SCANCODES) {
      g_key_a = (SDL_Scancode)val;
    } else if(strcmp(key, "key_b") == 0 && val > 0 && val < SDL_NUM_SCANCODES) {
      g_key_b = (SDL_Scancode)val;
    } else if(strcmp(key, "controller_style_xbox") == 0) {
      g_controller_style_xbox = val ? 1 : 0;
    } else if(strcmp(key, "joystick_as_mouse") == 0) {
      g_joystick_as_mouse = val ? 1 : 0;
    }
  }
  fclose(f);
}

static void apply_display_settings(void) {
  if(!window) return;
  if(g_fullscreen) {
    SDL_SetWindowFullscreen(window, SDL_WINDOW_FULLSCREEN_DESKTOP);
  } else {
    SDL_SetWindowFullscreen(window, 0);
    SDL_SetWindowSize(window, kResPresets[g_res_index].w, kResPresets[g_res_index].h);
    SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
  }
}

static void render_frozen_game_scene(void) {
  SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
  SDL_RenderClear(renderer);
  if(layout_mode == 1) {
    SDL_RenderCopy(renderer, texture, &kSrcScene, &kDstScene);
    render_remastered_notebook();
    render_remastered_commands();
  } else if(layout_mode == 2) {
    SDL_RenderCopy(renderer, texture, &kSrcDialogLeft, &kDstDialogLeft);
    SDL_RenderCopy(renderer, texture, &kSrcDialogRight, &kDstDialogRight);
  } else if(layout_mode == 3) {
    render_remastered_title_screen();
  } else {
    SDL_Rect dst = {kWideOffsetX, 0, kPictureWidth, kPictureHeight};
    SDL_RenderCopy(renderer, texture, NULL, &dst);
  }
}

static void render_settings_menu_overlay(void) {
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  SDL_SetRenderDrawColor(renderer, 0, 0, 0, 175);
  SDL_Rect full = {0, 0, kWideWidth, kPictureHeight};
  SDL_RenderFillRect(renderer, &full);
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

  int mx = 35, my = 8, mw = 356, mh = 224;
  SDL_Rect card = {mx, my, mw, mh};
  SDL_SetRenderDrawColor(renderer, 20, 18, 15, 255);
  SDL_RenderFillRect(renderer, &card);
  SDL_SetRenderDrawColor(renderer, 196, 152, 56, 255);
  SDL_RenderDrawRect(renderer, &card);
  SDL_SetRenderDrawColor(renderer, 96, 76, 36, 255);
  SDL_RenderDrawLine(renderer, mx + 8, my + 19, mx + mw - 9, my + 19);

  if(g_settings_page == 0) {
    draw_text(mx + 14, my + 6, "PAUSED - SETTINGS", 224, 180, 76, 1);
    draw_text(mx + mw - 78, my + 6, "ESC/B: BACK", 136, 126, 104, 1);

    const char *labels[kNumSettingsItems] = {
      "RESOLUTION",
      "FULLSCREEN",
      "VOLUME",
      "CONFIGURE CONTROLS",
      "MODS",
      "ABOUT",
      "RESUME GAME",
      "EXIT GAME"
    };

    for(int i = 0; i < kNumSettingsItems; i++) {
      int ry = my + 26 + i * 21;
      int selected = (i == g_settings_cursor);
      if(selected) {
        SDL_Rect row_bg = {mx + 8, ry - 3, mw - 16, 16};
        SDL_SetRenderDrawColor(renderer, 54, 42, 20, 255);
        SDL_RenderFillRect(renderer, &row_bg);
        SDL_SetRenderDrawColor(renderer, 184, 142, 52, 255);
        SDL_RenderDrawRect(renderer, &row_bg);
        draw_text(mx + 13, ry + 2, ">", 240, 196, 84, 1);
      }

      uint8_t r = selected ? 245 : 190;
      uint8_t g = selected ? 228 : 182;
      uint8_t b = selected ? 185 : 164;
      draw_text(mx + 23, ry + 2, labels[i], r, g, b, 1);

      char val[32] = "";
      if(i == 0) {
        snprintf(val, sizeof(val), "< %s >", g_fullscreen ? "DESKTOP" : kResPresets[g_res_index].label);
        draw_text(mx + 194, ry + 2, val, selected ? 240 : 172, selected ? 196 : 148, selected ? 84 : 92, 1);
      } else if(i == 1) {
        snprintf(val, sizeof(val), "< %s >", g_fullscreen ? "ON" : "OFF");
        draw_text(mx + 224, ry + 2, val, selected ? 240 : 172, selected ? 196 : 148, selected ? 84 : 92, 1);
      } else if(i == 2) {
        int bx = mx + 194, by = ry + 2, bw = 104, bh = 8;
        SDL_Rect bar_bg = {bx, by, bw, bh};
        SDL_SetRenderDrawColor(renderer, 38, 34, 28, 255);
        SDL_RenderFillRect(renderer, &bar_bg);
        SDL_SetRenderDrawColor(renderer, 120, 96, 48, 255);
        SDL_RenderDrawRect(renderer, &bar_bg);
        int fill_w = (bw - 2) * g_master_volume / 100;
        if(fill_w > 0) {
          SDL_Rect bar_fg = {bx + 1, by + 1, fill_w, bh - 2};
          SDL_SetRenderDrawColor(renderer, 218, 174, 72, 255);
          SDL_RenderFillRect(renderer, &bar_fg);
        }
        snprintf(val, sizeof(val), "%d%%", g_master_volume);
        draw_text(bx + bw + 6, ry + 2, val, selected ? 240 : 172, selected ? 196 : 148, selected ? 84 : 92, 1);
      } else if(i == 4) {
        draw_text(mx + 224, ry + 2, "[COMING SOON]", 128, 120, 104, 1);
      }
    }

    SDL_SetRenderDrawColor(renderer, 96, 76, 36, 255);
    SDL_RenderDrawLine(renderer, mx + 8, my + mh - 20, mx + mw - 9, my + mh - 20);
    if(g_settings_notice_timer > 0 && g_settings_notice[0]) {
      draw_text(mx + 14, my + mh - 14, g_settings_notice, 240, 196, 84, 1);
    } else {
      draw_text(mx + 14, my + mh - 14, "D-PAD: NAVIGATE  A/ENTER: SELECT  ESC/B: BACK", 146, 136, 114, 1);
    }
  } else if(g_settings_page == 1) {
    // Sub-page 1: CONFIGURE CONTROLS (clearly separated into Keyboard vs. Controller sections)
    draw_text(mx + 14, my + 6, "CONFIGURE CONTROLS", 224, 180, 76, 1);
    draw_text(mx + mw - 78, my + 6, "ESC/B: BACK", 136, 126, 104, 1);

    draw_text(mx + 14, my + 21, "KEYBOARD CONTROLS (KEY BINDINGS ONLY)", 208, 176, 98, 1);
    draw_text(mx + 14, my + 123, "CONTROLLER OPTIONS", 208, 176, 98, 1);

    const char *ctrl_labels[kNumControlsItems] = {
      "UP",
      "DOWN",
      "LEFT",
      "RIGHT",
      "A (SELECT)",
      "B (CANCEL)",
      "RESET DEFAULTS",
      "BUTTON STYLE",
      "JOYSTICK AS MOUSE",
      "BACK TO SETTINGS"
    };

    for(int i = 0; i < kNumControlsItems; i++) {
      int ry = controls_row_y(i, my);
      int selected = (i == g_controls_cursor);
      if(selected) {
        SDL_Rect row_bg = {mx + 8, ry - 2, mw - 16, 11};
        SDL_SetRenderDrawColor(renderer, 54, 42, 20, 255);
        SDL_RenderFillRect(renderer, &row_bg);
        SDL_SetRenderDrawColor(renderer, 184, 142, 52, 255);
        SDL_RenderDrawRect(renderer, &row_bg);
        draw_text(mx + 13, ry, ">", 240, 196, 84, 1);
      }

      uint8_t r = selected ? 245 : 190;
      uint8_t g = selected ? 228 : 182;
      uint8_t b = selected ? 185 : 164;
      draw_text(mx + 23, ry, ctrl_labels[i], r, g, b, 1);

      char val[32] = "";
      if(i >= 0 && i <= 5) {
        if(g_waiting_for_key == i) {
          draw_text(mx + 196, ry, "[PRESS ANY KEY...]", 245, 208, 92, 1);
        } else {
          char kname[24];
          scancode_upper_label(*control_key_ptr(i), kname, sizeof(kname));
          snprintf(val, sizeof(val), "[ %s ]", kname);
          draw_text(mx + 196, ry, val, selected ? 240 : 172, selected ? 196 : 148, selected ? 84 : 92, 1);
        }
      } else if(i == 7) {
        snprintf(val, sizeof(val), "< %s >", g_controller_style_xbox ? "XBOX" : "NINTENDO");
        draw_text(mx + 196, ry, val, selected ? 240 : 172, selected ? 196 : 148, selected ? 84 : 92, 1);
      } else if(i == 8) {
        snprintf(val, sizeof(val), "< %s >", g_joystick_as_mouse ? "ENABLED" : "DISABLED");
        draw_text(mx + 196, ry, val, selected ? 240 : 172, selected ? 196 : 148, selected ? 84 : 92, 1);
      }
    }

    SDL_SetRenderDrawColor(renderer, 96, 76, 36, 255);
    SDL_RenderDrawLine(renderer, mx + 8, my + mh - 34, mx + mw - 9, my + mh - 34);
    if(g_settings_notice_timer > 0 && g_settings_notice[0]) {
      draw_text(mx + 14, my + mh - 28, g_settings_notice, 255, 120, 96, 1);
    } else {
      draw_text(mx + 14, my + mh - 28, "BUTTON STYLE SWAPS CONTROLLER A AND B FUNCTIONS.", 208, 176, 98, 1);
    }
    draw_text(mx + 14, my + mh - 16, "ESC: CLOSE MENU  |  B / BACK: PREVIOUS MENU", 140, 130, 110, 1);
  } else {
    // Sub-page 2: ABOUT
    draw_text(mx + 14, my + 6, "ABOUT", 224, 180, 76, 1);
    draw_text(mx + mw - 78, my + 6, "B/Z: BACK", 136, 126, 104, 1);

    draw_text(mx + 109, my + 56, "DEJA VU : DONE AGAIN", 240, 196, 84, 1);
    SDL_SetRenderDrawColor(renderer, 120, 96, 48, 255);
    SDL_RenderDrawLine(renderer, mx + 88, my + 72, mx + mw - 89, my + 72);

    draw_text(mx + 141, my + 88, "VERSION 0.6", 220, 212, 192, 1);
    draw_text(mx + 79, my + 116, "BROUGHT TO YOU BY CYPHECOMMANDER", 188, 178, 152, 1);

    SDL_SetRenderDrawColor(renderer, 96, 76, 36, 255);
    SDL_RenderDrawLine(renderer, mx + 8, my + mh - 20, mx + mw - 9, my + mh - 20);
    draw_text(mx + 14, my + mh - 14, "PRESS B, Z, OR CLICK TO RETURN TO SETTINGS", 146, 136, 114, 1);
  }

  if(cursor_texture && wide_cursor_seen) {
    SDL_Rect cursor_dst = {wide_cursor_x - 5, wide_cursor_y, 16, 16};
    SDL_RenderCopy(renderer, cursor_texture, NULL, &cursor_dst);
  }
}

static void adjust_settings_item(int item, int dir) {
  if(item == 0) {
    if(g_fullscreen) {
      g_fullscreen = 0;
    }
    g_res_index = (g_res_index + dir + kNumResPresets) % kNumResPresets;
    apply_display_settings();
  } else if(item == 1) {
    g_fullscreen = !g_fullscreen;
    apply_display_settings();
  } else if(item == 2) {
    g_master_volume += dir * 5;
    if(g_master_volume < 0) g_master_volume = 0;
    if(g_master_volume > 100) g_master_volume = 100;
  } else if(item == 3) {
    g_settings_page = 1;
    g_controls_cursor = 0;
    g_waiting_for_key = -1;
  } else if(item == 4) {
    snprintf(g_settings_notice, sizeof(g_settings_notice), "MOD SUPPORT COMING IN THE NEXT RELEASE");
    g_settings_notice_timer = 120;
  } else if(item == 5) {
    g_settings_page = 2;
  } else if(item == 6) {
    g_settings_open = 0;
  } else if(item == 7) {
    g_settings_quit = 1;
    g_settings_open = 0;
  }
}

static void adjust_controls_item(int item, int dir) {
  (void)dir;
  if(item >= 0 && item <= 5) {
    g_waiting_for_key = item;
  } else if(item == 6) {
    g_key_up    = SDL_SCANCODE_UP;
    g_key_down  = SDL_SCANCODE_DOWN;
    g_key_left  = SDL_SCANCODE_LEFT;
    g_key_right = SDL_SCANCODE_RIGHT;
    g_key_a     = SDL_SCANCODE_X;
    g_key_b     = SDL_SCANCODE_Z;
    snprintf(g_settings_notice, sizeof(g_settings_notice), "KEYBOARD CONTROLS RESET TO DEFAULT.");
    g_settings_notice_timer = 120;
  } else if(item == 7) {
    g_controller_style_xbox = !g_controller_style_xbox;
  } else if(item == 8) {
    g_joystick_as_mouse = !g_joystick_as_mouse;
  } else if(item == 9) {
    g_settings_page = 0;
  }
}

static int run_settings_modal_loop(void) {
  int running = 1;
  g_settings_quit = 0;
  g_settings_page = 0;
  g_waiting_for_key = -1;
  int was_audio_playing = (audio && audio_started);
  if(was_audio_playing) {
    SDL_PauseAudioDevice(audio, 1);
  }

  uint8_t prev_modal_pad = 0xFF;
  int prev_start = 1;

  while(g_settings_open && running) {
    SDL_Event event;
    while(SDL_PollEvent(&event)) {
      if(event.type == SDL_QUIT) {
        running = 0;
      } else if(event.type == SDL_CONTROLLERDEVICEADDED && !controller) {
        controller = SDL_GameControllerOpen(event.cdevice.which);
      } else if(event.type == SDL_CONTROLLERDEVICEREMOVED && controller &&
                event.cdevice.which == SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(controller))) {
        SDL_GameControllerClose(controller);
        controller = NULL;
      } else if(event.type == SDL_MOUSEMOTION) {
        update_wide_cursor(event.motion.x, event.motion.y);
        int mx = 35, my = 8, mw = 356;
        if(g_waiting_for_key < 0 && wide_cursor_x >= mx + 8 && wide_cursor_x < mx + mw - 8) {
          if(g_settings_page == 0) {
            for(int i = 0; i < kNumSettingsItems; i++) {
              int ry = my + 26 + i * 21;
              if(wide_cursor_y >= ry - 3 && wide_cursor_y < ry + 15) {
                g_settings_cursor = i;
                break;
              }
            }
          } else if(g_settings_page == 1) {
            for(int i = 0; i < kNumControlsItems; i++) {
              int ry = controls_row_y(i, my);
              if(wide_cursor_y >= ry - 2 && wide_cursor_y < ry + 11) {
                g_controls_cursor = i;
                break;
              }
            }
          }
        }
      } else if(event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT) {
        update_wide_cursor(event.button.x, event.button.y);
        int mx = 35, my = 8, mw = 356, mh = 224;
        if(g_waiting_for_key >= 0) {
          g_waiting_for_key = -1;
        } else if(wide_cursor_x < mx || wide_cursor_x >= mx + mw || wide_cursor_y < my || wide_cursor_y >= my + mh) {
          g_settings_open = 0;
          g_ignore_next_mouse_up = 1;
        } else if(g_settings_page == 2) {
          g_settings_page = 0;
        } else if(g_settings_page == 0) {
          for(int i = 0; i < kNumSettingsItems; i++) {
            int ry = my + 26 + i * 21;
            if(wide_cursor_y >= ry - 3 && wide_cursor_y < ry + 15) {
              g_settings_cursor = i;
              if(i == 2) {
                int bx = mx + 194, bw = 104;
                if(wide_cursor_x >= bx - 6 && wide_cursor_x <= bx + bw + 6) {
                  int pct = (wide_cursor_x - bx) * 100 / bw;
                  if(pct < 0) pct = 0;
                  if(pct > 100) pct = 100;
                  g_master_volume = (pct + 2) / 5 * 5;
                } else {
                  adjust_settings_item(i, 1);
                }
              } else {
                adjust_settings_item(i, 1);
              }
              if(!g_settings_open) {
                g_ignore_next_mouse_up = 1;
              }
              break;
            }
          }
        } else if(g_settings_page == 1) {
          for(int i = 0; i < kNumControlsItems; i++) {
            int ry = controls_row_y(i, my);
            if(wide_cursor_y >= ry - 2 && wide_cursor_y < ry + 11) {
              g_controls_cursor = i;
              adjust_controls_item(i, 1);
              break;
            }
          }
        }
      } else if(event.type == SDL_KEYDOWN && !event.key.repeat) {
        SDL_Scancode sc = event.key.keysym.scancode;
        if(g_waiting_for_key >= 0) {
          if(sc == SDL_SCANCODE_ESCAPE || sc == SDL_SCANCODE_RETURN) {
            snprintf(g_settings_notice, sizeof(g_settings_notice), "ALERT: ESC AND ENTER ARE RESERVED FOR MENU!");
            g_settings_notice_timer = 140;
          } else {
            const char *bind_names[6] = { "UP", "DOWN", "LEFT", "RIGHT", "A (SELECT)", "B (CANCEL)" };
            int dup_idx = -1;
            for(int k = 0; k < 6; k++) {
              if(k != g_waiting_for_key && *control_key_ptr(k) == sc) {
                dup_idx = k;
                break;
              }
            }
            if(dup_idx >= 0) {
              char kname[20];
              scancode_upper_label(sc, kname, sizeof(kname));
              snprintf(g_settings_notice, sizeof(g_settings_notice), "DUPLICATE KEY: [%s] ALREADY BOUND TO %s!", kname, bind_names[dup_idx]);
              g_settings_notice_timer = 150;
            } else {
              SDL_Scancode *target = control_key_ptr(g_waiting_for_key);
              if(target) *target = sc;
              g_settings_notice[0] = '\0';
              g_settings_notice_timer = 0;
            }
          }
          g_waiting_for_key = -1;
        } else if(sc == SDL_SCANCODE_ESCAPE) {
          g_settings_open = 0;
        } else if(g_settings_page == 2) {
          if(sc == g_key_b || sc == SDL_SCANCODE_Z || sc == SDL_SCANCODE_BACKSPACE ||
             sc == g_key_a || sc == SDL_SCANCODE_SPACE || sc == SDL_SCANCODE_RETURN) {
            g_settings_page = 0;
          }
        } else if(g_settings_page == 1) {
          if(sc == g_key_b || sc == SDL_SCANCODE_Z || sc == SDL_SCANCODE_BACKSPACE) {
            g_settings_page = 0;
          } else if(sc == g_key_up || sc == SDL_SCANCODE_UP) {
            g_controls_cursor = (g_controls_cursor + kNumControlsItems - 1) % kNumControlsItems;
          } else if(sc == g_key_down || sc == SDL_SCANCODE_DOWN) {
            g_controls_cursor = (g_controls_cursor + 1) % kNumControlsItems;
          } else if(sc == g_key_left || sc == SDL_SCANCODE_LEFT) {
            if(g_controls_cursor == 7 || g_controls_cursor == 8) adjust_controls_item(g_controls_cursor, -1);
          } else if(sc == g_key_right || sc == SDL_SCANCODE_RIGHT) {
            if(g_controls_cursor == 7 || g_controls_cursor == 8) adjust_controls_item(g_controls_cursor, 1);
          } else if(sc == g_key_a || sc == SDL_SCANCODE_SPACE || sc == SDL_SCANCODE_RETURN) {
            adjust_controls_item(g_controls_cursor, 1);
          }
        } else {
          if(sc == g_key_b || sc == SDL_SCANCODE_Z || sc == SDL_SCANCODE_BACKSPACE) {
            g_settings_open = 0;
          } else if(sc == g_key_up || sc == SDL_SCANCODE_UP) {
            g_settings_cursor = (g_settings_cursor + kNumSettingsItems - 1) % kNumSettingsItems;
          } else if(sc == g_key_down || sc == SDL_SCANCODE_DOWN) {
            g_settings_cursor = (g_settings_cursor + 1) % kNumSettingsItems;
          } else if(sc == g_key_left || sc == SDL_SCANCODE_LEFT) {
            adjust_settings_item(g_settings_cursor, -1);
          } else if(sc == g_key_right || sc == SDL_SCANCODE_RIGHT) {
            adjust_settings_item(g_settings_cursor, 1);
          } else if(sc == g_key_a || sc == SDL_SCANCODE_SPACE || sc == SDL_SCANCODE_RETURN) {
            adjust_settings_item(g_settings_cursor, 1);
          }
        }
      }
    }

    uint8_t cur_pad = 0;
    int cur_start = 0;
    if(controller) {
      SDL_GameControllerButton confirm_btn = g_controller_style_xbox
        ? SDL_CONTROLLER_BUTTON_A : SDL_CONTROLLER_BUTTON_B;
      SDL_GameControllerButton cancel_btn = g_controller_style_xbox
        ? SDL_CONTROLLER_BUTTON_B : SDL_CONTROLLER_BUTTON_A;
      if(SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_DPAD_UP)) cur_pad |= kPadUp;
      if(SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_DPAD_DOWN)) cur_pad |= kPadDown;
      if(SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_DPAD_LEFT)) cur_pad |= kPadLeft;
      if(SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) cur_pad |= kPadRight;
      if(SDL_GameControllerGetButton(controller, confirm_btn)) cur_pad |= kPadA;
      if(SDL_GameControllerGetButton(controller, cancel_btn)) cur_pad |= kPadB;
      if(!g_joystick_as_mouse) {
        int lx = SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_LEFTX);
        int ly = SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_LEFTY);
        if(ly < -kStickDeadZone) cur_pad |= kPadUp;
        if(ly > kStickDeadZone) cur_pad |= kPadDown;
        if(lx < -kStickDeadZone) cur_pad |= kPadLeft;
        if(lx > kStickDeadZone) cur_pad |= kPadRight;
      }
      cur_start = SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_START) ? 1 : 0;
    }

    (void)cur_start;
    (void)prev_start;

    uint8_t pressed = cur_pad & ~prev_modal_pad;
    prev_modal_pad = cur_pad;

    if(g_waiting_for_key < 0) {
      if(g_settings_page == 2) {
        if(pressed & (kPadA | kPadB)) {
          g_settings_page = 0;
        }
      } else if(g_settings_page == 1) {
        if(pressed & kPadUp) {
          g_controls_cursor = (g_controls_cursor + kNumControlsItems - 1) % kNumControlsItems;
        } else if(pressed & kPadDown) {
          g_controls_cursor = (g_controls_cursor + 1) % kNumControlsItems;
        } else if(pressed & kPadLeft) {
          if(g_controls_cursor == 7 || g_controls_cursor == 8) adjust_controls_item(g_controls_cursor, -1);
        } else if(pressed & kPadRight) {
          if(g_controls_cursor == 7 || g_controls_cursor == 8) adjust_controls_item(g_controls_cursor, 1);
        } else if(pressed & kPadA) {
          adjust_controls_item(g_controls_cursor, 1);
        } else if(pressed & kPadB) {
          g_settings_page = 0;
        }
      } else {
        if(pressed & kPadUp) {
          g_settings_cursor = (g_settings_cursor + kNumSettingsItems - 1) % kNumSettingsItems;
        } else if(pressed & kPadDown) {
          g_settings_cursor = (g_settings_cursor + 1) % kNumSettingsItems;
        } else if(pressed & kPadLeft) {
          adjust_settings_item(g_settings_cursor, -1);
        } else if(pressed & kPadRight) {
          adjust_settings_item(g_settings_cursor, 1);
        } else if(pressed & kPadA) {
          adjust_settings_item(g_settings_cursor, 1);
        } else if(pressed & kPadB) {
          g_settings_open = 0;
        }
      }
    }

    if(g_settings_notice_timer > 0) {
      g_settings_notice_timer--;
    }

    render_frozen_game_scene();
    render_settings_menu_overlay();
    SDL_RenderPresent(renderer);

    SDL_Delay(16);
  }

  save_user_config();
  g_ignore_pad_until_release = read_buttons();
  if(g_settings_quit) {
    running = 0;
  }

  window_open_ticks = SDL_GetTicks();
  next_frame = SDL_GetPerformanceCounter();
  if(was_audio_playing && running) {
    SDL_PauseAudioDevice(audio, 0);
  }
  return running;
}

int platform_frame(const uint32_t *rgb, uint8_t *pad, const char *screenshot) {
  int running = 1;
  int toggle_settings = 0;
  SDL_Event event;
  while(SDL_PollEvent(&event)) {
    if(event.type == SDL_QUIT) {
      running = 0;
    } else if(event.type == SDL_CONTROLLERDEVICEADDED && !controller) {
      controller = SDL_GameControllerOpen(event.cdevice.which);
    } else if(event.type == SDL_CONTROLLERDEVICEREMOVED && controller &&
              event.cdevice.which == SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(controller))) {
      SDL_GameControllerClose(controller);
      controller = NULL;
    } else if(event.type == SDL_KEYDOWN && !event.key.repeat &&
              (event.key.keysym.scancode == SDL_SCANCODE_ESCAPE || event.key.keysym.scancode == SDL_SCANCODE_RETURN)) {
      if(mouse_captured) {
        set_mouse_captured(0);
      }
      toggle_settings = 1;
    } else {
      if(g_ignore_next_mouse_up && event.type == SDL_MOUSEBUTTONUP) {
        g_ignore_next_mouse_up = 0;
      } else {
        pointer_event(&event);
      }
    }
  }
  // Smooth analog stick -> mouse cursor movement when "Joystick as Mouse" is checked
  if(g_joystick_as_mouse && controller && g_pointer_on) {
    static float stick_fx = -1.0f;
    static float stick_fy = -1.0f;
    if(stick_fx < 0.0f || !mouse_moved_this_frame) {
      // Sync sub-pixel accumulator with current wide cursor when idle or after D-pad/mouse jump
      if(stick_fx < 0.0f || (int)(stick_fx + 0.6f) != wide_cursor_x || (int)(stick_fy + 0.6f) != wide_cursor_y) {
        stick_fx = (float)wide_cursor_x;
        stick_fy = (float)wide_cursor_y;
      }
    }
    int raw_x = SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_LEFTX);
    int raw_y = SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_LEFTY);
    float nx_axis = (float)raw_x / 32767.0f;
    float ny_axis = (float)raw_y / 32767.0f;
    float mag = sqrtf(nx_axis * nx_axis + ny_axis * ny_axis);
    const float kAnalogDeadzone = 0.18f;
    if(mag > kAnalogDeadzone) {
      float norm = (mag - kAnalogDeadzone) / (1.0f - kAnalogDeadzone);
      if(norm > 1.0f) norm = 1.0f;
      // Blend linear + quadratic curve for fine pixel aim at low tilt and swift full-screen sweep at max tilt
      float speed = (0.45f * norm + 0.65f * norm * norm) * 4.2f;
      float dir_x = nx_axis / mag;
      float dir_y = ny_axis / mag;
      stick_fx += dir_x * speed;
      stick_fy += dir_y * speed;
      if(stick_fx < 0.0f) stick_fx = 0.0f;
      if(stick_fx > (float)(kWideWidth - 1)) stick_fx = (float)(kWideWidth - 1);
      if(stick_fy < 0.0f) stick_fy = 0.0f;
      if(stick_fy > (float)(kPictureHeight - 1)) stick_fy = (float)(kPictureHeight - 1);

      int new_wx = (int)(stick_fx + 0.6f);
      int new_wy = (int)(stick_fy + 0.6f);
      update_wide_cursor(new_wx, new_wy);

      int nes_x = 0, nes_y = 0;
      if(map_wide_to_nes(new_wx, new_wy, &nes_x, &nes_y)) {
        pointer_move(nes_x, nes_y);
      }
    }
  }

  *pad = read_buttons();
  if(title_skip_pulse > 0) {
    *pad |= (kPadStart | kPadA);
    title_skip_pulse--;
  }
  if(layout_mode == 1) {
    if(prev_inv_page_guard != 0xFF && inventory_page != prev_inv_page_guard) {
      if(text_dismiss_cooldown < 30) {
        text_dismiss_cooldown = 30;
      }
      pointer_button(0, 0);
    }
    prev_inv_page_guard = inventory_page;
  } else {
    prev_inv_page_guard = 0xFF;
  }

  int in_text_box = (layout_mode == 2 || (layout_mode == 1 && (split_nametable != 0 || text_window_drawn != 0 || text_keep_open != 0)));
  if(in_text_box) {
    text_dismiss_cooldown = 45;
  } else if(text_dismiss_cooldown > 0) {
    text_dismiss_cooldown--;
    // Suppress residual A-button presses while the inventory page-flip animation finishes
    if(mouse_a_pulse == 0) {
      *pad &= ~kPadA;
    }
  }
  if(mouse_a_pulse > 0) {
    *pad |= kPadA;
    mouse_a_pulse--;
  }
  if(mouse_captured && (layout_mode == 2 || (layout_mode == 1 && (split_nametable != 0 || text_window_drawn != 0 || text_keep_open != 0)))) {
    if(SDL_GetMouseState(NULL, NULL) & SDL_BUTTON_LMASK) {
      *pad |= kPadA;
    }
  }
  if(layout_mode == 3 && title_wait_release) {
    uint32_t mstate = SDL_GetMouseState(NULL, NULL);
    if(((*pad) & (kPadA | kPadStart)) == 0 && (mstate & SDL_BUTTON_LMASK) == 0 &&
       (SDL_GetTicks() - title_entered_ticks >= 300)) {
      title_wait_release = 0;
    } else {
      *pad &= ~(kPadA | kPadStart);
    }
  }
  if(g_ignore_pad_until_release) {
    if(((*pad) & g_ignore_pad_until_release) == 0) {
      g_ignore_pad_until_release = 0;
    } else {
      *pad &= ~g_ignore_pad_until_release;
    }
  }

  static int prev_start_btn = 0;
  int cur_start_btn = 0;
  if(controller) {
    cur_start_btn = SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_START) ? 1 : 0;
  }
  if(cur_start_btn && !prev_start_btn) {
    toggle_settings = 1;
  }
  prev_start_btn = cur_start_btn;

  SDL_UpdateTexture(texture, NULL, rgb, kPictureWidth * (int)sizeof(rgb[0]));
  SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
  SDL_RenderClear(renderer);

  layout_mode = detect_layout_mode();

  if(layout_mode == 1) {
    SDL_RenderCopy(renderer, texture, &kSrcScene, &kDstScene);
    render_remastered_notebook();
    render_remastered_commands();
  } else if(layout_mode == 2) {
    SDL_RenderCopy(renderer, texture, &kSrcDialogLeft, &kDstDialogLeft);
    SDL_RenderCopy(renderer, texture, &kSrcDialogRight, &kDstDialogRight);
  } else if(layout_mode == 3) {
    static int prev_layout_for_title = 0;
    if(prev_layout_for_title != 3) {
      title_entered_ticks = SDL_GetTicks();
      title_wait_release = 1;
      pointer_button(0, 0);
      // Keep the wide mouse cursor exactly where the user placed it; sync NES pointer to it
      int init_nx = 0xA4, init_ny = 0x9C;
      if(map_wide_to_nes(wide_cursor_x, wide_cursor_y, &init_nx, &init_ny)) {
        pointer_move(init_nx, init_ny);
      }
    }
    prev_layout_for_title = 3;
    render_remastered_title_screen();
  } else {
    SDL_Rect dst = {kWideOffsetX, 0, kPictureWidth, kPictureHeight};
    SDL_RenderCopy(renderer, texture, NULL, &dst);
  }

  // Widescreen D-pad / stick spatial navigation with exact Y preservation & timed pause across panel jumps
  static uint8_t prev_pad_bridge = 0;
  static uint8_t locked_dir_mask = 0;
  static int locked_dir_frames = 0;
  static int locked_wide_y = -1;

  if(locked_dir_frames > 0 && ((*pad) & locked_dir_mask) != 0) {
    *pad &= ~locked_dir_mask;
    locked_dir_frames--;
    if(locked_dir_frames == 0) {
      locked_dir_mask = 0;
    }
  } else {
    locked_dir_mask = 0;
    locked_dir_frames = 0;
  }

  uint8_t newly_pressed = (*pad) & ~prev_pad_bridge;
  prev_pad_bridge = *pad;

  if(mouse_moved_this_frame) {
    locked_wide_y = -1;
  }

  if(g_pointer_on && layout_mode == 1 && split_nametable == 0 && text_window_drawn == 0) {
    // Prevent controller/keyboard 'A' button (0x01) from triggering actions in the black bars above/below the photo
    if(wide_cursor_x < 240 && (wide_cursor_y < kDstScene.y || wide_cursor_y >= kDstScene.y + kDstScene.h)) {
      *pad &= ~0x01;
    }
    int wx = wide_cursor_x;
    int wy = wide_cursor_y;
    int handled = 0;

    if(wx < 240) {
      // Currently in Left Column (x: 2..183, y: 0..239; photo is y: 27..211, black bars are y: 0..26 and 212..239)
      if(((*pad) & 0x80) != 0 && wx >= 229) {
        // Crossing Right into Right Panels -> land on Column 0 / Notebook row and pause briefly before scrolling
        int card_x = kDstCommands.x + 6;
      int card_y = kDstCommands.y;
      int card_w = kDstCommands.w - 6;
      int card_h = kDstCommands.h;
        int col_w = card_w / 4;
        int row_h = card_h / 4;

        wx = card_x + col_w / 2;
        if(wy < 171) {
          int row = (wy - (kDstInv.y + 27)) / 19;
          if(row < 0) row = 0;
          if(row > 6) row = 6;
          wy = kDstInv.y + 36 + row * 19;
        } else {
          int row = (wy - card_y) / row_h;
          if(row < 0) row = 0;
          if(row > 3) row = 3;
          wy = card_y + row * row_h + row_h / 2;
        }
        locked_wide_y = wy;
        handled = 1;
      } else if(((*pad) & 0x10) != 0 && wy <= 1) {
        // Passing past top edge of screen -> wrap to bottom of left column (black bar) while keeping current X
        int keep_nx = kSrcScene.x + (wx - kDstScene.x) * kSrcScene.w / kDstScene.w;
        if(keep_nx < kSrcScene.x) keep_nx = kSrcScene.x;
        if(keep_nx >= kSrcScene.x + kSrcScene.w) keep_nx = kSrcScene.x + kSrcScene.w - 1;
        wide_cursor_y = 238;
        wide_cursor_seen = 1;
        locked_wide_y = 238;
        pointer_move(keep_nx, 0x8A);
        *pad &= ~0x10;
      } else if(((*pad) & 0x20) != 0 && wy >= 238) {
        // Passing past bottom edge of screen -> wrap to top of left column (black bar) while keeping current X
        int keep_nx = kSrcScene.x + (wx - kDstScene.x) * kSrcScene.w / kDstScene.w;
        if(keep_nx < kSrcScene.x) keep_nx = kSrcScene.x;
        if(keep_nx >= kSrcScene.x + kSrcScene.w) keep_nx = kSrcScene.x + kSrcScene.w - 1;
        wide_cursor_y = 1;
        wide_cursor_seen = 1;
        locked_wide_y = 1;
        pointer_move(keep_nx, 0x22);
        *pad &= ~0x20;
      } else if(((*pad) & (0x10 | 0x20 | 0x40 | 0x80)) != 0) {
        int dx = (((*pad) & 0x80) ? 2 : 0) - (((*pad) & 0x40) ? 2 : 0);
        int dy = (((*pad) & 0x20) ? 2 : 0) - (((*pad) & 0x10) ? 2 : 0);
        int next_wx = wx + dx;
        int next_wy = wy + dy;
        if(next_wx < 0) next_wx = 0;
        if(next_wx > 233) next_wx = 233;

        int in_black_now = (wy < kDstScene.y || wy >= kDstScene.y + kDstScene.h);
        int in_black_next = (next_wy < kDstScene.y + 3 || next_wy >= kDstScene.y + kDstScene.h - 3);

        if(in_black_next) {
          // Move freely in all 4 directions inside the top/bottom black bars without NES photo clamping
          wide_cursor_x = next_wx;
          wide_cursor_y = next_wy;
          wide_cursor_seen = 1;
          locked_wide_y = next_wy;
          *pad &= ~(0x10 | 0x20 | 0x40 | 0x80);
        } else if(in_black_now && !in_black_next) {
          // Re-entering the photo from a top/bottom black bar -> preserve current X and sync NES cursor
          int keep_nx = kSrcScene.x + (next_wx - kDstScene.x) * kSrcScene.w / kDstScene.w;
          int keep_ny = kSrcScene.y + (next_wy - kDstScene.y) * kSrcScene.h / kDstScene.h;
          if(keep_nx < kSrcScene.x) keep_nx = kSrcScene.x;
          if(keep_nx >= kSrcScene.x + kSrcScene.w) keep_nx = kSrcScene.x + kSrcScene.w - 1;
          if(keep_ny < kSrcScene.y) keep_ny = kSrcScene.y;
          if(keep_ny >= kSrcScene.y + kSrcScene.h - 4) keep_ny = kSrcScene.y + kSrcScene.h - 4;
          wide_cursor_x = next_wx;
          wide_cursor_y = next_wy;
          wide_cursor_seen = 1;
          locked_wide_y = -1;
          pointer_move(keep_nx, keep_ny);
          *pad &= ~(0x10 | 0x20 | 0x40 | 0x80);
        } else {
          locked_wide_y = -1;
        }
      }
    } else if(wy < 171) {
      // Currently in Upper-Right Notebook (x: 187..424, y: 4..148)
      if((newly_pressed & 0x40) != 0) {
        // Crossing Left into Left Room -> preserve exact Y position
        wx = 231;
        locked_wide_y = wy;
        handled = 1;
      } else if((newly_pressed & 0x10) != 0 && wy < 43) {
        wy = 224;
        locked_wide_y = -1;
        handled = 1;
      } else if((newly_pressed & 0x20) != 0 && wy >= 143) {
        wy = 180;
        locked_wide_y = -1;
        handled = 1;
      } else if((newly_pressed & (0x10 | 0x20)) != 0) {
        locked_wide_y = -1;
      }
    } else {
      // Currently in Lower-Right Command / Exits / Page Card (x: 187..424, y: 152..236)
      int card_x = kDstCommands.x + 6;
      int card_y = kDstCommands.y;
      int card_w = kDstCommands.w - 6;
      int card_h = kDstCommands.h;
      int col_w = card_w / 4;
      int row_h = card_h / 4;
      int col = (wx - card_x) / col_w;
      int row = (wy - card_y) / row_h;
      if(col < 0) col = 0;
      if(col > 3) col = 3;
      if(row < 0) row = 0;
      if(row > 3) row = 3;

      static int prev_cmd_col = -1;
      if(((*pad) & 0x40) != 0) {
        if(col == 1 && prev_cmd_col >= 2) {
          // Arrived on middle column (OPEN / TAKE / LEAVE / USE) from Exits/Note -> pause at the same cadence as holding Right
          locked_dir_mask = 0x40;
          locked_dir_frames = 14;
          *pad &= ~0x40;
        } else if(col == 1) {
          // Left from OPEN / TAKE / LEAVE / USE (tapped or held after middle-column dwell) -> step cleanly onto Column 0
          wx = card_x + col_w / 2;
          wy = card_y + row * row_h + row_h / 2;
          locked_wide_y = wy;
          handled = 1;
        } else if(col == 0) {
          // Left from EXAM. / SPEAK / HIT / CLOSE (tapped or held after brief pause) -> cross into Left Frame preserving exact Y
          wx = 231;
          locked_wide_y = wy;
          handled = 1;
        }
      } else if((newly_pressed & 0x10) != 0 && row == 0) {
        // Up from top row of Lower-Right Card -> move into bottom row of Upper-Right Notebook
        wy = 152;
        locked_wide_y = -1;
        handled = 1;
      } else if((newly_pressed & 0x20) != 0 && row == 3) {
        // Down from bottom row of Lower-Right Card -> wrap to top row of Upper-Right Notebook
        wy = 34;
        locked_wide_y = -1;
        handled = 1;
      } else if((newly_pressed & (0x10 | 0x20)) != 0) {
        locked_wide_y = -1;
      }
      prev_cmd_col = col;
    }
    if(handled) {
      int nx = 0, ny = 0;
      if(map_wide_to_nes(wx, wy, &nx, &ny)) {
        wide_cursor_x = wx;
        wide_cursor_y = wy;
        wide_cursor_seen = 1;
        pointer_move(nx, ny);
      } else if(wx < 187 && (wy < kDstScene.y || wy >= kDstScene.y + kDstScene.h)) {
        // Crossing into the top/bottom black bar of the left column (e.g. Left from CLOSE):
        // move wide cursor directly and keep underlying NES pointer inside kModePicture so commands don't steal focus
        wide_cursor_x = wx;
        wide_cursor_y = wy;
        wide_cursor_seen = 1;
        pointer_move(0x78, (wy < kDstScene.y) ? 0x22 : 0x8A);
      }
      locked_dir_mask = (*pad) & (0x10 | 0x20 | 0x40 | 0x80);
      locked_dir_frames = 14;
      *pad &= ~(0x10 | 0x20 | 0x40 | 0x80);
    }
  }

  static int last_nes_px = -1, last_nes_py = -1;
  int dpad_active = (((*pad) & (0x10 | 0x20 | 0x40 | 0x80)) != 0 || locked_dir_frames > 0);
  if(g_pointer_on && (cursor_x != last_nes_px || cursor_y != last_nes_py)) {
    last_nes_px = cursor_x;
    last_nes_py = cursor_y;
    int in_left_black_bar = (layout_mode == 1 && wide_cursor_x < 240 &&
                             (wide_cursor_y < kDstScene.y || wide_cursor_y >= kDstScene.y + kDstScene.h));
    if(dpad_active && !mouse_moved_this_frame && !in_left_black_bar) {
      int mapped_x = wide_cursor_x, mapped_y = wide_cursor_y;
      map_nes_to_wide(cursor_x, cursor_y, &mapped_x, &mapped_y);
      wide_cursor_x = mapped_x;
      wide_cursor_y = (locked_wide_y >= 0) ? locked_wide_y : mapped_y;
      wide_cursor_seen = 1;
    }
  }
  mouse_moved_this_frame = 0;

  if(g_pointer_on && cursor_texture) {
    SDL_Rect cursor_dst = {wide_cursor_x - 5, wide_cursor_y, 16, 16};
    SDL_RenderCopy(renderer, cursor_texture, NULL, &cursor_dst);
  }

  if(screenshot) {
    write_screenshot(screenshot);
  }
  if(toggle_settings && running) {
    if(mouse_captured) {
      set_mouse_captured(0);
    }
    g_settings_open = 1;
    g_settings_notice[0] = '\0';
    g_settings_notice_timer = 0;
    *pad = 0;
    running = run_settings_modal_loop();
  } else {
    SDL_RenderPresent(renderer);
  }

  Uint64 frequency = SDL_GetPerformanceFrequency();
  double frame_time = (double)frequency / kFramesPerSecond;
  if(audio_started) {
    double target = (double)audio_rate / kFramesPerSecond * kAudioTargetFrames;
    double error = ((double)audio_waiting() - target) / target;
    frame_time *= 1.0 + (error > 1 ? 1 : error < -1 ? -1 : error) * 0.01;
  }
  next_frame += (Uint64)frame_time;
  Uint64 now = SDL_GetPerformanceCounter();
  if(now > next_frame + frequency / 4) {
    next_frame = now;
  }
  while(now < next_frame) {
    Uint64 ms = (next_frame - now) * 1000 / frequency;
    if(ms > 2) {
      SDL_Delay((Uint32)(ms - 2));
    }
    now = SDL_GetPerformanceCounter();
  }
  return running;
}

void platform_close(void) {
  if(audio) {
    SDL_CloseAudioDevice(audio);
  }
  if(controller) {
    SDL_GameControllerClose(controller);
  }
  if(custom_notepad_tex) {
    SDL_DestroyTexture(custom_notepad_tex);
  }
  if(custom_typewriter_tex) {
    SDL_DestroyTexture(custom_typewriter_tex);
  }
  if(custom_bullet_tex) {
    SDL_DestroyTexture(custom_bullet_tex);
  }
  if(cursor_texture) {
    SDL_DestroyTexture(cursor_texture);
  }
  SDL_DestroyTexture(texture);
  SDL_DestroyRenderer(renderer);
  SDL_DestroyWindow(window);
  SDL_Quit();
}












































































