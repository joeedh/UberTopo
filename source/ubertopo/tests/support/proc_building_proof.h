#pragma once

/* The two proof graphs of plan 5 (docs/plans/2026-12-24-simple-building/proof.md): an L-shaped building that is turned
 * by about 19 degrees, and a house with a pitched roof. Their texts are data/proc/building.* and data/proc/house.*.
 * Here are the table of ops, the numbers of the sockets, and functions that read a finished building, for the test
 * that makes the graphs in coredcc and for those that run the texts without. The table has no op of the tests. */

#include "proc_collections.h"
#include "proc_data.h"

#include "ubertopo/proc/nodes/assembly.h"
#include "ubertopo/proc/nodes/collection_ops.h"
#include "ubertopo/proc/nodes/column_choice.h"
#include "ubertopo/proc/nodes/compare.h"
#include "ubertopo/proc/nodes/layout.h"
#include "ubertopo/proc/nodes/placement.h"
#include "ubertopo/proc/number_ops.h"
#include "ubertopo/shape/body.h"
#include "ubertopo/shape/path.h"
#include "ubertopo/shape/profile.h"
#include "ubertopo/shape/realize.h"
#include "ubertopo/shape/shape.h"
#include "ubertopo/shape/sweep_ops.h"
#include "ubertopo/shape/units.h"
#include "ubertopo/shape/wire.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>

namespace ubertopo::test {

using shape::Body;

/** What a host has that takes all ops of buildings, barriers and power lines. */
inline OpTable make_product_table()
{
  OpTable t;
  string why;
  const bool good = add_number_ops(t, why) && add_compare_op(t, why) && add_collection_ops(t, why) &&
                    add_frame_ops(t, why) && add_prototype_ops(t, why) && add_placement_ops(t, why) &&
                    add_logic(t, why) && add_select(t, why) && add_column_text(t, why) && add_layout_grid(t, why) &&
                    shape::add_profile_ops(t, why) && shape::add_shape_ops(t, why) &&
                    shape::add_path_ops(t, why) && shape::add_sweep_ops(t, why) && shape::add_wire_ops(t, why) &&
                    add_assembly_ops(t, why) && shape::add_realize_ops(t, why);
  if (!good) {
    fprintf(stderr, "%s\n", why.c_str());
    UT_CHECK(false);
  }
  return t;
}
inline const OpTable &product_table()
{
  static const OpTable table = make_product_table();
  return table;
}

/** The inputs of the group `building`, by their ids. */
enum BuildingInput {
  kOutline = 1,
  kStoreys,
  kGroundHeight,
  kStoreyHeight,
  kParapet,
  kDoorCorner,
  /** Where the middle of the door is, as a part of the wall's length. */
  kDoorAt,
  kDoorWidth,
  kDoorHeight,
  kWindowSpacing,
  kWindowMargin,
  kWindowWidth,
  kWindowHeight,
  kWindowSill,
  /** How often there is a tall window for each other one. */
  kTallShare,
  kTallHeight,
  kTallSill,
  kSeed,
  kReveal,
  /** The number of the storey whose windows have no panes, or -1. */
  kOpenStorey,
  kWallMaterial,
  kWallThickness,
  kFloorThickness,
  /** 0: the block, 1: with its openings. */
  kDetail,
};
/** The inputs of the group `house`. */
enum HouseInput {
  kPlace = 1,
  kWidth,
  kDepth,
  kHouseStoreys,
  kHouseStoreyHeight,
  kRoofKind,
  kPitch,
  kHouseSpacing,
  kHouseWallMaterial,
  kHouseRoofMaterial,
  kHouseThickness,
  /** 0: the block, 1: with its roof, 2: with the openings too. */
  kHouseDetail,
};
/** The outputs of both groups and of both roots: a placement, and the number of bent faces. */
enum ProofOutput { kItems, kBent };
/** The root of both graphs has the group as its node 101. The group is d1 in the texts, and the root d2. */
constexpr int64_t kGroupNode = 101;

/** The storeys of the building, as the file has them. */
constexpr double kGround = 3.5, kOther = 3, kParapetHeight = 0.9;

/* ---- Finished buildings ---- */

/** The only placement of a run. */
inline Placements placed_building(const RunResult &r)
{
  Placements out;
  string why;
  const auto &items = static_cast<const Collection &>(*r.outputs[kItems].object());
  if (!read_placements(items, "items", PlacementRows::Instances, out, why) || out.size() != 1) {
    fprintf(stderr, "%s\n", why.c_str());
    UT_CHECK(false);
    exit(1);
  }
  return out;
}
inline const Datum &body_datum(const RunResult &r)
{
  return placed_building(r).prototype(0).content();
}
inline const Body &body_of(const RunResult &r)
{
  return static_cast<const Body &>(*body_datum(r).object());
}
inline std::string hash_text(const Hash128 &hash)
{
  string out;
  append_hash(out, hash);
  return out.c_str();
}
/** The text of building.expected.txt and house.expected.txt. */
inline std::string proof_hashes(const RunResult &r)
{
  return "items " + hash_text(r.outputs[kItems].content_hash()) + "\nbody " + hash_text(body_datum(r).content_hash()) +
         "\n";
}

using Point3 = std::array<int64_t, 3>; /* in steps */
struct BodyFace {
  std::string name, material;
  double thickness = 0;
  PersistentId draw_key;
  /** The spaces that the face says are in front and behind. The null id is the outside. */
  PersistentId space[2];
  /** The ids of the regions that are there. */
  PersistentId region[2];
  std::vector<std::vector<Point3>> loops;

  bool same(const BodyFace &b) const
  {
    return same_but_spaces(b) && same_spaces(b);
  }
  bool same_spaces(const BodyFace &b) const
  {
    return space[0] == b.space[0] && space[1] == b.space[1] && region[0] == b.region[0] && region[1] == b.region[1];
  }
  /** Spaces and regions have ids too, so that they differ if the group is used twice. */
  bool same_but_spaces(const BodyFace &b) const
  {
    return name == b.name && material == b.material && thickness == b.thickness && draw_key == b.draw_key &&
           loops == b.loops;
  }
  int64_t low() const
  {
    int64_t z = loops[0][0][2];
    for (const Point3 &p : loops[0]) {
      z = std::min(z, p[2]);
    }
    return z;
  }
  int64_t high() const
  {
    int64_t z = loops[0][0][2];
    for (const Point3 &p : loops[0]) {
      z = std::max(z, p[2]);
    }
    return z;
  }
};
using BodyFaces = std::map<PersistentId, BodyFace>;

/** Every face of a complex by its id, with the names from @p names. A loop starts at its lowest point. */
inline BodyFaces faces_of(const topo::Complex<geom::Lattice> &k, const Body &names)
{
  const auto *name = topo::attr::find<shape::FaceClassName>(k.faces.group());
  const auto *material = topo::attr::find<shape::FaceMaterialName>(k.faces.group());
  const auto *thickness = topo::attr::find<shape::FaceThickness>(k.faces.group());
  const auto *draw_key = topo::attr::find<shape::FaceDrawKey>(k.faces.group());
  UT_CHECK(name && material && thickness && draw_key);
  BodyFaces out;
  k.faces.for_each_live([&](uint32_t i) {
    const topo::FaceRef f(i);
    BodyFace face;
    face.name = names.classes[(*name)[i]].c_str();
    face.material = names.materials[(*material)[i]].c_str();
    face.thickness = (*thickness)[i];
    face.draw_key = (*draw_key)[i];
    for (int s = 0; s < 2; s++) {
      face.space[s] = k.side_hint(f, s);
      face.region[s] = k.regions.get<".id">()[k.region(f, s).i];
    }
    k.for_each_loop(f, [&](topo::LoopRef l) {
      std::vector<Point3> loop;
      k.for_each_coedge(l, [&](topo::CoedgeRef c) {
        const auto p = k.pos(k.end_vert(c));
        loop.push_back({int64_t(p[0].raw), int64_t(p[1].raw), int64_t(p[2].raw)});
      });
      std::rotate(loop.begin(), std::min_element(loop.begin(), loop.end()), loop.end());
      face.loops.push_back(std::move(loop));
    });
    out.emplace(k.face_id(f), std::move(face));
  });
  UT_CHECK(out.size() == k.faces.live_count());
  return out;
}
inline BodyFaces faces_of(const RunResult &r)
{
  const Body &body = body_of(r);
  return faces_of(body.k, body);
}
/** How many faces each class has: `3 floor 1 roof 18 wall`. */
inline std::string classes_text(const BodyFaces &faces)
{
  std::map<std::string, int> counts;
  for (const auto &[id, face] : faces) {
    counts[face.name]++;
  }
  std::string out;
  for (const auto &[name, count] : counts) {
    out += (out.empty() ? "" : " ") + std::to_string(count) + " " + name;
  }
  return out;
}

/** The finished building where it stands, in dump_shape()'s format (shape_dump.h). `number` is always 0, because a body
 * doesn't have the storeys' numbers. */
inline std::string placed_json(const RunResult &r)
{
  const Placements items = placed_building(r);
  const FrameMatrix matrix = items.matrix(0);
  string points, faces;
  std::map<Point3, int> number;
  for (const auto &[id, face] : faces_of(r)) {
    append(faces, faces.size() > 0 ? ",\n{\"loops\": [" : "\n{\"loops\": [");
    for (size_t l = 0; l < face.loops.size(); l++) {
      append(faces, l > 0 ? ", [" : "[");
      for (size_t i = 0; i < face.loops[l].size(); i++) {
        const Point3 &p = face.loops[l][i];
        const auto [at, is_new] = number.emplace(p, int(number.size()));
        append(faces, i > 0 ? ", " : "");
        append_int(faces, at->second);
        if (!is_new) {
          continue;
        }
        const double own[3] = {double(p[0]) * shape::kStep, double(p[1]) * shape::kStep, double(p[2]) * shape::kStep};
        double world[3];
        matrix.point(own, world);
        append(points, at->second > 0 ? ",\n[" : "\n[");
        for (int c = 0; c < 3; c++) {
          append(points, c > 0 ? ", " : "");
          append_float(points, world[c]);
        }
        append(points, "]");
      }
      append(faces, "]");
    }
    append(faces, "], \"class\": ");
    append_quoted(faces, face.name);
    append(faces, ", \"material\": ");
    append_quoted(faces, face.material);
    append(faces, ", \"number\": 0}");
  }
  return std::string("{\"points\": [") + points.c_str() + "],\n\"faces\": [" + faces.c_str() + "]}\n";
}

} // namespace ubertopo::test
