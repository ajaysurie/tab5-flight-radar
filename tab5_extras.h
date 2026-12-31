#pragma once
// M5Stack Tab5 Flight Radar enhancements:
//   1. Tower radio with a channel list and backup streams (tab5_radio.h)
//   2. On-screen Zoom (- / range / +) + 2-finger pinch-to-zoom
//   3. Alerts for planes close by, big ones, helicopters and military, with a chime
//   4. INA226 2S NP-F550 real battery % & charging badge next to Wi-Fi icon
//   5. BMI270 auto-rotate 180° (90° <-> 270°, off by default)
//   6. A plain-words card for the picked or nearest plane, with its photo (tab5_card.h)
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "airport_cities.h"
#include "charger.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"
#include "lvgl.h"
#include "tab5_card.h"
#include "tab5_companion.h"
#include "tab5_radio.h"
#include "tab5_ui.h"

namespace tab5 {

static const char *const TAG = "tab5";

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

static inline bool is_military_type(const std::string &t) {
  for (const char *m : {"C17", "C5M", "C130", "C30J", "KC10", "KC46", "K35R", "E3TF", "P8", "V22", "B1", "B2", "B52", "F16", "F18", "F18S", "F22", "F35", "A10", "T38"})
    if (t == m) return true;
  return false;
}

static inline bool is_helicopter(const std::string &t) {
  const AcSpec *spec = ac_spec_find(t.c_str());
  return spec && strcmp(spec->cls, "Helicopter") == 0;
}

// ---- Runtime state ----
inline bool g_built = false;
inline bool g_alerts_on = true;
inline bool g_autorot_on = false;   // OFF by default so tilting Tab5 never causes unintended flips

// Callbacks wired from boards/m5stack_tab5.yaml
inline void (*g_on_range_set)(float km) = nullptr;
inline void (*g_on_spot_chime)() = nullptr;
inline void (*g_on_flip_set)(bool flip) = nullptr;
inline bool (*g_get_imperial)() = nullptr;
inline float (*g_get_range_km)() = nullptr;

// LVGL widgets created by build()
inline lv_obj_t *g_alerts_btn = nullptr;
inline lv_obj_t *g_alerts_l = nullptr;
inline lv_obj_t *g_zoom_lbl = nullptr;
inline lv_obj_t *g_batt_lbl = nullptr;
inline lv_obj_t *g_spot_banner = nullptr;
inline lv_obj_t *g_spot_banner_l = nullptr;
inline uint32_t g_spot_hide_ms = 0;
inline std::string g_spot_cs;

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

inline void sync_zoom_label(float km, bool imperial) {
  if (!g_zoom_lbl) return;
  char b[16];
  if (imperial) {
    snprintf(b, sizeof(b), "%.0f mi", km * 0.621371f);
  } else {
    snprintf(b, sizeof(b), "%.0f km", km);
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

inline void build(lv_obj_t *page, const Fonts &fonts, lv_obj_t *status_label) {
  if (g_built || !page) return;
  g_built = true;
  g_page = page;
  g_fonts = fonts;
  ESP_LOGI(TAG, "Building Tab5 widgets (companion=%d)", tab5_comp::enabled() ? 1 : 0);

  build_card(page, status_label);
  build_radio(page);
  g_alerts_btn = mk_btn(page, 1158, 662, 104, 44, "ALERTS", fonts.small, &g_alerts_l);
  light(g_alerts_btn, g_alerts_l, g_alerts_on, 0x00C060);
  lv_obj_add_event_cb(g_alerts_btn, [](lv_event_t *) {
    g_alerts_on = !g_alerts_on;
    light(g_alerts_btn, g_alerts_l, g_alerts_on, 0x00C060);
    if (g_on_radio_saved) g_on_radio_saved();
  }, LV_EVENT_CLICKED, nullptr);

  // Zoom, bottom left of the 684x684 radar.
  lv_obj_t *zout = mk_btn(page, 28, 648, 48, 44, "-", fonts.mid);
  lv_obj_set_style_bg_opa(zout, LV_OPA_80, 0);
  lv_obj_set_ext_click_area(zout, 8);
  lv_obj_add_event_cb(zout, [](lv_event_t *) { zoom_step(+1); }, LV_EVENT_CLICKED, nullptr);
  lv_obj_t *zbox = mk_box(page, 80, 648, 78, 44);
  lv_obj_set_style_radius(zbox, 6, 0);
  lv_obj_set_style_bg_opa(zbox, LV_OPA_80, 0);
  lv_obj_set_style_border_width(zbox, 1, 0);
  lv_obj_set_style_border_color(zbox, lv_color_hex(0x1E5A38), 0);
  g_zoom_lbl = mk_label(zbox, 0, 0, 0, fonts.small, SOFT);
  lv_obj_center(g_zoom_lbl);
  lv_obj_t *zin = mk_btn(page, 162, 648, 48, 44, "+", fonts.mid);
  lv_obj_set_style_bg_opa(zin, LV_OPA_80, 0);
  lv_obj_set_ext_click_area(zin, 8);
  lv_obj_add_event_cb(zin, [](lv_event_t *) { zoom_step(-1); }, LV_EVENT_CLICKED, nullptr);

  g_batt_lbl = mk_label(page, 1066, 22, 150, fonts.small, GREEN);
  lv_obj_set_style_text_align(g_batt_lbl, LV_TEXT_ALIGN_RIGHT, 0);

  // Alert banner across the top of the radar, hidden until something is worth a look.
  g_spot_banner = mk_box(page, 30, 24, 660, 50);
  lv_obj_add_flag(g_spot_banner, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_radius(g_spot_banner, 8, 0);
  lv_obj_set_style_bg_color(g_spot_banner, lv_color_hex(0x181404), 0);
  lv_obj_set_style_bg_opa(g_spot_banner, LV_OPA_90, 0);
  lv_obj_set_style_border_width(g_spot_banner, 2, 0);
  lv_obj_set_style_border_color(g_spot_banner, lv_color_hex(AMBER), 0);
  g_spot_banner_l = mk_label(g_spot_banner, 0, 0, 640, fonts.mid, AMBER);
  lv_obj_set_style_text_align(g_spot_banner_l, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_center(g_spot_banner_l);
  lv_obj_add_flag(g_spot_banner, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_event_cb(g_spot_banner, [](lv_event_t *) {
    lv_obj_add_flag(g_spot_banner, LV_OBJ_FLAG_HIDDEN);
    if (g_on_pick) g_on_pick(g_spot_cs);
  }, LV_EVENT_CLICKED, nullptr);

  if (g_get_range_km) sync_zoom_label(g_get_range_km(), g_get_imperial ? g_get_imperial() : true);
}

// Keep the banner above aircraft markers (called every 1s)
inline void keep_foreground() {
  if (!g_spot_banner || lv_obj_has_flag(g_spot_banner, LV_OBJ_FLAG_HIDDEN)) return;
  if ((int32_t) (millis() - g_spot_hide_ms) > 0) lv_obj_add_flag(g_spot_banner, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_move_foreground(g_spot_banner);
}

// Once a second: the card, the radio list and the stream.
inline void tick(const Sky &sky) {
  if (!g_built) return;
  tab5_comp::set_wifi_up(sky.online);
  g_plane_picked = !sky.picked.empty();
  watch_stream(sky.streaming);

  // Channels near home, again if home moves more than about 1.5 miles.
  static float tuned_lat = NAN, tuned_lon = NAN;
  if (sky.online && !(fabsf(sky.home_lat - tuned_lat) <= 0.02f && fabsf(sky.home_lon - tuned_lon) <= 0.02f)) {
    tuned_lat = sky.home_lat;
    tuned_lon = sky.home_lon;
    tab5_comp::request_tune(tuned_lat, tuned_lon, false);
  }
  static tab5_comp::TuneResult tune;
  if (tab5_comp::poll_tune(tune)) merge_feeds(tune);
  update_card(sky);
}

// ---- INA226 2S Li-ion (NP-F550) Battery % & Charging Display ----
inline void update_battery(float volts, float amps) {
  if (!g_batt_lbl || std::isnan(volts) || volts < 1.0f) return;
  const int pct = charger::percent(volts, amps);
  const bool charging = !std::isnan(amps) && amps < -0.05f;
  set_text(g_batt_lbl, (charging ? "Charging " : "") + std::to_string(pct) + "%");
  set_color(g_batt_lbl, charging ? 0x00D8FF : pct > 30 ? GREEN : pct > 15 ? AMBER : RED);
}

// ---- Route City-Name Enhancer (non-invasive watcher on sel_route_l) ----
inline std::string g_last_route_raw;
inline void enhance_route_label(lv_obj_t *lbl, bool info_on) {
  if (!lbl || info_on) return;
  if (g_shown_picked && g_trip.answered && g_trip.callsign == g_shown_cs && !g_trip.trip.from.empty())
    return set_text(lbl, g_trip.trip.from + " to " + g_trip.trip.to);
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

// ---- Alerts: anything within 4 miles, and big, military or rotor aircraft within 12 ----
inline void alert_scan(const Sky &sky) {
  if (!g_built || !g_alerts_on) return;
  const uint32_t now = millis();
  int best = -1;
  bool best_close = false;
  float best_km = 1e9f;
  for (int i = 0; i < sky.size(); i++) {
    if (sky.cs[i].empty() || sky.alt[i] < AIRBORNE_M) continue;
    const float km = sky.km(i);
    const bool close = km <= 6.5f;
    if (!close && !(km <= 19.3f && is_heavy_or_rare(sky.type[i]))) continue;
    if (recently_alerted(sky.cs[i], now)) continue;
    if (best < 0 || (close && !best_close) || (close == best_close && km < best_km)) {
      best = i;
      best_close = close;
      best_km = km;
    }
  }
  if (best < 0) return;
  mark_alerted(sky.cs[best], now);
  g_spot_cs = sky.cs[best];
  const std::string &type = sky.type[best];
  const std::string model = plain::model_of(type, sky.desc[best]);
  const char *why = is_military_type(type) ? "Military: " : is_helicopter(type) ? "Helicopter: " : best_close ? "Close by: " : "Big one: ";
  const std::string msg = why + plain::name_of("", g_spot_cs, operator_of(g_spot_cs), sky.reg[best]) + ", " + plain::distance(best_km, sky.imperial) + (model.empty() ? "" : ", " + model);
  set_text(g_spot_banner_l, msg);
  lv_obj_set_style_border_color(g_spot_banner, lv_color_hex(best_close ? GREEN : AMBER), 0);
  set_color(g_spot_banner_l, best_close ? 0x00FF88 : AMBER);
  lv_obj_clear_flag(g_spot_banner, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_foreground(g_spot_banner);
  g_spot_hide_ms = now + 14000UL;
  ESP_LOGI(TAG, "Alert: %s", msg.c_str());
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
