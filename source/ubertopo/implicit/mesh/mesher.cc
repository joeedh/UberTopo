#include "ubertopo/implicit/mesh/mesher.h"

#include <algorithm>
#include <cmath>

#include "ubertopo/implicit/mesh/clean.h"
#include "ubertopo/implicit/mesh/contour.h"
#include "ubertopo/implicit/mesh/cycles.h"
#include "ubertopo/implicit/mesh/small_places.h"

namespace ubertopo::implicit {

/* Steps of the grid of a body, 2^-13 m */
static constexpr double kStepsInMeter = 8192;
static constexpr double kLeastCell = 6;
static constexpr double kMostCell = 0x1p16;
static constexpr double kMostCoordinate = 0x1p26;

/* The mesh counts corners with 32 bits. */
static constexpr int64_t kMostTriangles = 500'000'000;
static constexpr int kMostThreads = 256;

const char *MeshFault::message() const
{
  switch (kind) {
    case Kind::none:
      return "";
    case Kind::empty_space:
      return "the space of the model is empty or isn't finite";
    case Kind::cell_too_small:
      return "the cells are smaller than 6 steps of the grid of a body (0.733 mm)";
    case Kind::cell_too_large:
      return "the cells are larger than 8 m";
    case Kind::too_far:
      return "the space of the model reaches further than 8192 m from the origin";
    case Kind::grid_too_large:
      return "there are too many cells for the space of the model";
    case Kind::too_many_blocks:
      return "the formula has no useful bounds, so nearly all of its space would have to be searched";
    case Kind::too_many_triangles:
      return "the mesh would have too many triangles; use larger cells";
    case Kind::nothing_there:
      return count ? "there is no surface in the space of the model, but something smaller than a cell may be there; try "
                     "smaller cells" :
                     "there is no surface in the space of the model";
    case Kind::not_a_number:
      return "the formula gives no number at a point in the space of the model";
    case Kind::cant_be_repaired:
      return "the surface is so thin, or so close to itself, that it crosses itself on the grid of a body; try cells of "
             "another size, or make that part thicker";
    case Kind::solid_in_solid:
      return "a solid lies directly inside another one; try cells of another size";
    case Kind::hollow_in_hollow:
      return "a hollow lies directly inside another one; try cells of another size";
    case Kind::hollow_in_nothing:
      return "a hollow lies outside of all solids; try cells of another size";
    case Kind::nothing_left:
      return "the model is so small or thin that nothing is left of it on the grid of a body";
  }
  return "";
}

static MeshFault::Kind check(const MeshOptions &options)
{
  using Kind = MeshFault::Kind;
  double furthest = 0;
  for (int i = 0; i < 3; i++) {
    if (!(options.lo[i] < options.hi[i]) || !std::isfinite(options.hi[i] - options.lo[i])) {
      return Kind::empty_space;
    }
    furthest = std::max({furthest, std::fabs(options.lo[i]), std::fabs(options.hi[i])});
  }
  const double steps = options.meters_per_unit * kStepsInMeter;
  if (!(options.cell > 0 && options.meters_per_unit > 0)) {
    return Kind::cell_too_small;
  }
  /* A little less is allowed, since 6 steps in another unit can be rounded down. */
  if (!(options.cell * steps >= kLeastCell * (1 - 1e-12))) {
    return Kind::cell_too_small;
  }
  if (options.cell * steps > kMostCell) {
    return Kind::cell_too_large;
  }
  /* A vertex can lie outside the space, but not by more than two cells: its cell, and one more. */
  if ((furthest + 2 * options.cell) * steps > kMostCoordinate) {
    return Kind::too_far;
  }
  return Kind::none;
}

/** Without the reserve that Vector leaves for more. */
template <typename T> static void set_size(util::Vector<T> &v, size_t size)
{
  v.reserve_exact(size);
  v.template resize<false>(size);
}

static int64_t most_triangles(const MeshOptions &options)
{
  return std::clamp(options.most_triangles, int64_t(2), kMostTriangles);
}

/** What the options say, for the parts of the mesher. False if they can't be used. */
static bool make_input(const MeshOptions &options, MeshInput &input, MeshFault &fault)
{
  fault = {check(options)};
  if (!fault && !make_grid(options.lo, options.hi, options.cell, input.grid)) {
    fault.kind = MeshFault::Kind::grid_too_large;
  }
  std::copy_n(options.lo, 3, input.space.lo);
  std::copy_n(options.hi, 3, input.space.hi);
  input.threads = std::clamp(options.threads, 1, kMostThreads);
  input.missing_is_outside = options.missing_is_outside;
  return !fault;
}

/** Steps 3 and 4. */
static void make_mesh_of(const MeshInput &input, Crossings &crossings, ContourMesh &mesh, ContourMesh &safe)
{
  const BlockMap map(crossings.blocks);
  join_faces(crossings.blocks, map);
  const size_t vertices = size_t(number_vertices(crossings.blocks)), triangles = 2 * crossings.all.size();
  set_size(mesh.vertices, vertices);
  set_size(safe.vertices, vertices);
  set_size(mesh.vertex_keys, vertices);
  set_size(mesh.corners, 3 * triangles);
  set_size(safe.corners, 3 * triangles);
  set_size(mesh.face_keys, triangles);
  set_size(mesh.owner, triangles);
  std::fill_n(mesh.owner.data(), triangles, -1);
  place_vertices(input, crossings, map, mesh, safe);
  make_triangles(input, crossings, map, mesh, safe);
}

bool make_contour(const Model &model, const MeshOptions &options, ContourMesh &mesh, ContourMesh &safe,
                  MeshReport &report, MeshFault &fault)
{
  mesh = {};
  safe = {};
  report = {};
  MeshInput input{model};
  Crossings crossings;
  if (!make_input(options, input, fault) ||
      !find_crossings(input, most_triangles(options), crossings, fault))
  {
    return false;
  }
  report.cut_off_at_box = crossings.cut_off_at_box;
  make_mesh_of(input, crossings, mesh, safe);
  return true;
}

static MeshFault::Kind kind_of(CleanFault::Kind kind)
{
  switch (kind) {
    case CleanFault::Kind::Meeting:
      return MeshFault::Kind::cant_be_repaired;
    case CleanFault::Kind::SolidInSolid:
      return MeshFault::Kind::solid_in_solid;
    case CleanFault::Kind::HollowInHollow:
      return MeshFault::Kind::hollow_in_hollow;
    case CleanFault::Kind::HollowInNothing:
      break;
  }
  return MeshFault::Kind::hollow_in_nothing;
}

/** Steps 1 to 4, 7 and 8. @p beside_missing gets the keys of the triangles beside places without a number, sorted. */
static bool make_contour_and_search(const MeshInput &input, const MeshOptions &options, ContourMesh &mesh,
                                    ContourMesh &safe, MeshReport &report, MeshFault &fault,
                                    util::Vector<uint64_t> &beside_missing)
{
  Crossings crossings;
  const bool found = find_crossings(input, most_triangles(options), crossings, fault);
  if (options.find_small && (found || fault.kind == MeshFault::Kind::nothing_there)) {
    find_small_places(input, crossings, most_small_cells(crossings), report.small_places);
  }
  if (!found) {
    if (fault.kind == MeshFault::Kind::nothing_there && report.small_places.count) {
      const SmallPlaces::Place &place = report.small_places.largest[0];
      for (int a = 0; a < 3; a++) {
        fault.at[a] = (place.lo[a] + place.hi[a]) / 2;
      }
      fault.count = report.small_places.count;
    }
    return false;
  }
  report.cut_off_at_box = crossings.cut_off_at_box;
  make_mesh_of(input, crossings, mesh, safe);
  for (size_t i = 0; i < size_t(crossings.all.size()); i++) {
    if (crossings.all[i].beside_missing) {
      beside_missing.append(mesh.face_keys[2 * i]);
      beside_missing.append(mesh.face_keys[2 * i + 1]);
    }
  }
  std::sort(beside_missing.begin(), beside_missing.end());
  report.unclear_owner = !find_triangle_owners(input, crossings, mesh.owner, report.unclear_at);
  return true;
}

bool make_mesh(const Model &model, const MeshOptions &options, TriangleMesh &mesh, Pieces &pieces, MeshReport &report,
               MeshFault &fault, util::Vector<uint8_t> *faulty)
{
  mesh = {};
  pieces = {};
  report = {};
  if (faulty) {
    faulty->clear();
  }
  MeshInput input{model};
  if (!make_input(options, input, fault)) {
    return false;
  }
  const double steps = options.meters_per_unit * kStepsInMeter, cell = options.cell * steps;
  const auto fail = [&](MeshFault::Kind kind, const double (&at_step)[3], int64_t count) {
    fault.kind = kind;
    for (int a = 0; a < 3; a++) {
      fault.at[a] = at_step[a] / steps;
    }
    fault.count = count;
    if (!faulty) {
      mesh = {};
      pieces = {};
    }
    return false;
  };
  TriangleMesh safe;
  util::Vector<uint64_t> beside_missing;
  {
    ContourMesh contour, safe_contour;
    if (!make_contour_and_search(input, options, contour, safe_contour, report, fault, beside_missing)) {
      return false;
    }
    const double(&origin)[3] = input.grid.origin;
    const CellGrid grid = {{origin[0] * steps, origin[1] * steps, origin[2] * steps}, cell};
    if (!round_to_grid(contour, grid, mesh) || !round_to_grid(safe_contour, grid, safe)) {
      fault.kind = MeshFault::Kind::too_far;
      mesh = {};
      return false;
    }
    /* Which pieces are solid is decided before the rounding, because that can turn a small one inside out. Vertices
     * outside their cells can do so too. */
    find_pieces(safe_contour, pieces);
  }
  const GridPoint first = mesh.vertices[0];
  CleanReport cleaned;
  CleanFault left;
  const bool clean = clean_mesh(mesh, safe, cell, pieces, cleaned, left, faulty);
  if (faulty) {
    faulty->resize(mesh.triangle_count());
    for (size_t t = 0; t < mesh.triangle_count(); t++) {
      const bool missing = std::binary_search(beside_missing.begin(), beside_missing.end(), mesh.face_keys[t]);
      (*faulty)[t] = missing || (!clean && (*faulty)[t]);
    }
  }
  if (!clean) {
    return fail(kind_of(left.kind), left.at, left.count);
  }
  report.repairs = cleaned.repair.moved + cleaned.repair.joined;
  report.dropped_pieces = cleaned.flat_or_inverted + cleaned.nested_wrongly;
  for (int a = 0; a < 3; a++) {
    report.widest_dropped.lo[a] = cleaned.widest.lo[a] / steps;
    report.widest_dropped.hi[a] = cleaned.widest.hi[a] / steps;
  }
  if (!mesh.triangle_count()) {
    return fail(MeshFault::Kind::nothing_left, {double(first[0].raw), double(first[1].raw), double(first[2].raw)}, 0);
  }
  return true;
}

} // namespace ubertopo::implicit
