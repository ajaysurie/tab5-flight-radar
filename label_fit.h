#pragma once
// Finds each plane's label a spot where it covers nothing else. Pure geometry, tested by tools/run_tab5_test.sh.
#include <cstdint>

namespace labelfit {

struct Box {
  int x, y, w, h;
  bool hits(const Box &o) const { return x < o.x + o.w && o.x < x + w && y < o.y + o.h && o.y < y + h; }
  bool inside(const Box &o) const { return x >= o.x && y >= o.y && x + w <= o.x + o.w && y + h <= o.y + o.h; }
};

// Where a label sits around its plane, best first.
enum Spot : int8_t { HIDDEN = -1, RIGHT, LEFT, RIGHT_UP, RIGHT_DOWN, LEFT_UP, LEFT_DOWN, ABOVE, BELOW, SPOTS };

inline constexpr int ICON = 24;  // The drawn plane, without the clear edge of its 28 px image.
inline constexpr int GAP = 16;   // From the middle of the plane to the label.
inline constexpr int STEP = 18;  // How far a label moves up or down to clear a neighbor.

struct Plane {
  int x, y;       // Middle of the plane.
  int w, h;       // Size of its label.
  int rank;       // Lowest is placed first.
  Spot spot;      // In: where the label is now. Out: where it goes.
};

inline Box icon_at(const Plane &p) { return {p.x - ICON / 2, p.y - ICON / 2, ICON, ICON}; }

inline Box label_at(const Plane &p, Spot s) {
  const int mid = p.y - p.h / 2;
  switch (s) {
    case RIGHT: return {p.x + GAP, mid, p.w, p.h};
    case LEFT: return {p.x - GAP - p.w, mid, p.w, p.h};
    case RIGHT_UP: return {p.x + GAP, mid - STEP, p.w, p.h};
    case RIGHT_DOWN: return {p.x + GAP, mid + STEP, p.w, p.h};
    case LEFT_UP: return {p.x - GAP - p.w, mid - STEP, p.w, p.h};
    case LEFT_DOWN: return {p.x - GAP - p.w, mid + STEP, p.w, p.h};
    case ABOVE: return {p.x - p.w / 2, p.y - GAP - p.h, p.w, p.h};
    default: return {p.x - p.w / 2, p.y + GAP, p.w, p.h};
  }
}

// A label keeps its spot while that still works, so labels don't hop around as planes move.
inline void place(Plane *planes, int n, const Box &screen, const Box *taken, int taken_n) {
  static constexpr int MAX = 64;
  if (n > MAX) n = MAX;
  int order[MAX];
  for (int i = 0; i < n; i++) {
    int k = i;
    for (; k > 0 && planes[order[k - 1]].rank > planes[i].rank; k--) order[k] = order[k - 1];
    order[k] = i;
  }
  Box placed[MAX];
  int placed_n = 0;
  auto fits = [&](int self, const Box &b) {
    if (!b.inside(screen)) return false;
    for (int i = 0; i < taken_n; i++)
      if (b.hits(taken[i])) return false;
    for (int i = 0; i < placed_n; i++)
      if (b.hits(placed[i])) return false;
    for (int i = 0; i < n; i++)
      if (i != self && b.hits(icon_at(planes[i]))) return false;
    return true;
  };
  for (int k = 0; k < n; k++) {
    Plane &p = planes[order[k]];
    Spot best = HIDDEN;
    if (p.spot >= 0 && fits(order[k], label_at(p, p.spot))) best = p.spot;
    for (int s = 0; best == HIDDEN && s < SPOTS; s++)
      if (fits(order[k], label_at(p, (Spot) s))) best = (Spot) s;
    // The plane you picked always keeps its name.
    if (best == HIDDEN && p.rank < 0) best = label_at(p, RIGHT).inside(screen) ? RIGHT : LEFT;
    p.spot = best;
    if (best != HIDDEN) placed[placed_n++] = label_at(p, best);
  }
}

}  // namespace labelfit
