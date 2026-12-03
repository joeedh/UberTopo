#pragma once

/* The pathological UV cases (plan 2026-12-02-uv-generation §7, W5): a
 * registry of generators, one per case of §7.2's catalogue.
 *
 * A case (CaseDef) has:
 *  - an id from §7.2 ("G1", "T4", ...), its group and a short title;
 *  - up to kMaxParams named parameters and a sweep: the parameter points the
 *    suite runs. A point marked heavy runs only in the long sweep;
 *  - the coordinate types it is meant for (a point may narrow them), whether
 *    Blender's comparison applies (P4), and a status: Built, Partial (the
 *    mesh is built, but what the case exercises needs a later work item) or
 *    Deferred (nothing is built; the note says why);
 *  - a generator. It fills a CaseOut: the UvTestMesh (layouts, seams, pins
 *    and input UVs included) and what the build must show (CaseOut's
 *    expectations, below).
 *
 * Generators are deterministic (P1): the mesh's bytes depend only on the
 * point and the seed, on every platform. Random variants draw from
 * SplitMix64 (tests/support/splitmix64.h); angles go through detmath; no
 * std transcendental reaches a position. mesh_hash() is the check.
 *
 * Expectations (CaseOut), which the W5 test checks in every coordinate type
 * the point applies to:
 *  - the builder accepts the mesh (§7.1: every case builds; the builder is
 *    all or nothing, §4.2);
 *  - the faces with no T(f) are exactly `notess`, each with its TessStatus;
 *    every other face is Ok (a UvTestMesh has no curves or surfaces, so
 *    Curved and Surfaced can't occur);
 *  - per ChartExpect: a ChartSet of one layout in one mode has the stated
 *    chart count, excluded faces, forced seams, UV issues, and the class,
 *    chi, b, g and pin counts of the anchored charts (a chart is named by
 *    one polygon in it, since face rows follow sorted IDs, not polygon
 *    order: docs/debugging.md);
 *  - `nondelaunay`: the interior T(f) edges that fail the 3-D Delaunay test
 *    (cot a + cot b < 0, P3), counted over the Ok faces.
 *  A field left at -1 is not checked.
 *
 * Phase 2's expectation classes (§8.2) go in expect.h keyed by case id
 * (§8.3), so this registry carries the metadata W8 reads, not the classes. */

#include <cstdint>
#include <span>
#include <string_view>

#include "../../support/uv_mesh.h"
#include "litestl/util/string.h"
#include "litestl/util/vector.h"
#include "ubertopo/geom/coord.h"
#include "ubertopo/topo/face_tess.h"
#include "ubertopo/uv/chart/chart_set.h"

namespace ubertopo::test::uvcases {

enum class Group : uint8_t {
  G, /* thin and nearly degenerate geometry */
  N, /* numeric range */
  T, /* topology and orientation */
  F, /* faces and tessellation */
  S, /* shapes that flatten without distortion */
  D, /* shapes with unavoidable distortion */
  P, /* pins and input UVs */
  C, /* charting, seams and editing */
  K, /* packing */
  Z, /* size and speed */
};
const char *group_name(Group g);

/** Coordinate types, as bits. */
enum class Coord : uint8_t { Double = 0, Float = 1, Lattice = 2 };
inline constexpr uint8_t kDouble = 1, kFloat = 2, kLattice = 4;
inline constexpr uint8_t kAllCoords = kDouble | kFloat | kLattice;
inline constexpr uint8_t coord_bit(Coord c)
{
  return uint8_t(1u << uint8_t(c));
}
const char *coord_name(Coord c);

enum class Status : uint8_t {
  Built,    /* the case is generated as §7.2 states it */
  Partial,  /* the mesh is generated; what the case exercises needs a later work item */
  Deferred, /* nothing is generated (see the note) */
};
const char *status_name(Status s);

/** Whether Blender's comparison runs on the case (P4). */
enum class Blender : uint8_t { Applies, NotApplicable };

inline constexpr int kMaxParams = 3;

/** One point of a case's sweep: values in the order of CaseDef::params. */
struct Point {
  double v[kMaxParams] = {0.0, 0.0, 0.0};
  bool heavy = false; /* only in the long sweep (ctest label long) */
};

/** A chart that must exist, named by a polygon in it. -1 pin counts are not
 * checked. */
struct ChartTopo {
  uint32_t poly = 0;
  uv::ChartClass cls = uv::ChartClass::Disk;
  int32_t chi = 1;
  uint32_t b = 1;
  int32_t g = 0;
  int32_t pins_hard = -1, pins_soft = -1, pins_ignored = -1;
};

struct ExcludeExpect {
  uint32_t poly = 0;
  uv::ExcludeCode code = uv::ExcludeCode::Virtual;
};

/** What a ChartSet of one layout must show. The excluded faces are checked
 * exactly: `excluded` plus every polygon of CaseOut::notess (as NoTess, with
 * its reason). */
struct ChartExpect {
  uint32_t layout = 0; /* index into the mesh's layouts */
  uv::ChartOptions opt;
  int32_t charts = -1;       /* chart count */
  int32_t forced_seams = -1; /* ChartSet::forced_seams.size() */
  int32_t uv_issues = -1;    /* ChartSet::uv_issues.size() (Islands mode) */
  litestl::util::Vector<ChartTopo> topo;
  litestl::util::Vector<ExcludeExpect> excluded;
  /* if set, every chart not named in `topo` has this class, chi, b and g
   * (its poly is ignored) */
  bool every_set = false;
  ChartTopo every;
};

struct NoTessFace {
  uint32_t poly = 0;
  topo::TessStatus reason = topo::TessStatus::NotProjectable;
};

/** A generated case: the mesh and what building it must show. */
struct CaseOut {
  UvTestMesh mesh;
  /** The coordinate types this point applies to: the case's, narrowed by
   * the generator where a parameter puts a type out of reach (a feature
   * below the lattice quantum, a translation float can't hold). */
  uint8_t coords = kAllCoords;
  /** The frame for Lattice builds. Double and float build in the default
   * frame (origin 0), so their positions are the mesh's world positions. */
  geom::TileFrame lattice_frame;
  Blender blender = Blender::Applies;
  const char *blender_note = nullptr;
  const char *note = nullptr; /* a per-point remark, for reports */

  /* ---- expectations ---- */
  bool builds = true; /* §7.1: every case builds */
  litestl::util::Vector<NoTessFace> notess;
  litestl::util::Vector<ChartExpect> charts;
  int32_t nondelaunay = -1;

  geom::TileFrame frame(Coord c) const
  {
    return c == Coord::Lattice ? lattice_frame : geom::TileFrame{};
  }
};

using GenFn = void (*)(const Point &p, uint64_t seed, CaseOut &out);

struct CaseDef {
  const char *id = nullptr;
  Group group = Group::G;
  const char *title = nullptr;
  const char *params[kMaxParams] = {nullptr, nullptr, nullptr}; /* names; nullptr: unused */
  std::span<const Point> sweep;
  uint8_t coords = kDouble; /* the types the case is meant for (§7.1: every case builds in double) */
  Blender blender = Blender::Applies;
  const char *blender_note = nullptr;
  Status status = Status::Built;
  const char *status_note = nullptr;
  bool seeded = false; /* random: the sweep runs with several seeds */
  GenFn gen = nullptr;

  uint32_t param_count() const
  {
    uint32_t n = 0;
    while (n < kMaxParams && params[n]) {
      n++;
    }
    return n;
  }
};

/** Every case, in catalogue order (G, N, T, F, S, D, P, C, K, Z). */
std::span<const CaseDef> all_cases();
/** The case with id @p id, or nullptr. */
const CaseDef *find_case(std::string_view id);

/** The seeds a seeded case runs with; an unseeded case runs once, seed 0. */
inline constexpr uint64_t kSeeds[] = {1, 2};

enum class Sweep : uint8_t {
  Default, /* the points not marked heavy */
  Heavy,   /* only the heavy points */
  All,
};

/** One run of a case: a point and a seed. */
struct CaseRun {
  const CaseDef *def = nullptr;
  uint32_t point = 0;
  uint64_t seed = 0;
};

/** Every (case, point, seed) of @p sweep, in catalogue order. Deferred
 * cases have no runs. */
litestl::util::Vector<CaseRun> enumerate(Sweep sweep);

/** Generates @p run into @p out (cleared first). False for a Deferred case. */
bool generate(const CaseRun &run, CaseOut &out);

/** "G1 h=1e-06 seed=1": the case id, its parameters and the seed (if seeded). */
litestl::util::string label(const CaseRun &run);

/** The mesh's bytes, in a fixed layout (positions as bits, little-endian), and
 * their FNV-1a 64 hash. Equal hashes on every platform are P1's check. */
void mesh_bytes(const UvTestMesh &m, litestl::util::Vector<uint8_t> &out);
uint64_t mesh_hash(const UvTestMesh &m);

/* the group tables (cases_*.cc) */
std::span<const CaseDef> cases_g();
std::span<const CaseDef> cases_n();
std::span<const CaseDef> cases_t();
std::span<const CaseDef> cases_f();
std::span<const CaseDef> cases_s();
std::span<const CaseDef> cases_d();
std::span<const CaseDef> cases_p();
std::span<const CaseDef> cases_c();
std::span<const CaseDef> cases_k();
std::span<const CaseDef> cases_z();

} // namespace ubertopo::test::uvcases
