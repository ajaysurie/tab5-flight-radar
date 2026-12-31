#pragma once
// Battery level and charging for the Tab5's two-cell pack. Tested by tools/run_tab5_test.sh.
#include <cmath>

namespace charger {

// How full the pack is. Charging lifts its voltage and use pulls it down, by about 0.17 V an amp on this
// pack, so that is taken out first. Below zero amps is charging.
inline int percent(float volts, float amps) {
  const float resting = volts + (std::isnan(amps) ? 0.0f : amps * 0.17f);
  const long pct = lroundf((resting - 6.40f) / (8.35f - 6.40f) * 100.0f);
  return pct < 0 ? 0 : pct > 100 ? 100 : (int) pct;
}

// A battery that neither fills nor drains means the Tab5 runs from its cable with the charger off. Unplugged,
// it draws ten times this much. Close to full the charger is right to rest.
inline bool waiting(float volts, float amps) {
  return !std::isnan(volts) && !std::isnan(amps) && fabsf(amps) < 0.03f && percent(volts, amps) < 95;
}

}  // namespace charger
