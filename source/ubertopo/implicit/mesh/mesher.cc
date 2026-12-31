#include "ubertopo/implicit/mesh/mesher.h"

#include <algorithm>
#include <cmath>

#include "ubertopo/implicit/mesh/contour.h"
#include "ubertopo/implicit/mesh/cycles.h"

namespace ubertopo::implicit {

/* Steps of the grid of a body, 2^-13 m */
static constexpr double kStepsInMeter = 8192;
static constexpr double kLeastCell = 6;
static constexpr double kMostCell = 0x1p16;
static constexpr double kMostCoordinate = 0x1p26;

/* The mesh counts corners with 32 bits. */
static constexpr int64_t kMostTriangles = 500'000'000;

const char *MeshFault::message() const
{
  switch (kind) {
    case Kind::none:
      return "";
    case Kind::empty_space:
      return "the space of the model is empty or isn't finite";
    case Kind::cell_too_small:
      return "the cells are smaller than 6 steps of the grid of a body (0.7 mm)";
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
      return "there is no surface in the space of the model";
    case Kind::not_a_number:
      return "the formula gives no number at a point in the space of the model";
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
  /* A little less is allowed, since 6 steps in another unit can be rounded down. */
  if (!(options.cell * steps >= kLeastCell * (1 - 1e-12))) {
    return Kind::cell_too_small;
  }
  if (options.cell * steps > kMostCell) {
    return Kind::cell_too_large;
  }
  /* A vertex can lie outside the space, but not by more than a cell. */
  if ((furthest + options.cell) * steps > kMostCoordinate) {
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

bool make_contour(const Model &model, const MeshOptions &options, ContourMesh &mesh, MeshReport &report,
                  MeshFault &fault)
{
  mesh = {};
  report = {};
  fault = {check(options)};
  if (fault) {
    return false;
  }
  const auto &lo = options.lo, &hi = options.hi;
  MeshInput input{model, {{lo[0], lo[1], lo[2]}, {hi[0], hi[1], hi[2]}}, {}, std::max(options.threads, 1)};
  if (!make_grid(lo, hi, options.cell, input.grid)) {
    fault.kind = MeshFault::Kind::grid_too_large;
    return false;
  }
  Crossings crossings;
  if (!find_crossings(input, std::min(options.most_triangles, kMostTriangles), crossings, fault)) {
    return false;
  }
  report.cut_off_at_box = crossings.cut_off_at_box;

  const BlockMap map(crossings.blocks);
  join_faces(crossings.blocks, map);
  const size_t vertices = size_t(number_vertices(crossings.blocks)), triangles = 2 * crossings.all.size();
  set_size(mesh.vertices, vertices);
  set_size(mesh.vertex_keys, vertices);
  set_size(mesh.corners, 3 * triangles);
  set_size(mesh.face_keys, triangles);
  set_size(mesh.owner, triangles);
  std::fill_n(mesh.owner.data(), triangles, -1);
  place_vertices(input, crossings, map, mesh);
  make_triangles(input, crossings, map, mesh);
  return true;
}

} // namespace ubertopo::implicit
