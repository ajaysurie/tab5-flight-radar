#pragma once
// Background Companion API client for M5Stack Tab5 Flight Radar.
// Optional: compiled as a zero-overhead no-op when TAB5_COMPANION_URL is empty ("").
//
// Endpoints supported (see README.md for JSON contract):
//   1. GET /api/tab5/tune?lat=<lat>&lon=<lon>        -> Nearest LiveATC feeds (+ backup URLs)
//      GET /api/tab5/tune?airport=<code>             -> The same for one airport on the radio list
//   2. GET /api/tab5/status?airports=EWR,JFK,LGA,TEB -> Live FAA delay + METAR flight-category summary
//   3. GET /api/tab5/aircraft?hex=<hex>&cs=<cs>      -> Operator, reg, model, special tag, photo metadata
//   4. GET /api/tab5/photo?hex=<hex>                 -> 240x120 baseline JPEG decoded via ESP32-P4 HW JPEG
//   5. GET /api/flight/<callsign>                    -> Ticket number and the leg being flown now

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "driver/jpeg_decode.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esphome/components/json/json_util.h"
#include "esphome/core/hal.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "airport_cities.h"
#include "plain_words.h"

namespace tab5_comp {

static const char *const TAG = "tab5_comp";
static constexpr int MAX_FEEDS = 8;
static constexpr int PHOTO_MAX_W = 240;
static constexpr int PHOTO_MAX_H = 120;
static constexpr size_t JPEG_IN_CAP = 32768;
static constexpr size_t JPEG_OUT_CAP = 256 * 144 * 2;  // Rounded to 16px MCU multiples
static constexpr int AC_CACHE_N = 16;
static constexpr int TRIP_CACHE_N = 16;
static constexpr uint32_t TRIP_FRESH_MS = 300000;
static constexpr int LIST_MAX = 6;
static constexpr uint32_t LIST_RETRY_MS = 60000;

inline std::string g_base_url;
inline std::string g_airports = "EWR,JFK,LGA,TEB";

// The airports on the radio list, each fetched once.
struct Listed {
  std::string code;
  uint32_t try_at = 0;
  bool done = false;
};
inline std::vector<Listed> g_listed;

inline void configure(const char *url, const char *airports) {
  g_base_url = url ? url : "";
  while (!g_base_url.empty() && g_base_url.back() == '/') g_base_url.pop_back();
  g_airports = (airports && airports[0]) ? airports : "EWR,JFK,LGA,TEB";
  g_listed.clear();
  for (size_t at = 0; at < g_airports.size() && g_listed.size() < LIST_MAX;) {
    const size_t end = std::min(g_airports.find(',', at), g_airports.size());
    if (end > at) g_listed.push_back({g_airports.substr(at, end - at)});
    at = end + 1;
  }
}

// What people here call an airport. "New York" could be either of two.
inline std::string airport_name(const std::string &code) {
  if (code == "JFK") return "JFK";
  const char *city = tab5_cities::lookup(code);
  return city ? city : code;
}

inline bool enabled() { return !g_base_url.empty(); }

struct FeedItem {
  char label[24]{};
  char freq[12]{};
  char url[160]{};
  char backup[160]{};
};

struct TuneResult {
  bool auto_play = false;
  char airport[8]{};
  char name[48]{};
  float dist_mi = -1.0f;
  int count = 0;
  FeedItem feeds[MAX_FEEDS]{};
};

struct StatusResult {
  uint32_t seq = 0;
  int severity = 0;  // 0 = OK/VFR (green), 1 = delay/MVFR/? (amber), 2 = GND STOP/IFR (red)
  char summary[160]{};
  plain::News news{};
};

// What a callsign is flying right now. Answered is false when the lookup itself failed.
struct TripResult {
  uint32_t seq = 0;
  uint32_t at_ms = 0;
  std::string callsign;
  bool answered = false;
  plain::Trip trip;
};

struct AircraftMeta {
  uint32_t seq = 0;
  char hex[8]{};
  char reg[16]{};
  char op[48]{};
  char model[48]{};
  char type[12]{};
  char special[16]{};
  bool has_photo = false;
  char photo_url[160]{};
  char photo_credit[40]{};
};

struct PhotoState {
  uint32_t seq = 0;
  char hex[8]{};
  char credit[40]{};
  uint16_t w = 0;
  uint16_t h = 0;
  bool valid = false;
};

// ---- Shared mutex-protected state ----
inline SemaphoreHandle_t g_mtx = nullptr;
inline bool g_started = false;
inline volatile bool g_wifi_up = false;

inline std::vector<TuneResult> g_tunes;
inline TripResult g_trip{};
inline StatusResult g_status{};
inline AircraftMeta g_ac{};
inline PhotoState g_photo{};
inline uint8_t *g_disp_rgb565 = nullptr;  // PHOTO_MAX_W * PHOTO_MAX_H * 2 in PSRAM

// Pending work requests (coalesced — always serve latest request)
inline bool g_req_tune = false;
inline float g_req_tune_lat = 0.0f;
inline float g_req_tune_lon = 0.0f;
inline bool g_req_tune_play = false;

inline std::string g_req_trip;
inline bool g_req_status = false;

inline bool g_req_ac = false;
inline char g_req_ac_hex[8]{};
inline char g_req_ac_cs[16]{};

// Small RAM LRU cache for aircraft metadata (avoids repeat HTTPS calls when re-tapping a plane)
inline AircraftMeta g_ac_cache[AC_CACHE_N]{};
inline int g_ac_cache_head = 0;
inline TripResult g_trip_cache[TRIP_CACHE_N]{};
inline int g_trip_cache_head = 0;

// ---- Helpers ----
static inline const std::string &base_url() { return g_base_url; }

static inline void sanitize_ascii_sep(const char *src, char *dst, size_t dst_sz) {
  if (!dst || dst_sz == 0) return;
  size_t j = 0;
  for (size_t i = 0; src && src[i] && j + 1 < dst_sz; i++) {
    unsigned char c = (unsigned char) src[i];
    // Replace UTF-8 middle dot U+00B7 (0xC2 0xB7) with " | " for Roboto Condensed
    if (c == 0xC2 && (unsigned char) src[i + 1] == 0xB7) {
      if (j > 0 && dst[j - 1] == ' ') j--;
      const char *rep = " | ";
      for (int k = 0; rep[k] && j + 1 < dst_sz; k++) dst[j++] = rep[k];
      i++;  // consume 0xB7
      if (src[i + 1] == ' ') i++;  // avoid double space
    } else if (c >= 0x20 && c < 0x7F) {
      dst[j++] = (char) c;
    }
  }
  dst[j] = '\0';
}

static inline void url_encode_simple(const char *src, char *dst, size_t dst_sz) {
  size_t j = 0;
  for (size_t i = 0; src && src[i] && j + 4 < dst_sz; i++) {
    unsigned char c = (unsigned char) src[i];
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
        c == '-' || c == '_' || c == '.' || c == ',') {
      dst[j++] = (char) c;
    } else {
      snprintf(dst + j, 4, "%%%02X", c);
      j += 3;
    }
  }
  dst[j] = '\0';
}

static inline int http_get_buf(const char *url, uint8_t *out, size_t cap, size_t &out_len,
                               int timeout_ms = 10000) {
  out_len = 0;
  esp_http_client_config_t cfg = {};
  cfg.url = url;
  cfg.timeout_ms = timeout_ms;
  cfg.buffer_size = 4096;
  cfg.buffer_size_tx = 1024;
  cfg.method = HTTP_METHOD_GET;
  // Keep skip_cert_common_name_check = false so mbedtls sends TLS SNI (required by HTTPS virtual hosts / Cloudflare)
  esp_http_client_handle_t c = esp_http_client_init(&cfg);
  if (!c) return -1;
  esp_http_client_set_header(c, "User-Agent", "Tab5-FlightRadar/1.0");
  esp_http_client_set_header(c, "Accept", "*/*");
  int status = -1;
  if (esp_http_client_open(c, 0) == ESP_OK) {
    esp_http_client_fetch_headers(c);
    status = esp_http_client_get_status_code(c);
    if (status == 200) {
      int n;
      while ((n = esp_http_client_read(c, (char *) (out + out_len),
                                       (int) (cap - out_len))) > 0) {
        out_len += (size_t) n;
        if (out_len >= cap) break;
      }
    }
    esp_http_client_close(c);
  }
  esp_http_client_cleanup(c);
  return status;
}

static inline bool http_get_json(const char *url, std::string &out, int &status) {
  static uint8_t s_json_buf[16384];
  size_t len = 0;
  status = http_get_buf(url, s_json_buf, sizeof(s_json_buf) - 1, len, 10000);
  if (status != 200 || len == 0) {
    out.clear();
    return false;
  }
  s_json_buf[len] = '\0';
  out.assign((const char *) s_json_buf, len);
  return true;
}

// ---- Hardware JPEG Decoder (ESP32-P4 esp_driver_jpeg) ----
inline jpeg_decoder_handle_t g_jdec = nullptr;
inline uint8_t *g_jpeg_in = nullptr;
inline size_t g_jpeg_in_alloc = 0;
inline uint8_t *g_jpeg_out = nullptr;
inline size_t g_jpeg_out_alloc = 0;

static inline bool ensure_jpeg_engine() {
  if (g_jdec && g_jpeg_in && g_jpeg_out && g_disp_rgb565) return true;
  if (!g_disp_rgb565) {
    g_disp_rgb565 = (uint8_t *) heap_caps_malloc(PHOTO_MAX_W * PHOTO_MAX_H * 2,
                                                 MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!g_disp_rgb565) {
      ESP_LOGW(TAG, "PSRAM alloc failed for photo display buffer");
      return false;
    }
  }
  if (!g_jpeg_in) {
    jpeg_decode_memory_alloc_cfg_t in_cfg = {.buffer_direction = JPEG_DEC_ALLOC_INPUT_BUFFER};
    g_jpeg_in = (uint8_t *) jpeg_alloc_decoder_mem(JPEG_IN_CAP, &in_cfg, &g_jpeg_in_alloc);
  }
  if (!g_jpeg_out) {
    jpeg_decode_memory_alloc_cfg_t out_cfg = {.buffer_direction = JPEG_DEC_ALLOC_OUTPUT_BUFFER};
    g_jpeg_out = (uint8_t *) jpeg_alloc_decoder_mem(JPEG_OUT_CAP, &out_cfg, &g_jpeg_out_alloc);
  }
  if (!g_jpeg_in || !g_jpeg_out) {
    ESP_LOGW(TAG, "JPEG decoder DMA buffer alloc failed");
    return false;
  }
  if (!g_jdec) {
    jpeg_decode_engine_cfg_t eng = {};
    eng.intr_priority = 0;
    eng.timeout_ms = 2000;
    esp_err_t err = jpeg_new_decoder_engine(&eng, &g_jdec);
    if (err != ESP_OK) {
      ESP_LOGW(TAG, "jpeg_new_decoder_engine failed: %d", (int) err);
      g_jdec = nullptr;
      return false;
    }
  }
  return true;
}

// ---- Endpoint Handlers (called only from worker task) ----
static inline bool do_tune(const std::string &query, bool auto_play) {
  const std::string url = base_url() + "/api/tab5/tune?" + query;
  std::string body;
  int st = -1;
  if (!http_get_json(url.c_str(), body, st)) {
    ESP_LOGW(TAG, "tune HTTP %d: %s", st, url.c_str());
    return st == 404;
  }
  static TuneResult res;  // Only the worker task runs this, and its stack is small.
  res = {};
  res.auto_play = auto_play;
  const bool ok = esphome::json::parse_json(body, [&](JsonObject root) -> bool {
    snprintf(res.airport, sizeof(res.airport), "%s", (const char *) (root["airport"] | ""));
    snprintf(res.name, sizeof(res.name), "%s", (const char *) (root["name"] | ""));
    if (!root["dist_mi"].isNull()) res.dist_mi = root["dist_mi"].as<float>();
    JsonArray arr = root["feeds"].as<JsonArray>();
    if (!arr.isNull()) {
      for (JsonVariant v : arr) {
        if (res.count >= MAX_FEEDS) break;
        JsonObject o = v.as<JsonObject>();
        const char *lbl = o["label"] | "";
        const char *u = o["url"] | "";
        if (!lbl[0] || !u[0]) continue;
        FeedItem &f = res.feeds[res.count++];
        snprintf(f.label, sizeof(f.label), "%s", lbl);
        snprintf(f.freq, sizeof(f.freq), "%s", (const char *) (o["freq"] | ""));
        snprintf(f.url, sizeof(f.url), "%s", u);
        snprintf(f.backup, sizeof(f.backup), "%s", (const char *) (o["backup"] | ""));
      }
    }
    return true;
  });
  if (!ok) return false;
  ESP_LOGI(TAG, "Radio: %s (%s) has %d channels", res.airport, res.name, res.count);
  if (res.count == 0) return true;
  xSemaphoreTake(g_mtx, portMAX_DELAY);
  g_tunes.push_back(res);
  xSemaphoreGive(g_mtx);
  return true;
}

static inline void publish_trip(TripResult t) {
  xSemaphoreTake(g_mtx, portMAX_DELAY);
  t.seq = g_trip.seq + 1;
  g_trip = std::move(t);
  xSemaphoreGive(g_mtx);
}

static inline void do_trip(const std::string &callsign) {
  for (const TripResult &hit : g_trip_cache)
    if (hit.callsign == callsign && millis() - hit.at_ms < TRIP_FRESH_MS) return publish_trip(hit);
  TripResult t;
  t.callsign = callsign;
  t.at_ms = millis();
  std::string body;
  int st = -1;
  if (http_get_json((base_url() + "/api/flight/" + callsign).c_str(), body, st)) {
    t.answered = esphome::json::parse_json(body, [&](JsonObject root) -> bool {
      auto text = [](JsonVariant v) { return plain::ascii(v | ""); };
      t.trip.number = text(root["number"]);
      t.trip.airline = text(root["airline"]);
      JsonObject route = root["route"];
      if (!route.isNull()) {
        t.trip.from = text(route["origin"]["city"]);
        t.trip.to = text(route["destination"]["city"]);
      }
      return true;
    });
  } else {
    t.answered = st == 400 || st == 404;  // Not an airline flight, or nobody lists it.
  }
  ESP_LOGI(TAG, "trip %s: HTTP %d, %s to %s", callsign.c_str(), st, t.trip.from.c_str(), t.trip.to.c_str());
  if (t.answered) {
    g_trip_cache[g_trip_cache_head] = t;
    g_trip_cache_head = (g_trip_cache_head + 1) % TRIP_CACHE_N;
  }
  publish_trip(std::move(t));
}

static inline void do_status() {
  char enc_ap[96];
  url_encode_simple(g_airports.c_str(), enc_ap, sizeof(enc_ap));
  char url[256];
  snprintf(url, sizeof(url), "%s/api/tab5/status?airports=%s", base_url().c_str(), enc_ap);
  std::string body;
  int st = -1;
  if (!http_get_json(url, body, st)) {
    ESP_LOGW(TAG, "status HTTP %d", st);
    return;
  }
  StatusResult res{};
  bool ok = esphome::json::parse_json(body, [&](JsonObject root) -> bool {
    const char *sum = root["summary"] | "";
    sanitize_ascii_sep(sum, res.summary, sizeof(res.summary));
    int sev = 0;
    if (strstr(res.summary, "GND STOP") || strstr(res.summary, "LIFR") ||
        strstr(res.summary, " IFR")) {
      sev = 2;
    } else if (strstr(res.summary, "ARR") || strstr(res.summary, "DEP") ||
               strstr(res.summary, "MVFR") || strstr(res.summary, " ?")) {
      sev = 1;
    }
    JsonArray arr = root["airports"].as<JsonArray>();
    plain::Airport list[LIST_MAX];
    int listed = 0;
    if (!arr.isNull()) {
      for (JsonVariant v : arr) {
        JsonObject o = v.as<JsonObject>();
        const bool known = !o["delay"].isNull();
        const bool late = known && o["delay"].as<bool>();
        if (late && sev < 1) sev = 1;
        if (listed < LIST_MAX) list[listed++] = {airport_name(o["code"] | ""), known, late, o["detail"] | ""};
      }
    }
    res.news = plain::delays(list, listed);
    res.severity = sev;
    return true;
  });
  if (!ok || !res.summary[0]) return;
  ESP_LOGI(TAG, "FAA status [sev=%d]: %s", res.severity, res.summary);
  xSemaphoreTake(g_mtx, portMAX_DELAY);
  res.seq = g_status.seq + 1;
  g_status = res;
  xSemaphoreGive(g_mtx);
}

static inline void do_photo(const char *hex, const char *photo_url, const char *credit) {
  if (!hex || !hex[0] || !ensure_jpeg_engine()) return;
  // Already holding this plane's photo: hand it over again instead of downloading it
  xSemaphoreTake(g_mtx, portMAX_DELAY);
  bool already = (g_photo.valid && strcmp(g_photo.hex, hex) == 0);
  if (already) g_photo.seq++;
  xSemaphoreGive(g_mtx);
  if (already) return;

  char url[220];
  if (photo_url && strncmp(photo_url, "http", 4) == 0) {
    snprintf(url, sizeof(url), "%s", photo_url);
  } else {
    snprintf(url, sizeof(url), "%s/api/tab5/photo?hex=%s", base_url().c_str(), hex);
  }
  size_t jpg_len = 0;
  int st = http_get_buf(url, g_jpeg_in, JPEG_IN_CAP, jpg_len, 10000);
  if (st == 204 || st != 200 || jpg_len < 64) {
    ESP_LOGD(TAG, "photo %s: HTTP %d (%u B)", hex, st, (unsigned) jpg_len);
    return;
  }

  jpeg_decode_picture_info_t info = {};
  esp_err_t err = jpeg_decoder_get_info(g_jpeg_in, (uint32_t) jpg_len, &info);
  if (err != ESP_OK || info.width == 0 || info.height == 0 ||
      info.width > PHOTO_MAX_W || info.height > PHOTO_MAX_H) {
    ESP_LOGW(TAG, "photo %s: bad JPEG header err=%d (%ux%u)",
             hex, (int) err, (unsigned) info.width, (unsigned) info.height);
    return;
  }

  jpeg_decode_cfg_t dcfg = {};
  dcfg.output_format = JPEG_DECODE_OUT_FORMAT_RGB565;
  dcfg.rgb_order = JPEG_DEC_RGB_ELEMENT_ORDER_BGR;  // Little-endian RGB565 matching LVGL
  dcfg.conv_std = JPEG_YUV_RGB_CONV_STD_BT601;

  uint32_t out_bytes = 0;
  err = jpeg_decoder_process(g_jdec, &dcfg, g_jpeg_in, (uint32_t) jpg_len,
                             g_jpeg_out, (uint32_t) g_jpeg_out_alloc, &out_bytes);
  if (err != ESP_OK) {
    ESP_LOGW(TAG, "photo %s: HW JPEG decode failed err=%d", hex, (int) err);
    return;
  }

  uint32_t mcu_w = (info.sample_method == JPEG_DOWN_SAMPLING_YUV444 ||
                    info.sample_method == JPEG_DOWN_SAMPLING_GRAY) ? 8 : 16;
  uint32_t pad_w = (info.width + mcu_w - 1) & ~(mcu_w - 1);
  uint32_t src_stride = pad_w * 2;
  uint32_t dst_stride = info.width * 2;

  xSemaphoreTake(g_mtx, portMAX_DELAY);
  // Only publish if user hasn't switched to a different aircraft while we were downloading
  if (strcmp(g_ac.hex, hex) == 0) {
    for (uint32_t y = 0; y < info.height; y++) {
      memcpy(g_disp_rgb565 + y * dst_stride, g_jpeg_out + y * src_stride, dst_stride);
    }
    snprintf(g_photo.hex, sizeof(g_photo.hex), "%s", hex);
    snprintf(g_photo.credit, sizeof(g_photo.credit), "%s",
             (credit && credit[0]) ? credit : "airport-data.com");
    g_photo.w = (uint16_t) info.width;
    g_photo.h = (uint16_t) info.height;
    g_photo.valid = true;
    g_photo.seq++;
    ESP_LOGI(TAG, "photo %s decoded via HW JPEG: %ux%u (%u B -> %u B RGB565, credit=%s, heap=%uK psram=%uK)",
             hex, (unsigned) info.width, (unsigned) info.height,
             (unsigned) jpg_len, (unsigned) out_bytes, g_photo.credit,
             (unsigned) (heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
             (unsigned) (heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
  }
  xSemaphoreGive(g_mtx);
}

static inline void do_aircraft(const char *hex, const char *cs) {
  if (!hex || !hex[0]) return;

  // 1. Check RAM LRU cache first
  for (int i = 0; i < AC_CACHE_N; i++) {
    if (strcmp(g_ac_cache[i].hex, hex) == 0) {
      AircraftMeta hit = g_ac_cache[i];
      xSemaphoreTake(g_mtx, portMAX_DELAY);
      hit.seq = g_ac.seq + 1;
      g_ac = hit;
      xSemaphoreGive(g_mtx);
      if (hit.has_photo) do_photo(hit.hex, hit.photo_url, hit.photo_credit);
      return;
    }
  }

  // 2. Fetch from companion API
  char enc_cs[32];
  url_encode_simple(cs ? cs : "", enc_cs, sizeof(enc_cs));
  char url[256];
  snprintf(url, sizeof(url), "%s/api/tab5/aircraft?hex=%s&cs=%s",
           base_url().c_str(), hex, enc_cs);
  std::string body;
  int st = -1;
  if (!http_get_json(url, body, st)) {
    ESP_LOGW(TAG, "aircraft %s HTTP %d", hex, st);
    return;
  }

  AircraftMeta m{};
  snprintf(m.hex, sizeof(m.hex), "%s", hex);
  bool ok = esphome::json::parse_json(body, [&](JsonObject root) -> bool {
    snprintf(m.reg, sizeof(m.reg), "%s", (const char *) (root["reg"] | ""));
    snprintf(m.op, sizeof(m.op), "%s", (const char *) (root["operator"] | ""));
    snprintf(m.model, sizeof(m.model), "%s", (const char *) (root["model"] | ""));
    snprintf(m.type, sizeof(m.type), "%s", (const char *) (root["type"] | ""));
    snprintf(m.special, sizeof(m.special), "%s", (const char *) (root["special"] | ""));
    m.has_photo = root["has_photo"] | false;
    snprintf(m.photo_url, sizeof(m.photo_url), "%s", (const char *) (root["photo_url"] | ""));
    snprintf(m.photo_credit, sizeof(m.photo_credit), "%s",
             (const char *) (root["photo_credit"] | "airport-data.com"));
    return true;
  });
  if (!ok) return;

  g_ac_cache[g_ac_cache_head] = m;
  g_ac_cache_head = (g_ac_cache_head + 1) % AC_CACHE_N;

  ESP_LOGI(TAG, "aircraft %s: op='%s' reg='%s' model='%s' special='%s' photo=%d",
           m.hex, m.op, m.reg, m.model, m.special, m.has_photo ? 1 : 0);

  xSemaphoreTake(g_mtx, portMAX_DELAY);
  m.seq = g_ac.seq + 1;
  g_ac = m;
  xSemaphoreGive(g_mtx);

  if (m.has_photo) {
    do_photo(m.hex, m.photo_url, m.photo_credit);
  }
}

static inline Listed *next_listed(uint32_t now) {
  for (Listed &l : g_listed)
    if (!l.done && (l.try_at == 0 || (int32_t) (now - l.try_at) >= 0)) return &l;
  return nullptr;
}

static inline void worker_task(void *) {
  uint32_t last_status_ms = 0;
  for (;;) {
    if (!g_wifi_up) {
      vTaskDelay(pdMS_TO_TICKS(500));
      continue;
    }

    bool want_tune = false, tune_play = false;
    float tlat = 0.0f, tlon = 0.0f;
    std::string want_trip;
    Listed *want_listed = nullptr;
    bool want_status = false;
    bool want_ac = false;
    char ahex[8]{}, acs[16]{};

    uint32_t now = millis();
    xSemaphoreTake(g_mtx, portMAX_DELAY);
    if (g_req_tune) {
      want_tune = true;
      tlat = g_req_tune_lat;
      tlon = g_req_tune_lon;
      tune_play = g_req_tune_play;
      g_req_tune = false;
    } else if (!g_req_trip.empty()) {
      want_trip.swap(g_req_trip);
    } else if (g_req_ac) {
      want_ac = true;
      snprintf(ahex, sizeof(ahex), "%s", g_req_ac_hex);
      snprintf(acs, sizeof(acs), "%s", g_req_ac_cs);
      g_req_ac = false;
    } else if (Listed *next = next_listed(now)) {
      want_listed = next;
    } else if (g_req_status || last_status_ms == 0 || (now - last_status_ms) >= 300000UL) {
      want_status = true;
      g_req_status = false;
    }
    xSemaphoreGive(g_mtx);

    if (want_tune) {
      char query[48];
      snprintf(query, sizeof(query), "lat=%.4f&lon=%.4f", tlat, tlon);
      do_tune(query, tune_play);
    } else if (!want_trip.empty()) {
      do_trip(want_trip);
    } else if (want_listed) {
      want_listed->done = do_tune("airport=" + want_listed->code, false);
      want_listed->try_at = millis() + LIST_RETRY_MS;
    } else if (want_ac) {
      do_aircraft(ahex, acs);
    } else if (want_status) {
      last_status_ms = millis();
      do_status();
    } else {
      vTaskDelay(pdMS_TO_TICKS(150));
    }
  }
}

// ---- Public API called from LVGL main loop ----
inline void start() {
  if (!enabled() || g_started) return;
  g_started = true;
  g_mtx = xSemaphoreCreateMutex();
  xTaskCreatePinnedToCore(worker_task, "tab5_comp", 10240, nullptr, 2, nullptr, 1);
  ESP_LOGI(TAG, "Companion API worker started: %s (airports=%s)",
           g_base_url.c_str(), g_airports.c_str());
}

inline void set_wifi_up(bool up) { g_wifi_up = up; }

inline void request_tune(float lat, float lon, bool auto_play) {
  if (!enabled() || !g_mtx) return;
  xSemaphoreTake(g_mtx, portMAX_DELAY);
  g_req_tune = true;
  g_req_tune_lat = lat;
  g_req_tune_lon = lon;
  g_req_tune_play = auto_play;
  xSemaphoreGive(g_mtx);
}

inline void request_aircraft(uint32_t hex_num, const std::string &cs) {
  if (!enabled() || !g_mtx || hex_num == 0) return;
  char h[8];
  snprintf(h, sizeof(h), "%06x", (unsigned) (hex_num & 0xFFFFFFu));
  xSemaphoreTake(g_mtx, portMAX_DELAY);
  snprintf(g_req_ac_hex, sizeof(g_req_ac_hex), "%s", h);
  snprintf(g_req_ac_cs, sizeof(g_req_ac_cs), "%s", cs.c_str());
  g_req_ac = true;
  xSemaphoreGive(g_mtx);
}

inline void request_trip(const std::string &callsign) {
  if (!enabled() || !g_mtx) return;
  char safe[32];
  url_encode_simple(callsign.c_str(), safe, sizeof(safe));
  xSemaphoreTake(g_mtx, portMAX_DELAY);
  g_req_trip = safe;
  xSemaphoreGive(g_mtx);
}

inline bool poll_tune(TuneResult &out) {
  if (!enabled() || !g_mtx || xSemaphoreTake(g_mtx, 0) != pdTRUE) return false;
  const bool any = !g_tunes.empty();
  if (any) {
    out = g_tunes.front();
    g_tunes.erase(g_tunes.begin());
  }
  xSemaphoreGive(g_mtx);
  return any;
}

inline bool poll_trip(uint32_t &seen_seq, TripResult &out) {
  if (!enabled() || !g_mtx || xSemaphoreTake(g_mtx, 0) != pdTRUE) return false;
  const bool changed = g_trip.seq != seen_seq;
  if (changed) {
    out = g_trip;
    seen_seq = g_trip.seq;
  }
  xSemaphoreGive(g_mtx);
  return changed;
}

inline bool poll_status(uint32_t &seen_seq, StatusResult &out) {
  if (!enabled() || !g_mtx) return false;
  bool changed = false;
  if (xSemaphoreTake(g_mtx, 0) == pdTRUE) {
    if (g_status.seq != seen_seq) {
      out = g_status;
      seen_seq = g_status.seq;
      changed = true;
    }
    xSemaphoreGive(g_mtx);
  }
  return changed;
}

inline bool poll_aircraft(uint32_t &seen_seq, AircraftMeta &out) {
  if (!enabled() || !g_mtx) return false;
  bool changed = false;
  if (xSemaphoreTake(g_mtx, 0) == pdTRUE) {
    if (g_ac.seq != seen_seq) {
      out = g_ac;
      seen_seq = g_ac.seq;
      changed = true;
    }
    xSemaphoreGive(g_mtx);
  }
  return changed;
}

inline bool poll_photo(uint32_t &seen_seq, PhotoState &out) {
  if (!enabled() || !g_mtx) return false;
  bool changed = false;
  if (xSemaphoreTake(g_mtx, 0) == pdTRUE) {
    if (g_photo.seq != seen_seq) {
      out = g_photo;
      seen_seq = g_photo.seq;
      changed = true;
    }
    xSemaphoreGive(g_mtx);
  }
  return changed;
}

}  // namespace tab5_comp
