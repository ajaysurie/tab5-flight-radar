#pragma once
// Everyday wording for the Tab5's plane card, alerts and radio list. No LVGL or ESPHome in here, so
// tools/run_tab5_test.sh can check it on a computer.
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include "plain_names.h"

namespace plain {

template<size_t N> inline const char *find(const Name (&table)[N], const std::string &code) {
  for (const Name &n : table)
    if (code == n.code) return n.text;
  return nullptr;
}

inline std::string title_case(const std::string &s) {
  std::string out = s;
  bool start = true;
  for (char &c : out) {
    c = (char) (start ? toupper((unsigned char) c) : tolower((unsigned char) c));
    start = c == ' ' || c == '-';
  }
  return out;
}

// "Boeing 737 MAX" from the type code, else the feed's own description.
inline std::string model_of(const std::string &type, const std::string &desc) {
  if (const char *known = find(MODELS, type)) return known;
  return desc.empty() ? type : title_case(desc);
}

// Splits "UAL0121" into "UAL" and "121". Only airline flights look like this.
inline bool airline_flight(const std::string &callsign, std::string &prefix, std::string &digits) {
  if (callsign.size() < 4) return false;
  for (int i = 0; i < 3; i++)
    if (!isupper((unsigned char) callsign[i])) return false;
  size_t at = 3;
  while (at + 1 < callsign.size() && callsign[at] == '0') at++;
  if (!isdigit((unsigned char) callsign[at])) return false;
  prefix = callsign.substr(0, 3);
  digits = callsign.substr(at);
  return true;
}

// "United 5562" from a ticket number, "SkyWest 5562" from a radio callsign, else what the plane sends.
inline std::string name_of(const std::string &number, const std::string &callsign, const std::string &airline,
                           const std::string &reg) {
  if (number.size() > 2 && isdigit((unsigned char) number[2]))
    if (const char *sold_by = find(TICKET, number.substr(0, 2))) return std::string(sold_by) + " " + number.substr(2);
  std::string prefix, digits;
  if (airline_flight(callsign, prefix, digits)) {
    const char *known = find(AIRLINES, prefix);
    const std::string by = known ? known : airline;
    if (!by.empty()) return by + " " + digits;
  }
  if (!callsign.empty() && callsign[0] != '#' && callsign != "?") return callsign;
  return reg.empty() ? "Unlisted plane" : reg;
}

inline std::string commas(long n) {
  std::string s = std::to_string(labs(n));
  for (int i = (int) s.size() - 3; i > 0; i -= 3) s.insert((size_t) i, ",");
  return n < 0 ? "-" + s : s;
}

inline const char *compass(float degrees) {
  static const char *const POINTS[] = {"north", "northeast", "east", "southeast", "south", "southwest", "west", "northwest"};
  return POINTS[((int) lroundf(degrees / 45.0f) % 8 + 8) % 8];
}

inline std::string height(float meters, bool imperial) {
  const float v = imperial ? meters * 3.28084f : meters;
  return commas(lroundf(fmaxf(v, 0.0f) / 100.0f) * 100) + (imperial ? " ft" : " m");
}

inline std::string speed(float mps, bool imperial) {
  return std::to_string(lroundf(mps * (imperial ? 2.23694f : 3.6f))) + (imperial ? " mph" : " km/h");
}

inline std::string distance(float km, bool imperial) {
  const float v = imperial ? km * 0.621371f : km;
  char b[16];
  snprintf(b, sizeof(b), v < 9.95f ? "%.1f %s" : "%.0f %s", v, imperial ? "mi" : "km");
  return b;
}

// Climb rate in m/s. Two is about 400 ft a minute, below which a plane is holding its height.
inline const char *motion(float climb) { return climb > 2.0f ? "climbing" : climb < -2.0f ? "descending" : "level"; }

struct Trip {
  std::string number, airline, from, to;
};

// The three lines that say what a plane is, most useful first.
struct Card {
  std::string title, line, note;
};

inline Card describe(const Trip &trip, const std::string &callsign, const std::string &reg, const std::string &model,
                     const std::string &owner) {
  const std::string name = name_of(trip.number, callsign, trip.airline, reg);
  if (!trip.from.empty() && !trip.to.empty()) return {name, trip.from + " to " + trip.to, model};
  std::string prefix, digits;
  if (airline_flight(callsign, prefix, digits) && name != callsign) return {name, model, ""};
  // Say what a private plane is. Its tail number means little to most people.
  if (model.empty()) return {name, owner == name ? "" : owner, ""};
  return {model, name, owner == name ? "" : owner};
}

// The Tab5's fonts only have plain letters, so "São Paulo" becomes "Sao Paulo".
inline std::string ascii(const std::string &s) {
  static const char *const LATIN = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
  std::string out;
  for (size_t i = 0; i < s.size(); i++) {
    const unsigned char c = (unsigned char) s[i];
    if (c < 0x80) out += (char) c;
    else if (c == 0xC3 && i + 1 < s.size()) out += LATIN[(unsigned char) s[++i] & 0x3F];
  }
  return out;
}

// One airport from the FAA status answer. Detail is "45m ARR", "20m DEP", "GND STOP" or "ARR DELAY".
struct Airport {
  std::string name;
  bool known, late;
  std::string detail;
};

struct News {
  std::string text;
  int level;  // 0 fine, 1 late, 2 stopped
};

inline News delays(const Airport *list, int n) {
  std::string late, fine;
  int level = 0, fine_n = 0, seen = 0;
  for (int i = 0; i < n; i++)
    if (list[i].known && !list[i].late) fine_n++;
  for (int i = 0; i < n; i++) {
    const Airport &a = list[i];
    if (!a.known) continue;
    if (!a.late) {
      seen++;
      fine += (seen == 1 ? "" : seen == fine_n ? " or " : ", ") + a.name;
      continue;
    }
    std::string how = " delayed";
    const std::string what = a.detail.find("DEP") != std::string::npos ? " departures" : a.detail.find("ARR") != std::string::npos ? " arrivals" : "";
    if (a.detail.find("STOP") != std::string::npos) {
      how = " stopped";
      level = 2;
    } else {
      if (level < 1) level = 1;
      if (const int minutes = atoi(a.detail.c_str())) how = " " + std::to_string(minutes) + " min late";
    }
    if (!late.empty()) late += ", ";
    late += a.name + what + how;
  }
  if (!late.empty()) return {late, level};
  return {fine.empty() ? "" : "No delays at " + fine, 0};
}

// "TWR" on the radio list reads as "Tower".
inline std::string channel(const std::string &label) {
  static const Name WORDS[] = {{"TWR", "Tower"}, {"GND", "Ground"}, {"APP", "Approach"}, {"DEP", "Departures"},
                               {"CLR", "Clearance"}, {"ATIS", "Airport info"}, {"FINAL", "Final approach"}, {"RADIO", "Radio"}};
  std::string out, word;
  auto flush = [&]() {
    if (word.empty()) return;
    const char *known = find(WORDS, word);
    out += known ? known : title_case(word);
    word.clear();
  };
  for (char c : label) {
    if (isalnum((unsigned char) c)) word += c;
    else { flush(); out += c; }
  }
  flush();
  return out;
}

// Which plane to talk about when none is picked: the closest one in the air. It stays put until another
// is clearly closer, so the card doesn't flick between two planes.
inline int closest(const float *km, const bool *flying, int n, int current) {
  int best = -1;
  for (int i = 0; i < n; i++)
    if (flying[i] && (best < 0 || km[i] < km[best])) best = i;
  if (best >= 0 && current >= 0 && current < n && flying[current] && km[current] < km[best] * 1.3f + 0.8f) return current;
  return best;
}

}  // namespace plain
