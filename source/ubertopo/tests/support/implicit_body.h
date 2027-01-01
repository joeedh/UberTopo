#pragma once

/** \file
 * Bodies of implicit surfaces for the tests: small formulas, and what a finished body holds. */

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "ubertopo/implicit/eval/formula.h"
#include "ubertopo/shape/implicit/implicit_body.h"
#include "ubertopo/topo/io.h"

namespace implicit_test {

using litestl::util::Vector;
using ubertopo::ident::PersistentId;
using ubertopo::implicit::Formula;
using ubertopo::implicit::MeshOptions;
using ubertopo::implicit::Op;
using ubertopo::shape::Body;
using ubertopo::shape::BodyParts;

/** A ball around x, y, z. */
inline int32_t ball(Formula &f, double x, double y, double z, double r)
{
  const int32_t a = f.add(Op::sub, f.add(Op::x), f.constant(x)), b = f.add(Op::sub, f.add(Op::y), f.constant(y)),
                c = f.add(Op::sub, f.add(Op::z), f.constant(z));
  return f.add(Op::sphere, a, b, c, {&r, 1});
}

/** A box around the origin. */
inline int32_t box(Formula &f, double x, double y, double z)
{
  const double sizes[5] = {x, y, z, 0, 0};
  return f.add(Op::box, f.add(Op::x), f.add(Op::y), f.add(Op::z), sizes);
}

/** @p a without @p b. */
inline int32_t cut(Formula &f, int32_t a, int32_t b)
{
  return f.add(Op::max, a, f.add(Op::sub, f.constant(0), b));
}

/** A space of @p size around the origin on each axis. */
inline MeshOptions options_for(double size, double cell)
{
  return {{-size, -size, -size}, {size, size, size}, cell};
}

struct MadeBody {
  Body body;
  ubertopo::implicit::MeshReport report;
  ubertopo::shape::ImplicitBodyFault fault;
  bool ok = false;

  std::string message() const
  {
    return fault.mesh ? fault.mesh.message() : fault.text.c_str();
  }
};

/** Runs the full check too. */
inline void make_body(const Formula &formula, const MeshOptions &options, MadeBody &out)
{
  ubertopo::implicit::Model model;
  if (model.build(formula)) {
    fprintf(stderr, "the formula is wrong\n");
    abort();
  }
  /* As many as random_formula() uses */
  const ubertopo::shape::PartNames parts[5] = {
      {"a", "wood"}, {"b", "wood"}, {"c", "steel"}, {"d", "stone"}, {"e", "brick"}};
  const ubertopo::shape::ImplicitBodyNames names{{7, 11}, {"model", "stone"}, parts};
  out.ok = make_implicit_body(model, options, names, true, out.body, out.report, out.fault);
}

inline PersistentId content_hash(const Body &body)
{
  return ubertopo::topo::content_hash(body.k);
}

/** Collects the space information that the faces of a body record. */
struct Space {
  PersistentId id;
  bool solid = false;
  double volume = 0; /* in cubic steps; exact as long as the body is small */
  int faces = 0;
};

struct Contents {
  BodyParts parts;
  std::vector<Space> spaces; /* the largest first */
  int open_faces = 0;        /* with the outside in front */
  int bad_sides = 0;         /* with the outside behind, or two solids or two empty spaces beside each other */

  explicit Contents(const Body &body)
  {
    if (!parts_of(body, parts)) {
      fprintf(stderr, "no parts of a body\n");
      abort();
    }
    std::map<std::pair<uint64_t, uint64_t>, int> number;
    for (const auto &[id, occupancy] : parts.inside) {
      number[{id.lo, id.hi}] = int(spaces.size());
      spaces.push_back({id, occupancy == ubertopo::topo::Occupancy::Solid});
    }
    for (int f = 0; f < int(parts.faces.size()); f++) {
      double p[3][3], volume = 0;
      for (int i = 0; i < 3; i++) {
        for (int a = 0; a < 3; a++) {
          p[i][a] = double(parts.vertices[int(parts.corners[3 * f + i])].at[a].raw);
        }
      }
      for (int a = 0; a < 3; a++) {
        const int b = (a + 1) % 3, c = (a + 2) % 3;
        volume += p[0][a] * (p[1][b] * p[2][c] - p[1][c] * p[2][b]);
      }
      Space *at[2] = {};
      for (int side = 0; side < 2; side++) {
        const PersistentId id = parts.faces[f].side[side];
        if (const auto it = number.find({id.lo, id.hi}); it != number.end()) {
          at[side] = &spaces[size_t(it->second)];
          at[side]->volume += side ? volume : -volume;
          at[side]->faces++;
        }
      }
      open_faces += !at[0];
      bad_sides += !at[1] || at[1]->solid == (at[0] && at[0]->solid);
    }
    for (Space &s : spaces) {
      s.volume /= 6; /* at the end, so that the sums are exact */
    }
    std::sort(spaces.begin(), spaces.end(), [](const Space &a, const Space &b) { return a.volume > b.volume; });
  }
};

} // namespace implicit_test
