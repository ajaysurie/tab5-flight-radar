#pragma once
// Tower radio: the bar along the bottom, the channel list, and what to do when a stream drops.
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>
#include "esphome/core/hal.h"
#include "esphome/core/log.h"
#include "plain_words.h"
#include "tab5_companion.h"
#include "tab5_ui.h"

namespace tab5 {

struct Feed {
  std::string airport;  // "EWR"
  std::string channel;  // "Tower"
  std::string url;
  std::string backup;
  std::string key() const { return airport + " " + channel; }
};

// What to play before the companion API has answered, or without one.
static inline std::vector<Feed> default_feeds() {
  return {
      {"EWR", "Tower", "http://s1-fmt2.liveatc.net/kewr_twr", "http://s1-fmt2.liveatc.net/kewr_twr_sf1"},
      {"EWR", "Approach", "http://s1-fmt2.liveatc.net/kewr_app_n", "http://s1-fmt2.liveatc.net/kewr_app_final"},
      {"EWR", "Departures", "http://s1-fmt2.liveatc.net/kewr_dep", ""},
      {"EWR", "Airport info", "http://s1-fmt2.liveatc.net/kewr_atis", ""},
      {"JFK", "Tower", "http://s1-fmt2.liveatc.net/kjfk_twr", ""},
      {"JFK", "Ground", "http://s1-fmt2.liveatc.net/kjfk_gnd", ""},
  };
}

static constexpr int COLUMNS = 4;

inline std::vector<Feed> g_feeds = default_feeds();
inline int g_feed = 0;
inline bool g_playing = false;
inline float g_vol = 0.80f;  // 0.20 to 1.00
inline std::string g_saved_feed;
inline int g_unsaved = 0;  // Seconds until changed settings are written to flash

// Wired up in boards/m5stack_tab5.yaml.
inline void (*g_on_play)(const char *url) = nullptr;
inline void (*g_on_stop)() = nullptr;
inline void (*g_on_volume)(float vol) = nullptr;
inline void (*g_on_radio_saved)() = nullptr;
inline void (*g_on_nearest_tower)() = nullptr;

inline uint32_t g_feed_started = 0;
inline bool g_feed_backup = false;
inline int g_feed_hops = 0;

inline lv_obj_t *g_page = nullptr;
inline Fonts g_fonts{};
inline lv_obj_t *g_radio_btn = nullptr, *g_radio_l = nullptr, *g_channel_l = nullptr;
inline lv_obj_t *g_list = nullptr;
inline bool g_plane_picked = false;
inline uint32_t g_note_until = 0;

inline Feed &feed() {
  if (g_feeds.empty()) g_feeds = default_feeds();
  if (g_feed < 0 || g_feed >= (int) g_feeds.size()) g_feed = 0;
  return g_feeds[g_feed];
}

inline int find_feed(const std::string &key) {
  for (int i = 0; i < (int) g_feeds.size(); i++)
    if (g_feeds[i].key() == key) return i;
  return -1;
}

inline void sync_radio() {
  if (!g_radio_btn) return;
  if (!g_note_until) set_text(g_channel_l, tab5_comp::airport_name(feed().airport) + " " + feed().channel);
  light(g_radio_btn, g_radio_l, g_playing, 0xE8A020);
}

// A few words in place of the channel name, for a moment.
inline void note(const std::string &text, uint32_t ms = 1600) {
  set_text(g_channel_l, text);
  g_note_until = std::max<uint32_t>(millis() + ms, 1);
}

inline void tick_note() {
  if (!g_note_until || (int32_t) (millis() - g_note_until) < 0) return;
  g_note_until = 0;
  sync_radio();
}

inline void start_feed(bool chosen) {
  g_feed_started = millis();
  g_feed_backup = false;
  if (chosen) {
    g_feed_hops = 0;
    g_saved_feed = feed().key();
  }
  if (g_on_radio_saved) g_on_radio_saved();
  if (g_on_play) g_on_play(feed().url.c_str());
}

inline void set_playing(bool on) {
  g_playing = on;
  sync_radio();
  if (on) {
    start_feed(true);
    return;
  }
  if (g_on_stop) g_on_stop();
  if (g_on_radio_saved) g_on_radio_saved();
}

inline void choose_feed(int i) {
  g_feed = i;
  g_note_until = 0;
  g_playing = true;
  sync_radio();
  start_feed(true);
}

inline void close_list() {
  if (!g_list) return;
  lv_obj_delete_async(g_list);
  g_list = nullptr;
}

inline void open_list() {
  std::vector<std::string> airports;
  for (const Feed &f : g_feeds)
    if (std::find(airports.begin(), airports.end(), f.airport) == airports.end()) airports.push_back(f.airport);
  if (airports.size() > COLUMNS) airports.resize(COLUMNS);

  static constexpr int W = 538, H = 384, GAP = 8, TOP = 58, ROW = 52;
  g_list = mk_box(g_page, 724, 272, W, H);
  lv_obj_add_flag(g_list, LV_OBJ_FLAG_CLICKABLE);
  const int w = (W - GAP * ((int) airports.size() - 1)) / (int) airports.size();
  const int body = H - TOP - (g_plane_picked ? ROW + 4 : 0);
  for (size_t c = 0; c < airports.size(); c++) {
    const int x = (int) c * (w + GAP);
    lv_label_set_text(mk_label(g_list, x, 12, w, g_fonts.mid, SOFT), tab5_comp::airport_name(airports[c]).c_str());
    lv_obj_t *col = mk_box(g_list, x, TOP, w, body);
    lv_obj_add_flag(col, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(col, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(col, LV_SCROLLBAR_MODE_OFF);
    int row = 0;
    for (int i = 0; i < (int) g_feeds.size(); i++) {
      if (g_feeds[i].airport != airports[c]) continue;
      lv_obj_t *l;
      lv_obj_t *b = mk_btn(col, 0, row++ * ROW, w, ROW - 6, g_feeds[i].channel.c_str(), g_fonts.small, &l);
      if (i == g_feed) light(b, l, true, g_playing ? 0xE8A020 : 0x00C060);
      lv_obj_add_event_cb(b, [](lv_event_t *e) {
        choose_feed((int) (intptr_t) lv_event_get_user_data(e));
        close_list();
      }, LV_EVENT_CLICKED, (void *) (intptr_t) i);
    }
  }
  if (g_plane_picked) {
    lv_obj_t *b = mk_btn(g_list, 0, H - ROW + 4, W, ROW - 6, "Tower nearest this plane", g_fonts.small);
    lv_obj_add_event_cb(b, [](lv_event_t *) {
      note("Finding it...", 6000);
      if (g_on_nearest_tower) g_on_nearest_tower();
      close_list();
    }, LV_EVENT_CLICKED, nullptr);
  }
}

inline void step_volume(int dir) {
  g_vol = std::clamp(g_vol + 0.20f * dir, 0.20f, 1.0f);
  if (g_on_volume) g_on_volume(g_vol);
  if (g_on_radio_saved) g_on_radio_saved();
  note("Volume " + std::to_string((int) lroundf(g_vol * 100)) + "%");
}

// Replaces one airport's channels, or adds the airport. What is playing or saved stays picked.
inline void merge_feeds(const tab5_comp::TuneResult &t) {
  const std::string playing = feed().key(), airport = t.airport;
  std::vector<Feed> fresh;
  for (int i = 0; i < t.count; i++) {
    std::string label = t.feeds[i].label;
    if (label.rfind(airport + " ", 0) == 0) label = label.substr(airport.size() + 1);
    fresh.push_back({airport, plain::channel(label), t.feeds[i].url, t.feeds[i].backup});
  }
  auto at = std::find_if(g_feeds.begin(), g_feeds.end(), [&](const Feed &f) { return f.airport == airport; });
  const size_t index = at - g_feeds.begin();
  g_feeds.erase(std::remove_if(g_feeds.begin(), g_feeds.end(), [&](const Feed &f) { return f.airport == airport; }), g_feeds.end());

  // The list has room for a few airports. A new one takes the place of the last one looked up.
  if (index >= g_feeds.size()) {
    std::vector<std::string> airports;
    for (const Feed &f : g_feeds)
      if (std::find(airports.begin(), airports.end(), f.airport) == airports.end()) airports.push_back(f.airport);
    if (airports.size() >= COLUMNS) {
      const std::string last = airports.back();
      g_feeds.erase(std::remove_if(g_feeds.begin(), g_feeds.end(), [&](const Feed &f) { return f.airport == last; }), g_feeds.end());
    }
  }
  g_feeds.insert(g_feeds.begin() + std::min(index, g_feeds.size()), fresh.begin(), fresh.end());

  if (t.auto_play) {
    choose_feed(find_feed(fresh.front().key()));
  } else {
    int keep = find_feed(g_playing || g_saved_feed.empty() ? playing : g_saved_feed);
    if (keep < 0) keep = find_feed(playing);
    g_feed = std::max(keep, 0);
    sync_radio();
  }
  if (g_list) {
    close_list();
    open_list();
  }
}

// Tries a dropped channel's backup, then the airport's other channels, then gives up.
inline void watch_stream(bool streaming) {
  if (!g_playing) return;
  const uint32_t elapsed = millis() - g_feed_started;
  if (streaming) {
    if (elapsed > 15000) g_feed_hops = 0;
    return;
  }
  if (elapsed < 5000) return;
  const Feed f = feed();
  if (!g_feed_backup && !f.backup.empty()) {
    g_feed_backup = true;
    g_feed_started = millis();
    ESP_LOGW("tab5", "%s dropped, trying its backup", f.key().c_str());
    if (g_on_play) g_on_play(f.backup.c_str());
    return;
  }
  std::vector<int> same;
  for (int i = 0; i < (int) g_feeds.size(); i++)
    if (g_feeds[i].airport == f.airport) same.push_back(i);
  if (++g_feed_hops < (int) same.size()) {
    const auto here = std::find(same.begin(), same.end(), g_feed) - same.begin();
    g_feed = same[(here + 1) % same.size()];
    ESP_LOGW("tab5", "%s is silent, trying %s", f.key().c_str(), feed().key().c_str());
    sync_radio();
    start_feed(false);
    return;
  }
  ESP_LOGW("tab5", "No channel at %s is answering", f.airport.c_str());
  set_playing(false);
  note("No signal", 4000);
}

inline void build_radio(lv_obj_t *page) {
  static constexpr int Y = 662, H = 44;
  g_radio_btn = mk_btn(page, 724, Y, 110, H, "RADIO", g_fonts.small, &g_radio_l);
  lv_obj_add_event_cb(g_radio_btn, [](lv_event_t *) { set_playing(!g_playing); }, LV_EVENT_CLICKED, nullptr);

  lv_obj_t *channel = mk_btn(page, 838, Y, 196, H, "", g_fonts.small, &g_channel_l);
  lv_obj_set_style_border_color(channel, lv_color_hex(0xB07818), 0);
  set_color(g_channel_l, AMBER);
  lv_obj_add_event_cb(channel, [](lv_event_t *) {
    if (g_list) close_list();
    else open_list();
  }, LV_EVENT_CLICKED, nullptr);

  lv_obj_t *down = mk_btn(page, 1038, Y, 56, H, LV_SYMBOL_VOLUME_MID, &lv_font_montserrat_28);
  lv_obj_add_event_cb(down, [](lv_event_t *) { step_volume(-1); }, LV_EVENT_CLICKED, nullptr);
  lv_obj_t *up = mk_btn(page, 1098, Y, 56, H, LV_SYMBOL_VOLUME_MAX, &lv_font_montserrat_28);
  lv_obj_add_event_cb(up, [](lv_event_t *) { step_volume(+1); }, LV_EVENT_CLICKED, nullptr);
  sync_radio();
}

}  // namespace tab5
