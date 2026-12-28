#pragma once
// M5Stack Tab5 Flight Radar enhancements:
//   1. LiveATC streaming audio controls (+ optional Companion API Auto-Tune & backup failover)
//   2. On-screen Zoom (- / range / +) + 2-finger pinch-to-zoom
//   3. Overhead (<4 mi) & Heavy/Rare/Military/Heli (<12 mi) Spotter Banner + Radar Chime
//   4. INA226 2S NP-F550 real battery % & charging badge next to Wi-Fi icon
//   5. BMI270 auto-rotate 180° (90° <-> 270°, off by default)
//   6. Full city-name route expansion via airport_cities.h
//   7. Optional Companion API overlays: FAA delay/METAR bar, operator/reg/special tags,
//      and hardware-decoded 240x120 aircraft photos with attribution
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "airport_cities.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"
#include "lvgl.h"
#include "tab5_companion.h"

namespace tab5 {

static const char *const TAG = "tab5";

// ---- Built-in fallback HTTP MP3 LiveATC streams (s1-fmt2.liveatc.net) ----
struct AtcFeed {
  std::string label;
  std::string freq;
  std::string url;
  std::string backup;
};

static inline std::vector<AtcFeed> default_feeds() {
  return {
      {"EWR TWR",  "118.3",   "http://s1-fmt2.liveatc.net/kewr_twr",   "http://s1-fmt2.liveatc.net/kewr_twr_sf1"},
      {"EWR ATIS", "134.825", "http://s1-fmt2.liveatc.net/kewr_atis",  ""},
      {"EWR APP",  "",        "http://s1-fmt2.liveatc.net/kewr_app_n", "http://s1-fmt2.liveatc.net/kewr_app_final"},
      {"EWR DEP",  "119.2",   "http://s1-fmt2.liveatc.net/kewr_dep",   ""},
      {"JFK TWR",  "119.1",   "http://s1-fmt2.liveatc.net/kjfk_twr",   ""},
      {"JFK GND",  "121.9",   "http://s1-fmt2.liveatc.net/kjfk_gnd",   ""},
  };
}

inline std::vector<AtcFeed> g_feeds = default_feeds();

// ---- Zoom stops (stored internally as km; cleanly align to 10/20/40/75/150/250 mi) ----
static constexpr float ZOOM_KM[] = {16.0f, 32.0f, 64.0f, 120.0f, 240.0f, 400.0f};
static constexpr int ZOOM_N = (int) (sizeof(ZOOM_KM) / sizeof(ZOOM_KM[0]));

// ---- Heavy / Widebody / Military / Helicopter ICAO type spotter list ----
static constexpr const char *HEAVY_TYPES[] = {
    "B744", "B748", "B742", "B74S", "A388", "B77W", "B77L", "B772", "B773",
    "B788", "B789", "B78X", "A359", "A35K", "A346", "A343", "A339", "A333", "A332",
    "MD11", "DC10", "B764", "B763", "AN12", "IL76", "C17",  "C5M",  "C130", "C30J",
    "KC10", "KC46", "K35R", "E3TF", "P8",   "V22",  "B1",   "B2",   "B52",  "F16",
    "F18",  "F18S", "F22",  "F35",  "A10",  "T38",  "H60",  "UH60", "S70",  "S76",
    "S92",  "AW13", "A139", "A109", "EC35", "EC45", "EC55", "B407", "B429", "B206",
    "B412", "B505", "AS50", "AS55", "R44",  "R66",  "CH47", "H47",  "H53",
};

static inline bool is_heavy_or_rare(const std::string &t) {
  if (t.empty()) return false;
  for (const char *h : HEAVY_TYPES) {
    if (t == h) return true;
  }
  return false;
}

// ---- Runtime state ----
inline bool g_built = false;
inline bool g_atc_playing = false;
inline int g_atc_idx = 0;
inline float g_vol = 0.80f;         // User volume 0.20..1.00 (mapped to ES8388 0.82..1.00 = -17..0 dB)
inline bool g_spotter_on = true;
inline bool g_autorot_on = false;   // OFF by default so tilting Tab5 never causes unintended flips

// LiveATC failover state
inline uint32_t g_atc_start_ms = 0;
inline bool g_atc_tried_backup = false;
inline int g_atc_fail_hops = 0;

// Callbacks wired from boards/m5stack_tab5.yaml
inline void (*g_on_atc_play)(const char *url) = nullptr;
inline void (*g_on_atc_stop)() = nullptr;
inline void (*g_on_vol_set)(float vol) = nullptr;
inline void (*g_on_range_set)(float km) = nullptr;
inline void (*g_on_spot_chime)() = nullptr;
inline void (*g_on_select_ac)(int idx) = nullptr;
inline void (*g_on_flip_set)(bool flip) = nullptr;
inline void (*g_on_auto_tune)() = nullptr;
inline bool (*g_get_imperial)() = nullptr;
inline float (*g_get_range_km)() = nullptr;

// LVGL widgets created by build()
inline lv_obj_t *g_atc_btn = nullptr;
inline lv_obj_t *g_atc_btn_l = nullptr;
inline lv_obj_t *g_ch_btn_l = nullptr;
inline lv_obj_t *g_auto_btn = nullptr;
inline lv_obj_t *g_auto_btn_l = nullptr;
inline lv_obj_t *g_spot_btn = nullptr;
inline lv_obj_t *g_spot_btn_l = nullptr;
inline lv_obj_t *g_zoom_lbl = nullptr;
inline lv_obj_t *g_batt_lbl = nullptr;
inline lv_obj_t *g_spot_banner = nullptr;
inline lv_obj_t *g_spot_banner_l = nullptr;
inline uint32_t g_spot_hide_ms = 0;
inline int g_spot_ac_idx = -1;
inline uint32_t g_vol_toast_until_ms = 0;

// Companion API widgets
inline lv_obj_t *g_meta_lbl = nullptr;       // Operator / Reg / Model / Special tag (or tuned airport)
inline lv_obj_t *g_faa_lbl = nullptr;        // Live FAA delay + METAR status bar
inline lv_obj_t *g_photo_card = nullptr;     // PiP 240x120 target photo card (bottom-right of radar)
inline lv_obj_t *g_photo_img = nullptr;
inline lv_obj_t *g_photo_credit_l = nullptr;
inline lv_obj_t *g_photo_close_l = nullptr;
inline lv_image_dsc_t g_photo_dsc{};

// Companion API sync tracking
inline uint32_t g_seen_tune_seq = 0;
inline uint32_t g_seen_status_seq = 0;
inline uint32_t g_seen_ac_seq = 0;
inline uint32_t g_seen_photo_seq = 0;
inline bool g_home_tuned = false;
inline float g_last_tune_lat = 0.0f;
inline float g_last_tune_lon = 0.0f;
inline std::string g_tune_summary;
inline std::string g_cur_sel_hex;
inline bool g_photo_dismissed = false;
inline bool g_photo_ready_for_sel = false;

// Deduplication ring buffer for recently alerted callsigns (10 min cooldown)
struct SeenAlert {
  char cs[12];
  uint32_t ms;
};
inline SeenAlert g_seen[24]{};
inline int g_seen_head = 0;

static inline bool recently_alerted(const std::string &cs, uint32_t now) {
  for (auto &s : g_seen) {
    if (s.cs[0] && cs == s.cs && (now - s.ms) < 600000UL) return true;
  }
  return false;
}

static inline void mark_alerted(const std::string &cs, uint32_t now) {
  snprintf(g_seen[g_seen_head].cs, sizeof(g_seen[g_seen_head].cs), "%s", cs.c_str());
  g_seen[g_seen_head].ms = now;
  g_seen_head = (g_seen_head + 1) % 24;
}

// ---- UI Refresh helpers ----
inline const AtcFeed &cur_feed() {
  if (g_feeds.empty()) g_feeds = default_feeds();
  if (g_atc_idx < 0 || g_atc_idx >= (int) g_feeds.size()) g_atc_idx = 0;
  return g_feeds[g_atc_idx];
}

inline void show_ch_toast(const char *msg, uint32_t duration_ms = 1600UL) {
  if (!g_ch_btn_l) return;
  lv_label_set_text(g_ch_btn_l, msg);
  g_vol_toast_until_ms = millis() + duration_ms;
}

inline void show_vol_toast() {
  int pct = (int) lroundf(g_vol * 100.0f);
  if (pct < 20) pct = 20;
  if (pct > 100) pct = 100;
  char b[16];
  snprintf(b, sizeof(b), "VOL %d%%", pct);
  show_ch_toast(b, 1600UL);
}

inline void sync_atc_ui() {
  if (!g_atc_btn || !g_atc_btn_l || !g_ch_btn_l) return;
  if (g_vol_toast_until_ms == 0 || millis() > g_vol_toast_until_ms) {
    g_vol_toast_until_ms = 0;
    lv_label_set_text(g_ch_btn_l, cur_feed().label.c_str());
  }
  if (g_atc_playing) {
    lv_obj_set_style_bg_color(g_atc_btn, lv_color_hex(0xE8A020), 0);
    lv_obj_set_style_border_color(g_atc_btn, lv_color_hex(0xFFD24A), 0);
    lv_obj_set_style_text_color(g_atc_btn_l, lv_color_hex(0x04180C), 0);
    lv_label_set_text(g_atc_btn_l, "ATC ON");
  } else {
    lv_obj_set_style_bg_color(g_atc_btn, lv_color_hex(0x040C08), 0);
    lv_obj_set_style_border_color(g_atc_btn, lv_color_hex(0x00A050), 0);
    lv_obj_set_style_text_color(g_atc_btn_l, lv_color_hex(0x00C060), 0);
    lv_label_set_text(g_atc_btn_l, "LIVE ATC");
  }
}

inline void start_current_feed(bool reset_hops = true) {
  g_atc_start_ms = millis();
  g_atc_tried_backup = false;
  if (reset_hops) g_atc_fail_hops = 0;
  if (g_on_atc_play) g_on_atc_play(cur_feed().url.c_str());
}

inline void sync_spot_ui() {
  if (!g_spot_btn || !g_spot_btn_l) return;
  if (g_spotter_on) {
    lv_obj_set_style_bg_color(g_spot_btn, lv_color_hex(0x00C060), 0);
    lv_obj_set_style_border_color(g_spot_btn, lv_color_hex(0x00E66E), 0);
    lv_obj_set_style_text_color(g_spot_btn_l, lv_color_hex(0x04180C), 0);
    lv_label_set_text(g_spot_btn_l, "SPOT ON");
  } else {
    lv_obj_set_style_bg_color(g_spot_btn, lv_color_hex(0x040C08), 0);
    lv_obj_set_style_border_color(g_spot_btn, lv_color_hex(0x2E5A40), 0);
    lv_obj_set_style_text_color(g_spot_btn_l, lv_color_hex(0x6E8273), 0);
    lv_label_set_text(g_spot_btn_l, "SPOT");
  }
}

inline void sync_zoom_label(float km, bool imperial) {
  if (!g_zoom_lbl) return;
  char b[16];
  if (imperial) {
    snprintf(b, sizeof(b), "%.0fmi", km * 0.621371f);
  } else {
    snprintf(b, sizeof(b), "%.0fkm", km);
  }
  lv_label_set_text(g_zoom_lbl, b);
}

// dir = -1 (zoom in / smaller range), +1 (zoom out / larger range)
inline void zoom_step(int dir) {
  if (!g_get_range_km || !g_on_range_set) return;
  float cur = g_get_range_km();
  int best = 0;
  float best_d = 1e9f;
  for (int i = 0; i < ZOOM_N; i++) {
    float d = fabsf(ZOOM_KM[i] - cur);
    if (d < best_d) { best_d = d; best = i; }
  }
  int next = best + dir;
  if (next < 0) next = 0;
  if (next >= ZOOM_N) next = ZOOM_N - 1;
  if (next == best && dir < 0 && cur > ZOOM_KM[0] + 1.0f) next = 0;
  if (next == best && dir > 0 && cur < ZOOM_KM[ZOOM_N - 1] - 1.0f) next = ZOOM_N - 1;
  float target = ZOOM_KM[next];
  if (fabsf(target - cur) < 0.5f) return;
  ESP_LOGI(TAG, "Zoom %s -> %.0f km", dir < 0 ? "IN" : "OUT", target);
  g_on_range_set(target);
  sync_zoom_label(target, g_get_imperial ? g_get_imperial() : true);
}

// ---- 2-Finger Pinch-to-Zoom ----
inline bool g_pinch_active = false;
inline float g_pinch_d0 = 0.0f;
inline uint32_t g_pinch_cd_ms = 0;

template <typename TouchVec>
inline void on_touch_pinch(const TouchVec &touches) {
  if (touches.size() == 2) {
    float dx = (float) touches[0].x - (float) touches[1].x;
    float dy = (float) touches[0].y - (float) touches[1].y;
    float d = sqrtf(dx * dx + dy * dy);
    if (d < 40.0f) return;
    uint32_t now = millis();
    if (!g_pinch_active) {
      g_pinch_active = true;
      g_pinch_d0 = d;
    } else if (now - g_pinch_cd_ms > 800) {
      float ratio = d / g_pinch_d0;
      if (ratio > 1.35f) {
        g_pinch_cd_ms = now;
        g_pinch_d0 = d;
        zoom_step(-1);  // Spread fingers -> zoom in
      } else if (ratio < 0.72f) {
        g_pinch_cd_ms = now;
        g_pinch_d0 = d;
        zoom_step(+1);  // Pinch fingers -> zoom out
      }
    }
  } else {
    g_pinch_active = false;
  }
}

// ---- Build Tab5 Overlay Widgets on main_page ----
inline lv_obj_t *mk_btn(lv_obj_t *parent, int x, int y, int w, int h, const char *txt,
                        const lv_font_t *font, lv_obj_t **out_lbl = nullptr) {
  lv_obj_t *b = lv_btn_create(parent);
  lv_obj_set_pos(b, x, y);
  lv_obj_set_size(b, w, h);
  lv_obj_set_style_radius(b, 6, 0);
  lv_obj_set_style_bg_color(b, lv_color_hex(0x040C08), 0);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(b, 2, 0);
  lv_obj_set_style_border_color(b, lv_color_hex(0x00A050), 0);
  lv_obj_set_style_shadow_width(b, 0, 0);
  lv_obj_set_style_pad_all(b, 0, 0);
  lv_obj_t *l = lv_label_create(b);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, lv_color_hex(0x00C060), 0);
  lv_label_set_text(l, txt);
  lv_obj_center(l);
  if (out_lbl) *out_lbl = l;
  return b;
}

inline void build(lv_obj_t *main_page, const lv_font_t *f_small, const lv_font_t *f_mono,
                  const lv_font_t *f_tiny) {
  if (g_built || !main_page) return;
  g_built = true;
  ESP_LOGI(TAG, "Building Tab5 overlay widgets on main_page=%p (companion=%d)",
           (void *) main_page, tab5_comp::enabled() ? 1 : 0);

  // 1. LiveATC + Auto-Tune (when companion enabled) + Volume + Spotter Bar (y=662..706, x=724..1262)
  const int by = 662, bh = 44;
  if (tab5_comp::enabled()) {
    g_atc_btn = mk_btn(main_page, 724, by, 104, bh, "LIVE ATC", f_tiny, &g_atc_btn_l);
    lv_obj_t *ch_btn = mk_btn(main_page, 834, by, 122, bh, cur_feed().label.c_str(), f_tiny, &g_ch_btn_l);
    lv_obj_set_style_border_color(ch_btn, lv_color_hex(0xB07818), 0);
    lv_obj_set_style_text_color(g_ch_btn_l, lv_color_hex(0xFFD24A), 0);
    lv_obj_add_event_cb(ch_btn, [](lv_event_t *) {
      g_vol_toast_until_ms = 0;
      g_atc_idx = (g_atc_idx + 1) % (int) g_feeds.size();
      sync_atc_ui();
      if (g_atc_playing) start_current_feed(true);
    }, LV_EVENT_CLICKED, nullptr);

    g_auto_btn = mk_btn(main_page, 962, by, 72, bh, "AUTO", f_tiny, &g_auto_btn_l);
    lv_obj_set_style_border_color(g_auto_btn, lv_color_hex(0x00A8CC), 0);
    lv_obj_set_style_text_color(g_auto_btn_l, lv_color_hex(0x4DE8FF), 0);
    lv_obj_add_event_cb(g_auto_btn, [](lv_event_t *) {
      show_ch_toast("TUNING..", 4000UL);
      if (g_on_auto_tune) g_on_auto_tune();
    }, LV_EVENT_CLICKED, nullptr);

    lv_obj_t *vd_btn = mk_btn(main_page, 1040, by, 50, bh, "V-", f_tiny);
    lv_obj_add_event_cb(vd_btn, [](lv_event_t *) {
      g_vol = fmaxf(0.20f, g_vol - 0.20f);
      ESP_LOGI(TAG, "Volume -> %.0f%%", g_vol * 100.0f);
      if (g_on_vol_set) g_on_vol_set(g_vol);
      show_vol_toast();
    }, LV_EVENT_CLICKED, nullptr);

    lv_obj_t *vu_btn = mk_btn(main_page, 1096, by, 50, bh, "V+", f_tiny);
    lv_obj_add_event_cb(vu_btn, [](lv_event_t *) {
      g_vol = fminf(1.00f, g_vol + 0.20f);
      ESP_LOGI(TAG, "Volume -> %.0f%%", g_vol * 100.0f);
      if (g_on_vol_set) g_on_vol_set(g_vol);
      show_vol_toast();
    }, LV_EVENT_CLICKED, nullptr);

    g_spot_btn = mk_btn(main_page, 1152, by, 110, bh, "SPOT ON", f_tiny, &g_spot_btn_l);
  } else {
    g_atc_btn = mk_btn(main_page, 724, by, 142, bh, "LIVE ATC", f_tiny, &g_atc_btn_l);
    lv_obj_t *ch_btn = mk_btn(main_page, 872, by, 142, bh, cur_feed().label.c_str(), f_tiny, &g_ch_btn_l);
    lv_obj_set_style_border_color(ch_btn, lv_color_hex(0xB07818), 0);
    lv_obj_set_style_text_color(g_ch_btn_l, lv_color_hex(0xFFD24A), 0);
    lv_obj_add_event_cb(ch_btn, [](lv_event_t *) {
      g_vol_toast_until_ms = 0;
      g_atc_idx = (g_atc_idx + 1) % (int) g_feeds.size();
      sync_atc_ui();
      if (g_atc_playing) start_current_feed(true);
    }, LV_EVENT_CLICKED, nullptr);

    lv_obj_t *vd_btn = mk_btn(main_page, 1020, by, 56, bh, "V-", f_tiny);
    lv_obj_add_event_cb(vd_btn, [](lv_event_t *) {
      g_vol = fmaxf(0.20f, g_vol - 0.20f);
      ESP_LOGI(TAG, "Volume -> %.0f%%", g_vol * 100.0f);
      if (g_on_vol_set) g_on_vol_set(g_vol);
      show_vol_toast();
    }, LV_EVENT_CLICKED, nullptr);

    lv_obj_t *vu_btn = mk_btn(main_page, 1082, by, 56, bh, "V+", f_tiny);
    lv_obj_add_event_cb(vu_btn, [](lv_event_t *) {
      g_vol = fminf(1.00f, g_vol + 0.20f);
      ESP_LOGI(TAG, "Volume -> %.0f%%", g_vol * 100.0f);
      if (g_on_vol_set) g_on_vol_set(g_vol);
      show_vol_toast();
    }, LV_EVENT_CLICKED, nullptr);

    g_spot_btn = mk_btn(main_page, 1144, by, 118, bh, "SPOT ON", f_tiny, &g_spot_btn_l);
  }

  lv_obj_add_event_cb(g_atc_btn, [](lv_event_t *) {
    g_atc_playing = !g_atc_playing;
    sync_atc_ui();
    if (g_atc_playing) {
      start_current_feed(true);
    } else {
      if (g_on_atc_stop) g_on_atc_stop();
    }
  }, LV_EVENT_CLICKED, nullptr);

  lv_obj_add_event_cb(g_spot_btn, [](lv_event_t *) {
    g_spotter_on = !g_spotter_on;
    sync_spot_ui();
  }, LV_EVENT_CLICKED, nullptr);

  // 2. On-Screen Radar Zoom Pill (bottom-left of 684x684 radar canvas: x=28, y=648)
  lv_obj_t *zout = mk_btn(main_page, 28, 648, 48, 44, "-", f_small);
  lv_obj_set_style_bg_opa(zout, LV_OPA_80, 0);
  lv_obj_set_ext_click_area(zout, 8);
  lv_obj_add_event_cb(zout, [](lv_event_t *) { zoom_step(+1); }, LV_EVENT_CLICKED, nullptr);

  lv_obj_t *zbox = lv_obj_create(main_page);
  lv_obj_set_pos(zbox, 80, 648);
  lv_obj_set_size(zbox, 78, 44);
  lv_obj_clear_flag(zbox, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_radius(zbox, 6, 0);
  lv_obj_set_style_bg_color(zbox, lv_color_hex(0x040C08), 0);
  lv_obj_set_style_bg_opa(zbox, LV_OPA_80, 0);
  lv_obj_set_style_border_width(zbox, 1, 0);
  lv_obj_set_style_border_color(zbox, lv_color_hex(0x1E5A38), 0);
  lv_obj_set_style_pad_all(zbox, 0, 0);
  g_zoom_lbl = lv_label_create(zbox);
  lv_obj_set_style_text_font(g_zoom_lbl, f_tiny, 0);
  lv_obj_set_style_text_color(g_zoom_lbl, lv_color_hex(0x9AE6B4), 0);
  lv_label_set_text(g_zoom_lbl, "40mi");
  lv_obj_center(g_zoom_lbl);

  lv_obj_t *zin = mk_btn(main_page, 162, 648, 48, 44, "+", f_small);
  lv_obj_set_style_bg_opa(zin, LV_OPA_80, 0);
  lv_obj_set_ext_click_area(zin, 8);
  lv_obj_add_event_cb(zin, [](lv_event_t *) { zoom_step(-1); }, LV_EVENT_CLICKED, nullptr);

  // 3. Battery % Badge next to top-right Wi-Fi icon (x=1094, y=22, w=122)
  g_batt_lbl = lv_label_create(main_page);
  lv_obj_set_pos(g_batt_lbl, 1094, 22);
  lv_obj_set_width(g_batt_lbl, 122);
  lv_obj_set_style_text_align(g_batt_lbl, LV_TEXT_ALIGN_RIGHT, 0);
  lv_obj_set_style_text_font(g_batt_lbl, f_tiny, 0);
  lv_obj_set_style_text_color(g_batt_lbl, lv_color_hex(0x00E66E), 0);
  lv_label_set_text(g_batt_lbl, "");

  // 4. Overhead / Heavy-Jet Spotter Banner (top of radar canvas, hidden until triggered)
  g_spot_banner = lv_obj_create(main_page);
  lv_obj_set_pos(g_spot_banner, 30, 26);
  lv_obj_set_size(g_spot_banner, 660, 44);
  lv_obj_clear_flag(g_spot_banner, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(g_spot_banner, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_radius(g_spot_banner, 8, 0);
  lv_obj_set_style_bg_color(g_spot_banner, lv_color_hex(0x181404), 0);
  lv_obj_set_style_bg_opa(g_spot_banner, LV_OPA_90, 0);
  lv_obj_set_style_border_width(g_spot_banner, 2, 0);
  lv_obj_set_style_border_color(g_spot_banner, lv_color_hex(0xFFD24A), 0);
  lv_obj_set_style_pad_all(g_spot_banner, 0, 0);
  g_spot_banner_l = lv_label_create(g_spot_banner);
  lv_obj_set_style_text_font(g_spot_banner_l, f_mono, 0);
  lv_obj_set_style_text_color(g_spot_banner_l, lv_color_hex(0xFFD24A), 0);
  lv_label_set_text(g_spot_banner_l, "");
  lv_obj_center(g_spot_banner_l);
  lv_obj_add_flag(g_spot_banner, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_event_cb(g_spot_banner, [](lv_event_t *) {
    lv_obj_add_flag(g_spot_banner, LV_OBJ_FLAG_HIDDEN);
    if (g_spot_ac_idx >= 0 && g_on_select_ac) g_on_select_ac(g_spot_ac_idx);
  }, LV_EVENT_CLICKED, nullptr);

  // 5. Companion API UI overlays (created only when companion_api_url is configured)
  if (tab5_comp::enabled()) {
    // 5a. Operator / Reg / Model / Special tag line (y=570, right below sel_l4 y=536..564)
    g_meta_lbl = lv_label_create(main_page);
    lv_obj_set_pos(g_meta_lbl, 728, 570);
    lv_obj_set_width(g_meta_lbl, 530);
    lv_label_set_long_mode(g_meta_lbl, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_set_style_text_font(g_meta_lbl, f_tiny, 0);
    lv_obj_set_style_text_color(g_meta_lbl, lv_color_hex(0x9AE6B4), 0);
    lv_label_set_text(g_meta_lbl, "");

    // 5b. Live FAA Delay + METAR Flight-Category Status Bar (y=596, right above status_label y=626)
    g_faa_lbl = lv_label_create(main_page);
    lv_obj_set_pos(g_faa_lbl, 728, 596);
    lv_obj_set_width(g_faa_lbl, 530);
    lv_label_set_long_mode(g_faa_lbl, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_set_style_text_font(g_faa_lbl, f_tiny, 0);
    lv_obj_set_style_text_color(g_faa_lbl, lv_color_hex(0x00E66E), 0);
    lv_label_set_text(g_faa_lbl, "");

    // 5c. Target Aircraft Photo PiP Card (bottom-right of radar, clear of zoom pill & FL legend)
    g_photo_card = lv_obj_create(main_page);
    lv_obj_set_pos(g_photo_card, 400, 550);
    lv_obj_set_size(g_photo_card, 248, 152);
    lv_obj_clear_flag(g_photo_card, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(g_photo_card, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(g_photo_card, 6, 0);
    lv_obj_set_style_bg_color(g_photo_card, lv_color_hex(0x040C08), 0);
    lv_obj_set_style_bg_opa(g_photo_card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(g_photo_card, 2, 0);
    lv_obj_set_style_border_color(g_photo_card, lv_color_hex(0x00A050), 0);
    lv_obj_set_style_pad_all(g_photo_card, 0, 0);

    g_photo_img = lv_image_create(g_photo_card);
    lv_obj_set_pos(g_photo_img, 2, 2);
    lv_obj_set_size(g_photo_img, 240, 120);

    g_photo_credit_l = lv_label_create(g_photo_card);
    lv_obj_set_pos(g_photo_credit_l, 4, 124);
    lv_obj_set_width(g_photo_credit_l, 212);
    lv_label_set_long_mode(g_photo_credit_l, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_font(g_photo_credit_l, f_tiny, 0);
    lv_obj_set_style_text_color(g_photo_credit_l, lv_color_hex(0x6E8273), 0);
    lv_label_set_text(g_photo_credit_l, "airport-data.com");

    g_photo_close_l = lv_label_create(g_photo_card);
    lv_obj_set_pos(g_photo_close_l, 222, 124);
    lv_obj_set_width(g_photo_close_l, 20);
    lv_obj_set_style_text_align(g_photo_close_l, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_style_text_font(g_photo_close_l, f_tiny, 0);
    lv_obj_set_style_text_color(g_photo_close_l, lv_color_hex(0x9AE6B4), 0);
    lv_label_set_text(g_photo_close_l, "x");

    lv_obj_add_flag(g_photo_card, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(g_photo_card, [](lv_event_t *) {
      g_photo_dismissed = true;
      lv_obj_add_flag(g_photo_card, LV_OBJ_FLAG_HIDDEN);
    }, LV_EVENT_CLICKED, nullptr);
  }

  sync_atc_ui();
  sync_spot_ui();
  if (g_get_range_km) sync_zoom_label(g_get_range_km(), g_get_imperial ? g_get_imperial() : true);
}

// Keep our overlay controls above aircraft markers (called every 1s)
inline void keep_foreground() {
  if (!g_built) return;
  if (g_vol_toast_until_ms != 0 && millis() > g_vol_toast_until_ms) {
    g_vol_toast_until_ms = 0;
    if (g_ch_btn_l) lv_label_set_text(g_ch_btn_l, cur_feed().label.c_str());
  }
  if (g_spot_banner && !lv_obj_has_flag(g_spot_banner, LV_OBJ_FLAG_HIDDEN)) {
    if (millis() > g_spot_hide_ms) {
      lv_obj_add_flag(g_spot_banner, LV_OBJ_FLAG_HIDDEN);
    } else {
      lv_obj_move_foreground(g_spot_banner);
    }
  }
  if (g_photo_card && !lv_obj_has_flag(g_photo_card, LV_OBJ_FLAG_HIDDEN)) {
    lv_obj_move_foreground(g_photo_card);
  }
}

// ---- LiveATC Failover Watcher (retries backup URL, then next feed if stream drops) ----
inline void check_atc_failover(bool player_playing) {
  if (!g_atc_playing) return;
  uint32_t elapsed = millis() - g_atc_start_ms;
  if (player_playing) {
    if (elapsed > 15000UL) g_atc_fail_hops = 0;
    return;
  }
  // Give a newly started feed 5s to connect before triggering failover
  if (elapsed < 5000UL) return;

  const AtcFeed &f = cur_feed();
  if (!g_atc_tried_backup && !f.backup.empty()) {
    g_atc_tried_backup = true;
    g_atc_start_ms = millis();
    ESP_LOGW(TAG, "LiveATC %s stalled -> trying backup %s", f.label.c_str(), f.backup.c_str());
    show_ch_toast("BACKUP", 1500UL);
    if (g_on_atc_play) g_on_atc_play(f.backup.c_str());
    return;
  }
  if (g_atc_fail_hops < (int) g_feeds.size() - 1) {
    g_atc_fail_hops++;
    g_atc_idx = (g_atc_idx + 1) % (int) g_feeds.size();
    g_vol_toast_until_ms = 0;
    sync_atc_ui();
    ESP_LOGW(TAG, "LiveATC failover -> next feed %s", cur_feed().label.c_str());
    start_current_feed(false);
    return;
  }
  ESP_LOGW(TAG, "LiveATC: all %d feeds failed, stopping", (int) g_feeds.size());
  g_atc_playing = false;
  sync_atc_ui();
  if (g_on_atc_stop) g_on_atc_stop();
}

// ---- Companion API LVGL Sync (called every 1s from main loop, zero blocking) ----
inline void sync_companion(bool wifi_up, float home_lat, float home_lon,
                           const std::string &sel_cs, uint32_t sel_hex_num,
                           bool info_on, bool list_on, bool spec_on,
                           bool player_playing) {
  check_atc_failover(player_playing);
  if (!tab5_comp::enabled() || !g_built) return;

  tab5_comp::set_wifi_up(wifi_up);

  // 1. Trigger initial home Auto-Tune on Wi-Fi connect or when home coordinates move > ~1.5mi
  if (wifi_up && (!g_home_tuned || fabsf(home_lat - g_last_tune_lat) > 0.02f ||
                  fabsf(home_lon - g_last_tune_lon) > 0.02f)) {
    g_home_tuned = true;
    g_last_tune_lat = home_lat;
    g_last_tune_lon = home_lon;
    tab5_comp::request_tune(home_lat, home_lon, false);
  }

  // 2. Consume Auto-Tune results
  tab5_comp::TuneResult tr{};
  if (tab5_comp::poll_tune(g_seen_tune_seq, tr) && tr.count > 0) {
    std::vector<AtcFeed> next;
    next.reserve((size_t) tr.count);
    for (int i = 0; i < tr.count; i++) {
      next.push_back({tr.feeds[i].label, tr.feeds[i].freq, tr.feeds[i].url, tr.feeds[i].backup});
    }
    g_feeds = std::move(next);
    g_atc_idx = 0;
    g_vol_toast_until_ms = 0;
    char tb[80];
    if (tr.dist_mi >= 0.0f) {
      snprintf(tb, sizeof(tb), "ATC: %s %s (%.1fmi)", tr.airport, tr.name, tr.dist_mi);
    } else {
      snprintf(tb, sizeof(tb), "ATC: %s %s", tr.airport, tr.name);
    }
    g_tune_summary = tb;
    if (tr.auto_play) {
      g_atc_playing = true;
      sync_atc_ui();
      start_current_feed(true);
    } else {
      sync_atc_ui();
    }
    if (g_cur_sel_hex.empty() && g_meta_lbl) {
      lv_label_set_text(g_meta_lbl, g_tune_summary.c_str());
      lv_obj_set_style_text_color(g_meta_lbl, lv_color_hex(0x4DE8FF), 0);
    }
  }

  // 3. Consume FAA Status Bar results
  tab5_comp::StatusResult sr{};
  if (tab5_comp::poll_status(g_seen_status_seq, sr) && g_faa_lbl) {
    lv_label_set_text(g_faa_lbl, sr.summary);
    uint32_t col = (sr.severity >= 2) ? 0xFF4040 : (sr.severity == 1 ? 0xFFD24A : 0x00E66E);
    lv_obj_set_style_text_color(g_faa_lbl, lv_color_hex(col), 0);
  }

  // 4. Hide companion right-panel rows whenever SYS / LIST / SPEC overlays occupy that area
  bool hide_panel_rows = info_on || list_on || spec_on;
  if (g_meta_lbl) {
    if (hide_panel_rows) lv_obj_add_flag(g_meta_lbl, LV_OBJ_FLAG_HIDDEN);
    else                 lv_obj_clear_flag(g_meta_lbl, LV_OBJ_FLAG_HIDDEN);
  }
  if (g_faa_lbl) {
    if (hide_panel_rows) lv_obj_add_flag(g_faa_lbl, LV_OBJ_FLAG_HIDDEN);
    else                 lv_obj_clear_flag(g_faa_lbl, LV_OBJ_FLAG_HIDDEN);
  }

  // 5. Track selected aircraft hex changes -> request rich metadata + photo
  std::string new_hex;
  if (!sel_cs.empty() && sel_hex_num != 0) {
    char hb[8];
    snprintf(hb, sizeof(hb), "%06x", (unsigned) (sel_hex_num & 0xFFFFFFu));
    new_hex = hb;
  }
  if (new_hex != g_cur_sel_hex) {
    g_cur_sel_hex = new_hex;
    g_photo_dismissed = false;
    g_photo_ready_for_sel = false;
    if (g_photo_card) lv_obj_add_flag(g_photo_card, LV_OBJ_FLAG_HIDDEN);
    if (new_hex.empty()) {
      if (g_meta_lbl) {
        lv_label_set_text(g_meta_lbl, g_tune_summary.c_str());
        lv_obj_set_style_text_color(g_meta_lbl, lv_color_hex(0x4DE8FF), 0);
      }
    } else {
      if (g_meta_lbl) {
        lv_label_set_text(g_meta_lbl, "");
      }
      if (wifi_up) tab5_comp::request_aircraft(sel_hex_num, sel_cs);
    }
  }

  // 6. Consume Aircraft Metadata results
  tab5_comp::AircraftMeta am{};
  if (tab5_comp::poll_aircraft(g_seen_ac_seq, am) && g_meta_lbl) {
    if (!g_cur_sel_hex.empty() && g_cur_sel_hex == am.hex) {
      std::string line;
      if (am.special[0]) {
        line += "[";
        line += am.special;
        line += "] ";
      }
      if (am.op[0]) line += am.op;
      if (am.reg[0]) {
        if (!line.empty()) line += "  ";
        line += am.reg;
      }
      if (am.model[0]) {
        if (!line.empty()) line += "  ";
        line += am.model;
      }
      lv_label_set_text(g_meta_lbl, line.c_str());
      uint32_t col = 0x9AE6B4;
      if (strcmp(am.special, "MILITARY") == 0 || strcmp(am.special, "MEDEVAC") == 0 ||
          strcmp(am.special, "POLICE") == 0) {
        col = 0xFF5555;
      } else if (strcmp(am.special, "GOV") == 0 || strcmp(am.special, "HEAVY") == 0) {
        col = 0xFFD24A;
      }
      lv_obj_set_style_text_color(g_meta_lbl, lv_color_hex(col), 0);
    }
  }

  // 7. Consume decoded Hardware-JPEG Photo results
  tab5_comp::PhotoState ph{};
  if (tab5_comp::poll_photo(g_seen_photo_seq, ph) && ph.valid && tab5_comp::g_disp_rgb565) {
    if (!g_cur_sel_hex.empty() && g_cur_sel_hex == ph.hex && g_photo_img && g_photo_card) {
      g_photo_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
      g_photo_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
      g_photo_dsc.header.flags = 0;
      g_photo_dsc.header.w = ph.w;
      g_photo_dsc.header.h = ph.h;
      g_photo_dsc.header.stride = (uint16_t) (ph.w * 2);
      g_photo_dsc.header.reserved_2 = 0;
      g_photo_dsc.data_size = (uint32_t) ph.w * (uint32_t) ph.h * 2;
      g_photo_dsc.data = tab5_comp::g_disp_rgb565;

      ::lv_image_set_src(g_photo_img, (const void *) nullptr);
      ::lv_image_set_src(g_photo_img, (const void *) &g_photo_dsc);
      lv_obj_invalidate(g_photo_img);

      if (g_photo_credit_l) {
        lv_label_set_text(g_photo_credit_l, ph.credit[0] ? ph.credit : "airport-data.com");
      }
      g_photo_ready_for_sel = true;
    }
  }

  // Show/hide PiP photo card cleanly
  if (g_photo_card) {
    bool show_photo = g_photo_ready_for_sel && !g_photo_dismissed && !g_cur_sel_hex.empty();
    if (show_photo) {
      lv_obj_clear_flag(g_photo_card, LV_OBJ_FLAG_HIDDEN);
      lv_obj_move_foreground(g_photo_card);
    } else {
      lv_obj_add_flag(g_photo_card, LV_OBJ_FLAG_HIDDEN);
    }
  }
}

// ---- INA226 2S Li-ion (NP-F550) Battery % & Charging Display ----
inline void update_battery(float volts, float amps) {
  if (!g_batt_lbl || std::isnan(volts) || volts < 1.0f) return;
  // 2S Li-ion curve: 6.4V = 0%, 8.35V = 100%
  int pct = (int) lroundf((volts - 6.40f) / (8.35f - 6.40f) * 100.0f);
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;
  bool charging = !std::isnan(amps) && amps < -0.05f;
  char b[24];
  if (charging) {
    snprintf(b, sizeof(b), "CHG %d%%", pct);
  } else {
    snprintf(b, sizeof(b), "%d%% %.1fV", pct, volts);
  }
  lv_label_set_text(g_batt_lbl, b);
  uint32_t col = charging ? 0x00D8FF : (pct > 30 ? 0x00E66E : (pct > 15 ? 0xFFD24A : 0xFF4040));
  lv_obj_set_style_text_color(g_batt_lbl, lv_color_hex(col), 0);
}

// ---- Route City-Name Enhancer (non-invasive watcher on sel_route_l) ----
inline std::string g_last_route_raw;
inline void enhance_route_label(lv_obj_t *lbl, bool info_on) {
  if (!lbl || info_on) return;
  const char *txt = lv_label_get_text(lbl);
  if (!txt || !txt[0]) return;
  std::string cur(txt);
  if (cur == g_last_route_raw) return;
  std::string expanded = tab5_cities::expand_route(cur);
  g_last_route_raw = expanded;
  if (expanded != cur) {
    lv_label_set_text(lbl, expanded.c_str());
  }
}

// ---- Overhead (<4 mi) & Heavy/Rare (<12 mi) Spotter Scanner ----
inline void spotter_scan(const std::vector<std::string> &cs, const std::vector<float> &lat,
                         const std::vector<float> &lon, const std::vector<float> &alt,
                         const std::vector<std::string> &type, float home_lat, float home_lon,
                         bool imperial) {
  if (!g_built || !g_spotter_on || !g_spot_banner) return;
  const size_t n = cs.size();
  if (n == 0 || lat.size() != n || lon.size() != n || alt.size() != n) return;
  const uint32_t now = millis();
  const float coslat = cosf(home_lat * 3.14159265f / 180.0f);

  int best_i = -1;
  bool best_overhead = false;
  float best_km = 999.0f;

  for (size_t i = 0; i < n; i++) {
    if (cs[i].empty() || alt[i] < 90.0f) continue;  // ignore ground traffic (<300 ft)
    float dx = (lon[i] - home_lon) * 111.320f * coslat;
    float dy = (lat[i] - home_lat) * 110.574f;
    float d_km = sqrtf(dx * dx + dy * dy);
    const std::string t = (i < type.size()) ? type[i] : "";
    bool overhead = d_km <= 6.5f;                       // <= ~4.0 mi
    bool heavy = d_km <= 19.3f && is_heavy_or_rare(t);  // <= ~12.0 mi
    if (!overhead && !heavy) continue;
    if (recently_alerted(cs[i], now)) continue;
    if (best_i < 0 || (overhead && !best_overhead) || (overhead == best_overhead && d_km < best_km)) {
      best_i = (int) i;
      best_overhead = overhead;
      best_km = d_km;
    }
  }

  if (best_i < 0) return;
  mark_alerted(cs[best_i], now);
  g_spot_ac_idx = best_i;
  const std::string t = ((size_t) best_i < type.size() && !type[best_i].empty()) ? type[best_i] : "---";
  char msg[96];
  if (imperial) {
    snprintf(msg, sizeof(msg), "%s %.1fmi  %s  %s  %.0fft",
             best_overhead ? "OVERHEAD" : "SPOTTER",
             best_km * 0.621371f, cs[best_i].c_str(), t.c_str(), alt[best_i] * 3.28084f);
  } else {
    snprintf(msg, sizeof(msg), "%s %.1fkm  %s  %s  %.0fm",
             best_overhead ? "OVERHEAD" : "SPOTTER",
             best_km, cs[best_i].c_str(), t.c_str(), alt[best_i]);
  }
  lv_label_set_text(g_spot_banner_l, msg);
  lv_obj_set_style_border_color(g_spot_banner, lv_color_hex(best_overhead ? 0x00E66E : 0xFFD24A), 0);
  lv_obj_set_style_text_color(g_spot_banner_l, lv_color_hex(best_overhead ? 0x00FF88 : 0xFFD24A), 0);
  lv_obj_clear_flag(g_spot_banner, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_foreground(g_spot_banner);
  g_spot_hide_ms = now + 14000UL;
  ESP_LOGI(TAG, "Spotter alert: %s", msg);
  if (g_on_spot_chime) g_on_spot_chime();
}

// ---- BMI270 Auto-Rotate 180° (Landscape 90° <-> 270°) ----
inline int g_rot_hold = 0;
inline bool g_rot_want = false;

inline void autorot_tick(float ax, float ay, float az, bool cur_flip) {
  if (!g_autorot_on || std::isnan(ax) || std::isnan(ay)) return;
  if (!std::isnan(az) && fabsf(az) > 0.80f) {
    g_rot_hold = 0;
    return;
  }
  if (fabsf(ax) < 0.85f) {
    g_rot_hold = 0;
    return;
  }
  bool want_flip = (ax < -0.85f);
  if (want_flip == cur_flip) {
    g_rot_hold = 0;
    return;
  }
  if (want_flip != g_rot_want) {
    g_rot_want = want_flip;
    g_rot_hold = 1;
  } else if (++g_rot_hold >= 4) {
    g_rot_hold = 0;
    ESP_LOGI(TAG, "BMI270 auto-rotate -> flip=%d (ax=%.2f ay=%.2f az=%.2f)", want_flip ? 1 : 0, ax, ay, az);
    if (g_on_flip_set) g_on_flip_set(want_flip);
  }
}

}  // namespace tab5
