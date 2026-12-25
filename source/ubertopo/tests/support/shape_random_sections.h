#pragma once

/* Random sections, for the tests that sweep thousands of them. */

#include "shape_random.h"
#include "shape_sweeps.h"

namespace ubertopo::test {

/** A coping with a flat, sloped, one-sided or undercut form, a wall, a sheet, or a road's cross-section. */
inline SectionPoints random_section(ShapeRandom &r, bool &closed, std::string &kind)
{
  closed = true;
  const double w = r.in(0.05, 0.3), h = r.in(0.5, 4), over = r.in(0.02, 0.4), t = r.in(0.02, 0.3), up = r.in(0.01, 0.2);
  switch (r.below(9)) {
  case 0:
    kind = "wall";
    return block(2 * w, h);
  case 1:
    kind = "sheet";
    closed = false;
    return {{"a", r.in(-0.5, 0.5), 0}, {"b", r.in(-0.5, 0.5), h}};
  case 2:
    kind = "flat coping";
    return {{"a", w, 0},         {"b", w, h},  {"c", w + over, h}, {"d", w + over, h + t}, {"e", -w - over, h + t},
            {"f", -w - over, h}, {"g", -w, h}, {"h", -w, 0}};
  case 3:
    kind = "sloped coping";
    return {{"a", w, 0},          {"b", w, h},
            {"c", w + over, h},   {"d", w + over, h + t},
            {"r", 0, h + t + up}, {"e", -w - over, h + t},
            {"f", -w - over, h},  {"g", -w, h},
            {"h", -w, 0}};
  case 4:
    kind = "one-sided coping";
    return {{"a", w, 0}, {"b", w, h}, {"c", w + over, h}, {"d", w + over, h + t}, {"e", -w, h + t + up}, {"h", -w, 0}};
  case 5:
    kind = "undercut coping";
    return {{"a", w, 0},          {"b", w + over, up}, {"c", w + over, up + t}, {"d", -w - over, up + t},
            {"e", -w - over, up}, {"f", -w, 0}};
  case 6: {
    /* a sheet with folds, open or closed below */
    kind = "folded sheet";
    closed = false;
    SectionPoints out;
    const int count = 3 + r.below(6);
    double y = 0;
    for (int i = 0; i < count; i++) {
      out.push_back({"c" + std::to_string(i), r.in(-0.4, 0.4), y});
      y += r.in(0.02, 0.4);
    }
    return out;
  }
  case 7: {
    /* a road or a gutter: wide and thin */
    kind = "wide and thin";
    const double wide = r.in(1, 4);
    return {{"a", wide, 0},  {"b", wide, t},  {"c", 0, t + up},
            {"d", -wide, t}, {"e", -wide, 0}, {"f", 0, up * r.in(-1, 0.9)}};
  }
  default: {
    /* a star around a point */
    kind = "star";
    SectionPoints out;
    const int count = 3 + r.below(8);
    for (int i = 0; i < count; i++) {
      const double angle = (i + r.in(0, 0.8)) * (6.283185307179586 / count), radius = r.in(0.05, 0.6);
      out.push_back({"c" + std::to_string(i), radius * std::cos(angle), 1 + radius * std::sin(angle)});
    }
    return out;
  }
  }
}

} // namespace ubertopo::test
