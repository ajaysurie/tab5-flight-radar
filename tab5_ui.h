#pragma once
// Shared drawing helpers for the Tab5 screens.
#include <string>
#include "lvgl.h"

namespace tab5 {

inline constexpr uint32_t INK = 0x040C08, GREEN = 0x00E66E, SOFT = 0x9AE6B4, DIM = 0x6E8273, EDGE = 0x00A050,
                          TEXT = 0xD2E6D7, AMBER = 0xFFD24A, RED = 0xFF4040, CYAN = 0x4DE8FF;

inline void set_text(lv_obj_t *label, const std::string &text) {
  if (label && text != lv_label_get_text(label)) lv_label_set_text(label, text.c_str());
}

inline void set_shown(lv_obj_t *o, bool shown) {
  if (!o || shown != lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return;
  if (shown) lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

inline void set_color(lv_obj_t *label, uint32_t color) {
  if (label) lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
}

inline lv_obj_t *mk_box(lv_obj_t *parent, int x, int y, int w, int h) {
  lv_obj_t *o = lv_obj_create(parent);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, h);
  lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_radius(o, 0, 0);
  lv_obj_set_style_bg_color(o, lv_color_hex(INK), 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(o, 0, 0);
  lv_obj_set_style_pad_all(o, 0, 0);
  return o;
}

inline lv_obj_t *mk_label(lv_obj_t *parent, int x, int y, int w, const lv_font_t *font, uint32_t color) {
  lv_obj_t *l = lv_label_create(parent);
  lv_obj_set_pos(l, x, y);
  if (w > 0) {
    lv_obj_set_size(l, w, lv_font_get_line_height(font));
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
  }
  lv_obj_set_style_text_font(l, font, 0);
  set_color(l, color);
  lv_label_set_text(l, "");
  return l;
}

inline lv_obj_t *mk_btn(lv_obj_t *parent, int x, int y, int w, int h, const char *txt, const lv_font_t *font,
                        lv_obj_t **out_lbl = nullptr) {
  lv_obj_t *b = lv_btn_create(parent);
  lv_obj_set_pos(b, x, y);
  lv_obj_set_size(b, w, h);
  lv_obj_set_style_radius(b, 6, 0);
  lv_obj_set_style_bg_color(b, lv_color_hex(INK), 0);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(b, 2, 0);
  lv_obj_set_style_border_color(b, lv_color_hex(EDGE), 0);
  lv_obj_set_style_shadow_width(b, 0, 0);
  lv_obj_set_style_pad_all(b, 0, 0);
  lv_obj_t *l = lv_label_create(b);
  lv_obj_set_style_text_font(l, font, 0);
  set_color(l, 0x00C060);
  lv_label_set_text(l, txt);
  lv_obj_center(l);
  if (out_lbl) *out_lbl = l;
  return b;
}

// Filled when on, outlined when off, like the buttons under the clock.
inline void light(lv_obj_t *btn, lv_obj_t *label, bool on, uint32_t color) {
  lv_obj_set_style_bg_color(btn, lv_color_hex(on ? color : INK), 0);
  lv_obj_set_style_border_color(btn, lv_color_hex(on ? color : EDGE), 0);
  set_color(label, on ? 0x04180C : 0x00C060);
}

struct Fonts {
  const lv_font_t *big, *mid, *small;  // 42, 33 and 21 px
};

}  // namespace tab5
