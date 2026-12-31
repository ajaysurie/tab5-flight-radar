#pragma once
// The plane card on the right: the plane you picked, or the closest one when you haven't picked any.
// The full numbers and the weather are the original panels underneath, one tap away.
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>
#include "aircraft_db.h"
#include "esphome/core/hal.h"
#include "plain_words.h"
#include "tab5_companion.h"
#include "tab5_ui.h"

namespace tab5 {

// What the radar knows this second. Points at the ESPHome globals, owns nothing.
struct Sky {
  const std::vector<std::string> &cs, &type, &reg, &desc;
  const std::vector<float> &lat, &lon, &alt, &vel, &trk, &vr;
  const std::vector<uint32_t> &hex;
  const std::string &picked;
  float home_lat, home_lon, range_km;
  float age_s;  // Since the positions arrived.
  bool imperial, online, streaming;

  int size() const {
    return (int) std::min({cs.size(), type.size(), reg.size(), desc.size(), lat.size(), lon.size(), alt.size(), vel.size(), trk.size(), vr.size(), hex.size()});
  }
  int find(const std::string &callsign) const {
    for (int i = 0; i < size(); i++)
      if (cs[i] == callsign) return i;
    return -1;
  }
  // Kilometers east and north of home, moved along since the last report.
  void offset(int i, float &east, float &north) const {
    const float rad = trk[i] * (float) M_PI / 180.0f, moved = vel[i] * std::min(age_s, 180.0f) / 1000.0f;
    east = (lon[i] - home_lon) * 111.320f * cosf(home_lat * (float) M_PI / 180.0f) + moved * sinf(rad);
    north = (lat[i] - home_lat) * 110.574f + moved * cosf(rad);
  }
  float km(int i) const {
    float e, n;
    offset(i, e, n);
    return sqrtf(e * e + n * n);
  }
};

static constexpr float AIRBORNE_M = 90.0f;
static constexpr uint32_t GONE_MS = 60000;

inline void (*g_on_pick)(const std::string &callsign) = nullptr;
inline void (*g_on_unpick)() = nullptr;
inline std::string (*g_route_codes)(const std::string &callsign) = nullptr;

struct CardUi {
  lv_obj_t *box, *eyebrow, *title, *line, *note, *fact[3];
  lv_obj_t *photo, *image, *shape, *credit;
  lv_obj_t *left, *left_l, *right, *right_l;
};
inline CardUi g_card{};
inline lv_obj_t *g_back = nullptr;    // Leaves the numbers or the weather.
inline lv_obj_t *g_news_l = nullptr;  // Airport delays, in words.
inline lv_obj_t *g_status_l = nullptr;
inline lv_obj_t *g_meta_l = nullptr, *g_faa_l = nullptr;  // The same news in pilot shorthand, beside the numbers.

inline bool g_details = false;
inline std::string g_shown_cs;  // The plane on the card.
inline std::string g_shown_hex;
inline bool g_shown_picked = false;
inline tab5_comp::TripResult g_trip;
inline tab5_comp::AircraftMeta g_meta{};
inline uint32_t g_seen_trip = 0, g_seen_meta = 0, g_seen_photo = 0, g_seen_status = 0;
inline bool g_has_photo = false;
inline lv_image_dsc_t g_photo_dsc{}, g_shape_dsc{};
inline plain::News g_news;

inline void build_card(lv_obj_t *page, lv_obj_t *status_label) {
  g_status_l = status_label;
  static constexpr int W = 538;
  lv_obj_t *box = mk_box(page, 724, 270, W, 352);
  lv_obj_add_flag(box, LV_OBJ_FLAG_CLICKABLE);
  g_card.box = box;
  g_card.eyebrow = mk_label(box, 4, 16, 210, g_fonts.small, DIM);
  g_card.title = mk_label(box, 4, 40, W - 4, g_fonts.big, GREEN);
  g_card.line = mk_label(box, 4, 92, W - 4, g_fonts.mid, AMBER);
  g_card.note = mk_label(box, 4, 133, W - 4, g_fonts.small, SOFT);
  for (int i = 0; i < 3; i++) g_card.fact[i] = mk_label(box, 4, 168 + i * 42, 286, g_fonts.mid, TEXT);

  g_card.photo = mk_box(box, 296, 168, 240, 120);
  lv_obj_set_style_radius(g_card.photo, 6, 0);
  lv_obj_set_style_clip_corner(g_card.photo, true, 0);
  g_card.shape = lv_image_create(g_card.photo);
  lv_obj_set_style_image_recolor(g_card.shape, lv_color_hex(0x2F8F5B), 0);
  lv_obj_set_style_image_recolor_opa(g_card.shape, LV_OPA_COVER, 0);
  lv_obj_center(g_card.shape);
  g_card.image = lv_image_create(g_card.photo);
  g_card.credit = mk_label(box, 316, 290, 220, g_fonts.small, DIM);
  lv_obj_set_style_text_align(g_card.credit, LV_TEXT_ALIGN_RIGHT, 0);

  g_card.left = mk_btn(box, 0, 304, 148, 46, "", g_fonts.small, &g_card.left_l);
  lv_obj_add_event_cb(g_card.left, [](lv_event_t *) {
    if (g_shown_picked) g_details = true;
    else if (g_on_pick) g_on_pick(g_shown_cs);
  }, LV_EVENT_CLICKED, nullptr);
  g_card.right = mk_btn(box, 156, 304, 148, 46, "", g_fonts.small, &g_card.right_l);
  lv_obj_add_event_cb(g_card.right, [](lv_event_t *) {
    if (!g_shown_picked) g_details = true;
    else if (g_on_unpick) g_on_unpick();
  }, LV_EVENT_CLICKED, nullptr);

  g_meta_l = mk_label(page, 728, 570, 410, g_fonts.small, SOFT);
  g_faa_l = mk_label(page, 728, 596, 410, g_fonts.small, GREEN);
  g_back = mk_btn(page, 1152, 572, 110, 46, "BACK", g_fonts.small);
  lv_obj_add_event_cb(g_back, [](lv_event_t *) { g_details = false; }, LV_EVENT_CLICKED, nullptr);
  g_news_l = mk_label(page, 728, 628, 532, g_fonts.small, SOFT);
  for (lv_obj_t *o : {box, g_meta_l, g_faa_l, g_back, g_news_l}) set_shown(o, false);
}

// Cheap enough to run many times a second, so other pages never wait behind the card.
inline void sync_panels(bool info, bool list, bool spec) {
  if (!g_card.box) return;
  const bool ours = !info && !list && !spec;
  const bool card = ours && !g_details && !g_shown_cs.empty();
  set_shown(g_card.box, card);
  set_shown(g_back, ours && g_details);
  set_shown(g_meta_l, ours && !card);
  set_shown(g_faa_l, ours && !card);
  // The status line only matters here when it has something to say.
  const char *status = lv_label_get_text(g_status_l);
  const bool routine = strncmp(status, "AC:", 3) == 0 || strncmp(status, "SCREENSHOT ->", 13) == 0;
  const bool news = card && routine;
  set_shown(g_news_l, news);
  set_shown(g_status_l, !news);
}

// The built-in list of operators, for airlines too small for plain_names.h: "FRENCH BEE, INC." is "French Bee".
inline std::string operator_of(const std::string &callsign) {
  const AcOperator *found = ac_operator_find(callsign.c_str());
  if (!found) return "";
  const std::string name = found->name;
  return plain::title_case(name.substr(0, name.find(',')));
}

inline plain::Trip trip_for(const std::string &callsign) {
  if (g_trip.callsign == callsign && g_trip.answered) return g_trip.trip;
  if (tab5_comp::enabled() && g_trip.callsign != callsign) return {};  // Still asking.
  // Without an answer, use the schedule's list of stops. It can't say which leg this is, so name them all.
  plain::Trip t;
  const std::string codes = g_route_codes ? g_route_codes(callsign) : "";
  for (size_t at = 0; codes.size() >= 7 && at < codes.size();) {
    const size_t end = std::min(codes.find('-', at), codes.size());
    const char *city = tab5_cities::lookup(codes.substr(at, end - at));
    const std::string name = city ? city : codes.substr(at, end - at);
    if (t.from.empty()) t.from = name;
    else t.to += (t.to.empty() ? "" : ", ") + name;
    at = end + 1;
  }
  return t;
}

inline void show_shape(const std::string &type) {
  const AcSpec *spec = ac_spec_find(type.c_str());
  const bool any = spec && spec->sil >= 0 && spec->sil < AC_SIL_N;
  set_shown(g_card.shape, any && !g_has_photo);
  set_shown(g_card.image, g_has_photo);
  set_shown(g_card.photo, any || g_has_photo);
  if (!any) return;
  const uint8_t *data = AC_SIL_A8 + (size_t) spec->sil * AC_SIL_W * AC_SIL_H;
  if (g_shape_dsc.data == data) return;
  g_shape_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
  g_shape_dsc.header.cf = LV_COLOR_FORMAT_A8;
  g_shape_dsc.header.w = AC_SIL_W;
  g_shape_dsc.header.h = AC_SIL_H;
  g_shape_dsc.header.stride = AC_SIL_W;
  g_shape_dsc.data_size = (uint32_t) AC_SIL_W * AC_SIL_H;
  g_shape_dsc.data = data;
  ::lv_image_set_src(g_card.shape, (const void *) nullptr);
  ::lv_image_set_src(g_card.shape, (const void *) &g_shape_dsc);
}

inline void take_answers() {
  tab5_comp::TripResult trip;
  if (tab5_comp::poll_trip(g_seen_trip, trip)) g_trip = trip;
  tab5_comp::AircraftMeta meta{};
  if (tab5_comp::poll_aircraft(g_seen_meta, meta)) g_meta = meta;
  tab5_comp::StatusResult status{};
  if (tab5_comp::poll_status(g_seen_status, status)) {
    g_news = status.news;
    set_text(g_news_l, g_news.text);
    set_color(g_news_l, g_news.level == 2 ? RED : g_news.level == 1 ? AMBER : SOFT);
    set_text(g_faa_l, status.summary);
    set_color(g_faa_l, status.severity >= 2 ? RED : status.severity == 1 ? AMBER : GREEN);
  }
  tab5_comp::PhotoState photo{};
  if (tab5_comp::poll_photo(g_seen_photo, photo) && photo.valid && g_shown_hex == photo.hex && tab5_comp::g_disp_rgb565) {
    g_photo_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    g_photo_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
    g_photo_dsc.header.w = photo.w;
    g_photo_dsc.header.h = photo.h;
    g_photo_dsc.header.stride = (uint16_t) (photo.w * 2);
    g_photo_dsc.data_size = (uint32_t) photo.w * photo.h * 2;
    g_photo_dsc.data = tab5_comp::g_disp_rgb565;
    ::lv_image_set_src(g_card.image, (const void *) nullptr);
    ::lv_image_set_src(g_card.image, (const void *) &g_photo_dsc);
    lv_obj_invalidate(g_card.image);
    set_text(g_card.credit, photo.credit);
    g_has_photo = true;
  }
}

inline void update_card(const Sky &sky) {
  if (!g_card.box) return;
  const bool picked = !sky.picked.empty();
  if (picked != g_shown_picked || (picked && sky.picked != g_shown_cs)) {
    if (!picked) g_details = false;
    g_shown_picked = picked;
  }
  int i = -1;
  if (picked) {
    i = sky.find(sky.picked);
  } else {
    static float km[64];
    static bool flying[64];
    const int n = std::min(sky.size(), 64);
    for (int k = 0; k < n; k++) {
      km[k] = sky.km(k);
      flying[k] = sky.alt[k] > AIRBORNE_M && km[k] <= sky.range_km && !sky.cs[k].empty();
    }
    i = plain::closest(km, flying, n, sky.find(g_shown_cs));
  }

  const std::string cs = picked ? sky.picked : i >= 0 ? sky.cs[i] : "";
  if (cs != g_shown_cs) {
    g_shown_cs = cs;
    g_shown_hex.clear();
    g_has_photo = false;
    set_text(g_card.credit, "");
  }
  // The address can arrive after the callsign, and lookups wait for Wi-Fi.
  if (i >= 0 && g_shown_hex.empty() && sky.hex[i] && sky.online) {
    char hex[8];
    snprintf(hex, sizeof(hex), "%06x", (unsigned) (sky.hex[i] & 0xFFFFFF));
    g_shown_hex = hex;
    std::string prefix, digits;
    if (plain::airline_flight(cs, prefix, digits)) tab5_comp::request_trip(cs);
    tab5_comp::request_aircraft(sky.hex[i], cs);
  }
  take_answers();
  if (cs.empty()) return;

  set_text(g_card.left_l, picked ? "DETAILS" : "FOLLOW");
  set_text(g_card.right_l, picked ? "CLOSE" : "WEATHER");
  static uint32_t seen_ms = 0;
  if (i < 0) {
    set_text(g_card.eyebrow, "OUT OF RANGE");
    for (lv_obj_t *f : g_card.fact) set_text(f, "");
    // It has landed or left. Go back to the nearest plane.
    if (millis() - seen_ms > GONE_MS && g_on_unpick) g_on_unpick();
    return;
  }
  seen_ms = millis();

  const bool known = g_meta.hex[0] && g_shown_hex == g_meta.hex;
  const std::string model = known && g_meta.model[0] ? plain::ascii(g_meta.model) : plain::model_of(sky.type[i], sky.desc[i]);
  const std::string owner = known ? plain::ascii(g_meta.op) : "";
  plain::Trip trip = trip_for(cs);
  if (trip.airline.empty()) trip.airline = owner.empty() ? operator_of(cs) : owner;
  const plain::Card card = plain::describe(trip, cs, sky.reg[i], model, owner);

  float east, north;
  sky.offset(i, east, north);
  const float km = sqrtf(east * east + north * north);
  const bool above = km < 2.0f;
  const std::string special = known ? g_meta.special : "";
  set_text(g_card.eyebrow, special == "MILITARY" ? "MILITARY" : special == "POLICE" ? "POLICE" : special == "MEDEVAC" ? "MEDICAL FLIGHT"
                           : picked ? "FOLLOWING" : above ? "RIGHT OVERHEAD" : "NEAREST PLANE");
  set_color(g_card.eyebrow, special == "MILITARY" || special == "POLICE" || special == "MEDEVAC" ? AMBER : DIM);
  set_text(g_card.title, card.title);
  set_text(g_card.line, card.line);
  set_text(g_card.note, card.note);
  set_text(g_card.fact[0], plain::height(sky.alt[i], sky.imperial) + ", " + plain::motion(sky.vr[i]));
  set_text(g_card.fact[1], plain::speed(sky.vel[i], sky.imperial));
  set_text(g_card.fact[2], above ? "Right overhead" : plain::distance(km, sky.imperial) + " " + plain::compass(atan2f(east, north) * 180.0f / (float) M_PI));
  show_shape(sky.type[i]);

  std::string meta = owner;
  for (const std::string &part : {std::string(known ? g_meta.reg : ""), model})
    if (!part.empty()) meta += (meta.empty() ? "" : "  ") + part;
  set_text(g_meta_l, picked ? meta : "");
}

}  // namespace tab5
