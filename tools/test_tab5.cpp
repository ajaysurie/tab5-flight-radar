// Host tests for the Tab5 wording, label placement and battery level. Run with tools/run_tab5_test.sh.
#include <cstdio>
#include <cstdlib>
#include <string>
#include "../charger.h"
#include "../label_fit.h"
#include "../plain_words.h"

static int g_failed = 0, g_checks = 0;
static void same(const std::string &got, const std::string &want, int line) {
  g_checks++;
  if (got == want) return;
  g_failed++;
  printf("line %d: got \"%s\", want \"%s\"\n", line, got.c_str(), want.c_str());
}
static void yes(bool ok, const char *what, int line) {
  g_checks++;
  if (ok) return;
  g_failed++;
  printf("line %d: %s\n", line, what);
}
#define SAME(got, want) same(got, want, __LINE__)
#define YES(cond) yes(cond, #cond, __LINE__)

static void names() {
  SAME(plain::name_of("UA1610", "UAL1610", "United Airlines", ""), "United 1610");
  SAME(plain::name_of("DL5605", "RPA5605", "", ""), "Delta 5605");
  SAME(plain::name_of("5X5086", "UPS5086", "United Parcel Service", "N171UP"), "UPS 5086");
  SAME(plain::name_of("", "RPA0045", "", ""), "Republic 45");
  SAME(plain::name_of("", "XYZ12", "Some Air", ""), "Some Air 12");
  SAME(plain::name_of("", "XYZ12", "", ""), "XYZ12");
  SAME(plain::name_of("", "N543TH", "", "N543TH"), "N543TH");
  SAME(plain::name_of("", "#A1B2C3", "", ""), "Unlisted plane");
  SAME(plain::model_of("B39M", "BOEING 737 MAX 9"), "Boeing 737 MAX");
  SAME(plain::model_of("ZZZZ", "EPIC AIRCRAFT Epic LT"), "Epic Aircraft Epic Lt");
  SAME(plain::model_of("", ""), "");
}

static void cards() {
  auto c = plain::describe({"UA274", "United Airlines", "San Francisco", "Newark"}, "UAL274", "N1", "Boeing 737 MAX", "United Airlines");
  SAME(c.title, "United 274"); SAME(c.line, "San Francisco to Newark"); SAME(c.note, "Boeing 737 MAX");
  c = plain::describe({"AA1802", "", "", ""}, "AAL1802", "", "Boeing 737", "");
  SAME(c.title, "American 1802"); SAME(c.line, "Boeing 737"); SAME(c.note, "");
  c = plain::describe({}, "N543TH", "N543TH", "Cessna 172", "N543TH");
  SAME(c.title, "Cessna 172"); SAME(c.line, "N543TH"); SAME(c.note, "");
  c = plain::describe({}, "JKR26", "N26FJ", "Dassault Falcon 2000", "");
  SAME(c.title, "Dassault Falcon 2000"); SAME(c.line, "JKR26"); SAME(c.note, "");
  c = plain::describe({}, "N200PK", "N200PK", "", "Someone LLC");
  SAME(c.title, "N200PK"); SAME(c.line, "Someone LLC"); SAME(c.note, "");
}

static void numbers() {
  SAME(plain::height(3604, true), "11,800 ft");
  SAME(plain::height(-20, true), "0 ft");
  SAME(plain::height(3604, false), "3,600 m");
  SAME(plain::speed(162.3f, true), "363 mph");
  SAME(plain::distance(12.9f, true), "8.0 mi");
  SAME(plain::distance(32.0f, true), "20 mi");
  SAME(plain::compass(0), "north"); SAME(plain::compass(359), "north"); SAME(plain::compass(135), "southeast");
  SAME(plain::motion(5), "climbing"); SAME(plain::motion(-5), "descending"); SAME(plain::motion(0.5f), "level");
  SAME(plain::channel("TWR"), "Tower"); SAME(plain::channel("APP/DEP"), "Approach/Departures"); SAME(plain::channel("CAMRN"), "Camrn");
}

static void airports() {
  plain::Airport a[] = {{"Newark", true, false, ""}, {"JFK", true, false, ""}, {"LaGuardia", true, false, ""}};
  SAME(plain::delays(a, 3).text, "No delays at Newark, JFK or LaGuardia");
  SAME(plain::delays(a, 1).text, "No delays at Newark");
  a[1].known = false;
  SAME(plain::delays(a, 3).text, "No delays at Newark or LaGuardia");
  a[0] = {"Newark", true, true, "45m ARR"};
  SAME(plain::delays(a, 3).text, "Newark arrivals 45 min late");
  YES(plain::delays(a, 3).level == 1);
  a[2] = {"LaGuardia", true, true, "GND STOP"};
  SAME(plain::delays(a, 3).text, "Newark arrivals 45 min late, LaGuardia stopped");
  YES(plain::delays(a, 3).level == 2);
  a[0].detail = "DEP DELAY";
  SAME(plain::delays(a, 1).text, "Newark departures delayed");
  a[0].known = false;
  SAME(plain::delays(a, 1).text, "");
  SAME(plain::ascii("S\xC3\xA3o Paulo"), "Sao Paulo");
  SAME(plain::ascii("Z\xC3\xBCrich"), "Zurich");
}

static void nearest() {
  const float km[] = {9, 5, 5.5f, 1};
  const bool flying[] = {true, true, true, false};
  YES(plain::closest(km, flying, 4, -1) == 1);
  YES(plain::closest(km, flying, 4, 2) == 2);
  YES(plain::closest(km, flying, 4, 0) == 1);
  YES(plain::closest(km, flying, 4, 3) == 1);
  YES(plain::closest(km, flying, 0, -1) == -1);
}

// No shown label may cover another label, another plane, a control, or leave the radar.
static void labels() {
  using namespace labelfit;
  const Box screen{4, 4, 712, 712};
  const Box taken[] = {{28, 648, 182, 44}, {655, 588, 61, 128}};
  srand(7);
  int shown = 0, total = 0;
  for (int round = 0; round < 400; round++) {
    Plane p[40];
    const int n = 1 + rand() % 40;
    for (int i = 0; i < n; i++) p[i] = {20 + rand() % 680, 20 + rand() % 680, 60 + rand() % 20, 26, i ? i : -1, HIDDEN};
    for (int pass = 0; pass < 3; pass++) {
      place(p, n, screen, taken, 2);
      for (int i = 0; i < n; i++) { p[i].x += rand() % 5 - 2; p[i].y += rand() % 5 - 2; }
    }
    place(p, n, screen, taken, 2);
    for (int i = 1; i < n; i++) {
      total++;
      if (p[i].spot == HIDDEN) continue;
      shown++;
      const Box b = label_at(p[i], p[i].spot);
      YES(b.inside(screen));
      for (const Box &t : taken) YES(!b.hits(t));
      for (int k = 0; k < n; k++) {
        if (k == i) continue;
        YES(!b.hits(icon_at(p[k])));
        if (k > 0 && p[k].spot != HIDDEN) YES(!b.hits(label_at(p[k], p[k].spot)));
      }
    }
    YES(p[0].spot != HIDDEN);
  }
  printf("labels: %d of %d random planes keep a name\n", shown, total);

  Plane still{300, 300, 70, 26, 1, LEFT_UP};
  place(&still, 1, screen, nullptr, 0);
  YES(still.spot == LEFT_UP);
  Plane edge{700, 300, 70, 26, 1, HIDDEN};
  place(&edge, 1, screen, nullptr, 0);
  YES(edge.spot == LEFT);
}

static void battery() {
  // Read off one Tab5 within a minute, at rest and at two charging speeds.
  YES(abs(charger::percent(7.811f, 0.0015f) - 72) <= 1);
  YES(abs(charger::percent(7.890f, -0.4739f) - 72) <= 1);
  YES(abs(charger::percent(7.981f, -0.9734f) - 73) <= 1);
  YES(charger::percent(5.9f, 0.4f) == 0);
  YES(charger::percent(8.6f, NAN) == 100);
  YES(charger::waiting(7.846f, 0.0015f));    // Plugged in, charger off
  YES(!charger::waiting(7.924f, -0.4739f));  // Charging
  YES(!charger::waiting(7.4f, 0.41f));       // Unplugged
  YES(!charger::waiting(8.33f, 0.001f));     // Full
  YES(!charger::waiting(NAN, NAN));          // No reading yet
}

int main() {
  names(); cards(); numbers(); airports(); nearest(); labels(); battery();
  printf("%d checks, %d failed\n", g_checks, g_failed);
  return g_failed ? 1 : 0;
}
