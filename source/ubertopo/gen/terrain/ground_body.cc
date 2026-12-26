/* Making the parts of a tile of ground, and finding them again. */

#include "ubertopo/gen/terrain/ground_body.h"

#include "ubertopo/curves/drape.h"
#include "ubertopo/curves/road_build.h"
#include "ubertopo/topo/curve_geom.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace ubertopo::terrain {

using litestl::attr::PoolRef;
using proc::append;
using proc::append_float;
using proc::append_int;
using proc::view;
using shape::BodyParts;
using Point = geom::Point<geom::Lattice>;

/* In steps. The first is how close the straight pieces are that stand in for the edges between blocks: 1.6 cm. */
constexpr double kSkeletonTolerance = kSteps / 64, kEdgeTolerance = kSteps / 16;

bool count_blocks(const Terrain &terrain, int64_t block, int &rows, int &columns, string &why)
{
  if (block < 1) {
    why = "a block has to be at least 1 sample distance wide";
    return false;
  }
  const int cells[2] = {terrain.cell_columns(), terrain.cell_rows()};
  for (int c = 0; c < 2; c++) {
    if (cells[c] % block != 0) {
      why = "the tile is ";
      append_int(why, cells[c]);
      append(why, c == 0 ? " sample distances wide from west to east" : " sample distances long from south to north");
      append(why, ", which isn't a whole number of blocks of ");
      append_int(why, block);
      return false;
    }
  }
  rows = int(cells[1] / block);
  columns = int(cells[0] / block);
  return true;
}

/* ---- The bottom, and the limit above ---- */

struct HeightRange {
  double least = INFINITY, most = -INFINITY;
};
/* The surface in a cell is nowhere outside this range. It is that of the corners of the cell's polynomial as a Bezier
 * patch, which it lies between. */
static HeightRange range_in_cell(const curves::Heightfield &f, int column, int row)
{
  const auto bezier = [](const double p[4], double out[4]) {
    out[0] = p[1];
    out[1] = p[1] + (p[2] - p[0]) / 6;
    out[2] = p[2] - (p[3] - p[1]) / 6;
    out[3] = p[2];
  };
  double along[4][4];
  for (int j = 0; j < 4; j++) {
    double p[4];
    for (int i = 0; i < 4; i++) {
      p[i] = f.ghost(column - 1 + i, row - 1 + j);
    }
    bezier(p, along[j]);
  }
  HeightRange out;
  for (int i = 0; i < 4; i++) {
    const double p[4] = {along[0][i], along[1][i], along[2][i], along[3][i]};
    double q[4];
    bezier(p, q);
    out.least = std::min({out.least, q[0], q[1], q[2], q[3]});
    out.most = std::max({out.most, q[0], q[1], q[2], q[3]});
  }
  return out;
}

/* The place of the bottom. Between the samples a surface that is steep on one side goes a little below or above them,
 * so whether it stays above the bottom and below the highest possible point has to be checked. */
static bool find_bottom(const Terrain &terrain, double depth, double &bottom, string &why)
{
  if (!(depth >= 1)) {
    why = "the bottom has to be at least 1 m below the lowest sample";
    return false;
  }
  const curves::Heightfield &f = terrain.field();
  double lowest = INFINITY;
  for (const double z : f.z) {
    lowest = std::min(lowest, z);
  }
  bottom = std::floor(lowest - depth * kSteps);
  if (!(bottom >= -kMostMetres * kSteps)) {
    why = "the bottom would be at ";
    append_float(why, lowest / kSteps - depth);
    append(why, " m, and it can't be below -8192 m");
    return false;
  }
  /* The weights below 0 of a point of the surface have a sum of -9/32 at most, so this is a bound for all of it. */
  const double beyond = 9 / 32.0 * (f.zhi - f.zlo), top = kMostMetres * kSteps;
  if (f.zlo - beyond > bottom + 1 && f.zhi + beyond <= top) {
    return true;
  }
  const int margin = terrain.margin();
  for (int row = margin; row < margin + terrain.cell_rows(); row++) {
    for (int column = margin; column < margin + terrain.cell_columns(); column++) {
      const HeightRange range = range_in_cell(f, column, row);
      if (range.least > bottom + 1 && range.most <= top) {
        continue;
      }
      why = "between the samples near row ";
      append_int(why, row);
      append(why, ", column ");
      append_int(why, column);
      append(why, range.most > top ?
                      " the ground can go above 8192 m, as it is very steep there" :
                      " the ground can go below the bottom, as it is very steep there; a larger depth is needed");
      return false;
    }
  }
  return true;
}

/* ---- Making ---- */

/* Where the lines between blocks are along one axis: @p count + 1 places in whole steps. The outer two are rounded
 * towards the middle, so they are never outside the samples. */
static Vector<double> block_lines(double origin, double h, int margin, int block, int count)
{
  Vector<double> out;
  for (int i = 0; i <= count; i++) {
    const double at = origin + double(margin + i * block) * h;
    out.append(i == 0 || i == count ? std::trunc(at) : std::round(at));
  }
  return out;
}

/* The numbers of a face's names. */
struct FaceNames {
  uint32_t name = 0, material = 0;
};

static void add_face(BodyParts &parts, ident::PersistentId id, ident::PersistentId space, FaceNames names,
                     ident::PersistentId draw_key, int corners, PoolRef surface)
{
  BodyParts::Face face;
  face.id = id;
  face.side[1] = space;
  face.loops = 1;
  face.name = names.name;
  face.material = names.material;
  face.draw_key = draw_key;
  face.surface = surface;
  parts.faces.append(face);
  parts.loop_sizes.append(uint32_t(corners));
}

void append_side(int side, const uint32_t (&low)[kSides], const Vector<uint32_t> &upper, Vector<uint32_t> &corners)
{
  corners.append(low[side]);
  corners.append(low[(side + 1) % kSides]);
  for (int i = int(upper.size()) - 1; i >= 0; i--) {
    corners.append(upper[i]);
  }
}

bool ground_parts(const Terrain &terrain, const GroundSpec &spec, GroundIds &ids, BodyParts &out, string &why)
{
  int rows = 0, columns = 0;
  double bottom = 0;
  if (!count_blocks(terrain, spec.block, rows, columns, why) || !find_bottom(terrain, spec.depth, bottom, why)) {
    return false;
  }
  const curves::Heightfield &f = terrain.field();
  curves::register_pools(out.geometry);
  out.skeleton_tolerance = kSkeletonTolerance;
  out.edge_tolerance = kEdgeTolerance;
  const auto intern = curves::store_interner(out.geometry);
  const PoolRef surface = intern(curves::heightfield_kind(), f);

  const Vector<double> xs = block_lines(f.x0, f.h, terrain.margin(), spec.block, columns);
  const Vector<double> ys = block_lines(f.y0, f.h, terrain.margin(), spec.block, rows);
  const auto add_vertex = [&](ident::PersistentId id, double x, double y, double z) {
    Point p;
    if (!topo::round_point<geom::Lattice>(litestl::math::double3(x, y, z), p)) {
      why = "the ground goes beyond 8192 m between its samples";
      return false;
    }
    out.vertices.append(BodyParts::Vertex{id, p});
    return true;
  };
  const curves::HeightfieldView ground(&f);
  for (int row = 0; row <= rows; row++) {
    for (int column = 0; column <= columns; column++) {
      if (!add_vertex(ids.corner(row, column), xs[column], ys[row], ground.height(xs[column], ys[row]))) {
        return false;
      }
    }
  }
  const auto corner = [&](int row, int column) { return uint32_t(row * (columns + 1) + column); };

  /* the edges of blocks: lines in the grid, laid on the surface */
  const auto drape = [&](int row, int column, int to_row, int to_column) {
    curves::Drape3 curve;
    if (const char *error =
            curves::Drape3::make(out.geometry, surface, xs[column], ys[row], xs[to_column], ys[to_row], curve))
    {
      why = error;
      return false;
    }
    BodyParts::Edge edge;
    edge.from = corner(row, column);
    edge.to = corner(to_row, to_column);
    edge.curve = intern(curves::drape3_kind(), curve);
    edge.t1 = 1;
    out.edges.append(edge);
    return true;
  };
  for (int row = 0; row <= rows; row++) {
    for (int column = 0; column <= columns; column++) {
      if ((column < columns && !drape(row, column, row, column + 1)) ||
          (row < rows && !drape(row, column, row + 1, column)))
      {
        return false;
      }
    }
  }

  out.classes = Vector<string, 1>{kBlockClass, kBottomClass, kSideClass};
  FaceNames block_names{0, 0}, bottom_names{1, 0}, side_names{2, 0};
  if (spec.material == spec.earth) {
    out.materials.append(spec.earth);
  }
  else {
    const bool earth_first = view(spec.earth) < view(spec.material);
    out.materials.append(earth_first ? spec.earth : spec.material);
    out.materials.append(earth_first ? spec.material : spec.earth);
    block_names.material = earth_first ? 1 : 0;
    bottom_names.material = side_names.material = earth_first ? 0 : 1;
  }
  const ident::PersistentId space = ids.space();
  out.inside.append({space, topo::Occupancy::Solid});
  const auto draw_key = [](const char *what, auto... number) {
    return ident::derive(ident::tag::ProcDraw, what, number...);
  };
  for (int row = 0; row < rows; row++) {
    for (int column = 0; column < columns; column++) {
      add_face(out, ids.block(row, column), space, block_names, draw_key(kBlockClass, row, column), 4, surface);
      for (const uint32_t c :
           {corner(row, column), corner(row, column + 1), corner(row + 1, column + 1), corner(row + 1, column)})
      {
        out.corners.append(c);
      }
    }
  }

  uint32_t low[kSides];
  for (int side = 0; side < kSides; side++) {
    low[side] = uint32_t(out.vertices.size());
    const bool east = side == kEast || side == kNorth, north = side >= kNorth;
    if (!add_vertex(ids.low_corner(side), xs[east ? columns : 0], ys[north ? rows : 0], bottom)) {
      return false;
    }
  }
  for (int side = 0; side < kSides; side++) {
    Vector<uint32_t> upper;
    const int count = side == kSouth || side == kNorth ? columns : rows;
    for (int i = 0; i <= count; i++) {
      upper.append(side == kSouth ? corner(0, i) :
                   side == kEast  ? corner(i, columns) :
                   side == kNorth ? corner(rows, columns - i) :
                                    corner(rows - i, 0));
    }
    append_side(side, low, upper, out.corners);
    add_face(out, ids.side(side), space, side_names, draw_key(kSideClass, side), count + 3, PoolRef());
  }
  for (int side = kSides - 1; side >= 0; side--) {
    out.corners.append(low[side]);
  }
  add_face(out, ids.bottom(), space, bottom_names, draw_key(kBottomClass), kSides, PoolRef());
  return true;
}

/* ---- Finding ---- */

/* In steps. */
struct Extent {
  std::array<int64_t, 3> low, high;
};
static Extent extent_of(const BodyParts &parts, const uint32_t *corners, int count)
{
  Extent out;
  out.low.fill(std::numeric_limits<int64_t>::max());
  out.high.fill(std::numeric_limits<int64_t>::min());
  for (int i = 0; i < count; i++) {
    const Point &p = parts.vertices[int(corners[i])].at;
    for (int c = 0; c < 3; c++) {
      out.low[c] = std::min(out.low[c], int64_t(p[c].raw));
      out.high[c] = std::max(out.high[c], int64_t(p[c].raw));
    }
  }
  return out;
}

bool find_ground_faces(const BodyParts &parts, const Terrain &terrain, GroundFaces &out, string &why)
{
  constexpr const char *kNotGround = "isn't a body that terrain.body makes: ";
  const auto refuse = [&](const char *what) {
    why = kNotGround;
    append(why, what);
    return false;
  };
  out = GroundFaces();
  if (parts.wires.size() > 0) {
    return refuse("it has wires");
  }
  if (parts.inside.size() != 1 || parts.inside[0].second != topo::Occupancy::Solid) {
    return refuse("it isn't one solid space");
  }
  out.space = parts.inside[0].first;
  /* where the tile ends */
  const curves::Heightfield &f = terrain.field();
  const std::array<int64_t, 2> end = {int64_t(std::trunc(f.x0 + (f.nx - 1 - terrain.margin()) * f.h)),
                                      int64_t(std::trunc(f.y0 + (f.ny - 1 - terrain.margin()) * f.h))};
  bool found[kSides] = {}, has_bottom = false;
  int corner = 0, loop = 0;
  for (int i = 0; i < int(parts.faces.size()); i++) {
    const BodyParts::Face &face = parts.faces[i];
    const std::string_view name = view(parts.classes[int(face.name)]);
    int corners = 0;
    for (uint32_t l = 0; l < face.loops; l++) {
      corners += int(parts.loop_sizes[loop++]);
    }
    const uint32_t *first = &parts.corners[corner];
    corner += corners;
    if (name != kBlockClass && name != kSideClass && name != kBottomClass) {
      why = "has a road already, or something else on the ground: a face of the class ";
      proc::append_quoted(why, name);
      return false;
    }
    if (face.loops != 1 || !(face.side[0] == ident::kNoId) || !(face.side[1] == out.space)) {
      return refuse("a face has a hole, or doesn't border on the earth and the outside");
    }
    if (name == kBlockClass) {
      const curves::Heightfield *of = parts.geometry.try_get<curves::HeightfieldPool>(face.surface);
      if (!of) {
        return refuse("a face on top isn't on a terrain");
      }
      if (out.blocks.size() > 0 ? !(face.surface == out.surface) : !of->equal(f)) {
        why = "belongs to another terrain";
        return false;
      }
      out.surface = face.surface;
      out.blocks.append(uint32_t(i));
      continue;
    }
    if (!face.surface.none()) {
      return refuse("a side or the bottom is curved");
    }
    const Extent box = extent_of(parts, first, corners);
    if (name == kBottomClass) {
      if (has_bottom || corners != kSides) {
        return refuse("it hasn't one bottom with four corners");
      }
      has_bottom = true;
      out.bottom = uint32_t(i);
      /* from any corner on, and seen from below they go the other way round */
      for (int c = 0; c < kSides; c++) {
        const Point &p = parts.vertices[int(first[c])].at;
        const bool east = p[0].raw > 0, north = p[1].raw > 0;
        out.low[north ? (east ? kNorth : kWest) : (east ? kEast : kSouth)] = first[c];
      }
      if (box.low[0] != -end[0] || box.high[0] != end[0] || box.low[1] != -end[1] || box.high[1] != end[1] ||
          box.low[2] != box.high[2])
      {
        why = "belongs to a terrain of another size, spacing or margin";
        return false;
      }
      continue;
    }
    int side = -1;
    for (int s = 0; s < kSides; s++) {
      const int axis = s == kSouth || s == kNorth ? 1 : 0;
      const int64_t at = s == kSouth || s == kWest ? -end[axis] : end[axis];
      side = box.low[axis] == at && box.high[axis] == at ? s : side;
    }
    if (side < 0) {
      why = "belongs to a terrain of another size, spacing or margin";
      return false;
    }
    if (found[side]) {
      return refuse("it has two sides in one direction");
    }
    found[side] = true;
    out.sides[side] = uint32_t(i);
  }
  if (out.blocks.size() == 0 || !has_bottom || !(found[0] && found[1] && found[2] && found[3])) {
    return refuse("it needs blocks on top, four sides and a bottom");
  }
  return true;
}

} // namespace ubertopo::terrain
