#pragma once
// M5Stack Tab5 Flight Radar enhancements:
//   1. LiveATC streaming audio controls (EWR TWR / EWR APP / EWR DEP / JFK TWR) + Volume
//   2. On-screen Zoom (- / range / +) + 2-finger pinch-to-zoom
//   3. Overhead (<4 mi) & Heavy/Rare/Military/Heli (<12 mi) Spotter Banner + Radar Chime
//   4. INA226 2S NP-F550 real battery % & charging badge next to Wi-Fi icon
//   5. BMI270 auto-rotate 180° (90° <-> 270°) with 2s hysteresis
//   6. Full city-name route expansion via airport_cities.h
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "airport_cities.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"
#include "lvgl.h"

namespace tab5 {

static const char *const TAG = "tab5";

// ---- Verified live HTTP MP3 LiveATC streams (s1-fmt2.liveatc.net) ----
struct AtcFeed {
  const char *label;
  const char *url;
};

static constexpr AtcFeed ATC_FEEDS[] = {
    {"EWR TWR",  "http://s1-fmt2.liveatc.net/kewr_twr"},
    {"EWR ATIS", "http://s1-fmt2.liveatc.net/kewr_atis"},
    {"EWR APP",  "http://s1-fmt2.liveatc.net/kewr_app_n"},
    {"EWR DEP",  "http://s1-fmt2.liveatc.net/kewr_dep"},
    {"JFK TWR",  "http://s1-fmt2.liveatc.net/kjfk_twr"},
    {"JFK GND",  "http://s1-fmt2.liveatc.net/kjfk_gnd"},
};
static constexpr int ATC_FEED_N = (int) (sizeof(ATC_FEEDS) / sizeof(ATC_FEEDS[0]));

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
inline float g_vol = 1.00f;         // User volume 0.20..1.00 (mapped to ES8388 0.82..1.00 = -17..0 dB)
inline bool g_spotter_on = true;
inline bool g_autorot_on = false;   // OFF by default so tilting Tab5 never causes unintended flips

// Callbacks wired from boards/m5stack_tab5.yaml
inline void (*g_on_atc_play)(const char *url) = nullptr;
inline void (*g_on_atc_stop)() = nullptr;
inline void (*g_on_vol_set)(float vol) = nullptr;
inline void (*g_on_range_set)(float km) = nullptr;
inline void (*g_on_spot_chime)() = nullptr;
inline void (*g_on_select_ac)(int idx) = nullptr;
inline void (*g_on_flip_set)(bool flip) = nullptr;
inline bool (*g_get_imperial)() = nullptr;
inline float (*g_get_range_km)() = nullptr;

// LVGL widgets created by build()
inline lv_obj_t *g_atc_btn = nullptr;
inline lv_obj_t *g_atc_btn_l = nullptr;
inline lv_obj_t *g_ch_btn_l = nullptr;
inline lv_obj_t *g_spot_btn = nullptr;
inline lv_obj_t *g_spot_btn_l = nullptr;
inline lv_obj_t *g_zoom_lbl = nullptr;
inline lv_obj_t *g_batt_lbl = nullptr;
inline lv_obj_t *g_spot_banner = nullptr;
inline lv_obj_t *g_spot_banner_l = nullptr;
inline uint32_t g_spot_hide_ms = 0;
inline int g_spot_ac_idx = -1;
inline uint32_t g_vol_toast_until_ms = 0;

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
inline void show_vol_toast() {
  if (!g_ch_btn_l) return;
  int pct = (int) lroundf(g_vol * 100.0f);
  if (pct < 20) pct = 20;
  if (pct > 100) pct = 100;
  char b[16];
  snprintf(b, sizeof(b), "VOL %d%%", pct);
  lv_label_set_text(g_ch_btn_l, b);
  g_vol_toast_until_ms = millis() + 1600UL;
}

inline void sync_atc_ui() {
  if (!g_atc_btn || !g_atc_btn_l || !g_ch_btn_l) return;
  if (g_vol_toast_until_ms == 0 || millis() > g_vol_toast_until_ms) {
    g_vol_toast_until_ms = 0;
    lv_label_set_text(g_ch_btn_l, ATC_FEEDS[g_atc_idx].label);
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
  // If user manually typed a value between stops, ensure we actually step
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
  ESP_LOGI(TAG, "Building Tab5 overlay widgets on main_page=%p", (void *) main_page);

  // 1. LiveATC + Volume + Spotter Control Bar (y=662..706, x=724..1262, width=538)
  const int by = 662, bh = 44;
  g_atc_btn = mk_btn(main_page, 724, by, 142, bh, "LIVE ATC", f_tiny, &g_atc_btn_l);
  lv_obj_add_event_cb(g_atc_btn, [](lv_event_t *) {
    g_atc_playing = !g_atc_playing;
    sync_atc_ui();
    if (g_atc_playing) {
      if (g_on_atc_play) g_on_atc_play(ATC_FEEDS[g_atc_idx].url);
    } else {
      if (g_on_atc_stop) g_on_atc_stop();
    }
  }, LV_EVENT_CLICKED, nullptr);

  lv_obj_t *ch_btn = mk_btn(main_page, 872, by, 142, bh, ATC_FEEDS[0].label, f_tiny, &g_ch_btn_l);
  lv_obj_set_style_border_color(ch_btn, lv_color_hex(0xB07818), 0);
  lv_obj_set_style_text_color(g_ch_btn_l, lv_color_hex(0xFFD24A), 0);
  lv_obj_add_event_cb(ch_btn, [](lv_event_t *) {
    g_vol_toast_until_ms = 0;
    g_atc_idx = (g_atc_idx + 1) % ATC_FEED_N;
    sync_atc_ui();
    if (g_atc_playing && g_on_atc_play) {
      g_on_atc_play(ATC_FEEDS[g_atc_idx].url);
    }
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

  // 3. Battery % Badge next to top-right Wi-Fi icon (x=1102, y=22, w=114)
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

  sync_atc_ui();
  sync_spot_ui();
  if (g_get_range_km) sync_zoom_label(g_get_range_km(), g_get_imperial ? g_get_imperial() : true);
}

// Keep our overlay controls above aircraft markers (called periodically)
inline void keep_foreground() {
  if (!g_built) return;
  if (g_vol_toast_until_ms != 0 && millis() > g_vol_toast_until_ms) {
    g_vol_toast_until_ms = 0;
    if (g_ch_btn_l) lv_label_set_text(g_ch_btn_l, ATC_FEEDS[g_atc_idx].label);
  }
  if (g_spot_banner && !lv_obj_has_flag(g_spot_banner, LV_OBJ_FLAG_HIDDEN)) {
    if (millis() > g_spot_hide_ms) {
      lv_obj_add_flag(g_spot_banner, LV_OBJ_FLAG_HIDDEN);
    } else {
      lv_obj_move_foreground(g_spot_banner);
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
// Gravity axis along landscape height flips sign between upright and upside-down.
// Hysteresis: requires > 0.65g on the landscape-vertical axis for 3 consecutive ticks (~3s).
inline int g_rot_hold = 0;
inline bool g_rot_want = false;

inline void autorot_tick(float ax, float ay, float az, bool cur_flip) {
  if (!g_autorot_on || std::isnan(ax) || std::isnan(ay)) return;
  // Ignore when lying flat on a table (|az| > 0.80g)
  if (!std::isnan(az) && fabsf(az) > 0.80f) {
    g_rot_hold = 0;
    return;
  }
  // Tab5 portrait sensor X axis aligns with landscape vertical (90°/270°).
  // Strict hysteresis (when explicitly enabled): >0.85g for 4 consecutive seconds.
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
