#pragma once

/* A graph for the tests of generated objects that has one body at several places. */

#include "proc_barriers_proof.h"

namespace {

/* Places a courtyard (with a hole in its floor and roof) three times: unchanged, turned about two axes, and
 * mirrored. */
inline Recipe courtyard_recipe()
{
  Recipe r("yard");
  RecipeDef &d = r.def("yard");
  Steps s{d};
  std::vector<Entry> corners;
  for (const auto &[name, x, y, ring] : {std::tuple("a", 0.0, 0.0, 0),
                                         {"b", 16.0, 0.0, 0},
                                         {"c", 16.0, 12.0, 0},
                                         {"d", 0.0, 12.0, 0},
                                         {"p", 5.0, 4.0, 1},
                                         {"q", 5.0, 8.0, 1},
                                         {"r", 11.0, 8.0, 1},
                                         {"s", 11.0, 4.0, 1}}) {
    corners.push_back({{"key", lit(name)}, {"x", lit(x)}, {"y", lit(y)}, {"ring", lit(ring)}});
  }
  const Arg profile = s.add("profile.make", "profile", {}, {entry_list(d, 0, "corner", "corners", corners).rest});
  const Arg court = part(s, solid(s, upright(s, profile, lit(0.0), 3.0, "wall", false)), 0, {});
  const auto put = [&](const Arg &at, const Arg &x, const Arg &z, bool mirrored) {
    const Arg frame = s.add("frame.make", "frame", {{"at", at}, {"x", x}, {"z", z}});
    return s.add("place.set", "items", {{"prototype", court}, {"frame", frame}, {"mirrored", lit(mirrored)}});
  };
  give(d, "plain", "coll", put(lit(0.0, 0.0, 0.0), kAlong, kUp, false));
  give(d, "turned", "coll", put(lit(30.0, -4.0, 2.0), lit(0.6, 0.8, 0.0), lit(-0.48, 0.36, 0.8), false));
  give(d, "mirrored", "coll", put(lit(-5.0, 9.0, -1.0), lit(0.28, -0.96, 0.0), kUp, true));
  return r;
}

} // namespace
