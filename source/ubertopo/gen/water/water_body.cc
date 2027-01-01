/* Making the parts of the body of water. */

#include "ubertopo/gen/water/water_body.h"

#include "ubertopo/curves/drape.h"
#include "ubertopo/topo/curve_geom.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::water {

using litestl::attr::PoolRef;
using shape::BodyParts;
using terrain::kSteps;

/* In steps, as for the ground: how close the straight pieces are that stand in for an edge of the bed. */
constexpr double kSkeletonTolerance = kSteps / 64, kEdgeTolerance = kSteps / 16;

/* ---- Lines and corners ---- */

/* What the grid has between two neighbouring nodes: nothing, a line between two parts, or a line of the outline. */
enum class Border : uint8_t { None, Inner, Outline };

static Border border_between(int a, int b)
{
  return (a < 0) != (b < 0) ? Border::Outline : a != b ? Border::Inner : Border::None;
}

WaterLines find_lines(const BodyCells &cells)
{
  const int rows = cells.rows() + 1, columns = cells.node_columns();
  /* from a node to the next one in the east, and in the north */
  const auto east = [&](int row, int column) {
    return border_between(cells.part(row, column), cells.part(row - 1, column));
  };
  const auto north = [&](int row, int column) {
    return border_between(cells.part(row, column - 1), cells.part(row, column));
  };
  WaterLines out;
  out.corner.resize(size_t(rows) * size_t(columns));
  for (int row = 0; row < rows; row++) {
    for (int column = 0; column < columns; column++) {
      const Border e = east(row, column), w = east(row, column - 1), n = north(row, column), s = north(row - 1, column);
      const bool across = e != Border::None && e == w && n == Border::None && s == Border::None;
      const bool along = n != Border::None && n == s && e == Border::None && w == Border::None;
      const bool any = e != Border::None || w != Border::None || n != Border::None || s != Border::None;
      out.corner[row * columns + column] = any && !across && !along ? int(out.nodes.size()) : -1;
      if (any && !across && !along) {
        out.nodes.append(row * columns + column);
      }
    }
  }
  for (const int node : out.nodes) {
    const int row = node / columns, column = node % columns;
    for (const int stride : {1, columns}) {
      const bool is_east = stride == 1;
      if ((is_east ? east(row, column) : north(row, column)) == Border::None) {
        continue;
      }
      WaterLines::Line line;
      line.from = node;
      line.left = is_east ? cells.part(row, column) : cells.part(row, column - 1);
      line.right = is_east ? cells.part(row - 1, column) : cells.part(row, column);
      for (line.to = node + stride; out.corner[line.to] < 0; line.to += stride) {
      }
      out.sides += (line.left < 0) != (line.right < 0);
      out.lines.append(line);
    }
  }
  return out;
}

/* ---- The parts of the body ---- */

namespace {

class Maker {
public:
  Maker(const terrain::Terrain &terrain, const Water &water, const BodyCells &cells, const WaterLines &lines,
        WaterIds &ids, BodyParts &out)
      : terrain_(terrain), field_(terrain.field()), water_(water), cells_(cells), lines_(lines), ids_(ids), out_(out)
  {
  }

  bool make(const string &material, string &why)
  {
    curves::register_pools(out_.geometry);
    out_.skeleton_tolerance = kSkeletonTolerance;
    out_.edge_tolerance = kEdgeTolerance;
    if (const char *error = make_bed(terrain_, water_, cells_, bed_, falling_)) {
      why = error;
      return false;
    }
    const auto intern = curves::store_interner(out_.geometry);
    bed_ref_ = intern(curves::heightfield_kind(), bed_);
    /* without a part that isn't level, nothing would use it */
    for (const BodyCells::Part &part : cells_.parts()) {
      if (!cells_.is_level(part)) {
        falling_ref_ = intern(curves::heightfield_kind(), falling_);
        break;
      }
    }
    out_.classes = Vector<string, 1>{kSurfaceClass, kBedClass, kSideClass};
    out_.materials.append(material);
    for (const BodyCells::Piece &piece : cells_.pieces()) {
      out_.inside.append({ids_.space(source_id(piece.source), piece.number), topo::Occupancy::Solid});
    }
    if (!add_corners(why) || !add_edges(why)) {
      return false;
    }
    add_surfaces();
    add_sides();
    return true;
  }

private:
  ident::PersistentId source_id(int source) const
  {
    return water_.sources()[source - 1].id;
  }
  /* The height of the water at a place in a part. That of a lake without a river is its level everywhere. */
  double top(const BodyCells::Part &part, double x, double y) const
  {
    return cells_.is_level(part) ? water_.sources()[part.source - 1].level * kSteps :
                                   curves::HeightfieldView(&falling_).height(x, y);
  }
  /* A line of the grid, in whole steps. The two at the edge of the tile are a little inside the sides of terrain.body,
   * which are at the truncated places. */
  double place(int line, double origin, int count) const
  {
    const double at = origin + double(line) / cells_.steps() * field_.h;
    return line == cells_.margin()         ? std::trunc(at) + kEndInside :
           line == count - cells_.margin() ? std::trunc(at) - kEndInside :
                                             std::round(at);
  }
  /* In gaps of the fine grid from the south-western corner of the tile. */
  int fine(int line) const
  {
    return (line - cells_.margin()) * (kFine / cells_.steps());
  }

  /* Each corner has two vertices: its own number doubled is the one on the surface, and the next one is on the bed. */
  bool add_corners(string &why)
  {
    const curves::HeightfieldView bed(&bed_);
    const int columns = cells_.node_columns();
    for (const int node : lines_.nodes) {
      const int row = node / columns, column = node % columns;
      const double x = place(column, field_.x0, cells_.columns()), y = place(row, field_.y0, cells_.rows());
      int part = -1;
      for (int c = 0; c < 4; c++) {
        part = std::max(part, cells_.part(row - c / 2, column - c % 2));
      }
      const double heights[2] = {top(cells_.parts()[part], x, y), bed.height(x, y)};
      for (int low = 0; low < 2; low++) {
        geom::Point<geom::Lattice> p;
        if (!topo::round_point<geom::Lattice>(litestl::math::double3(x, y, heights[low]), p)) {
          why = "the water or its bed goes beyond 8192 m";
          return false;
        }
        out_.vertices.append(BodyParts::Vertex{
            low ? ids_.low_corner(fine(row), fine(column)) : ids_.corner(fine(row), fine(column)), p});
      }
    }
    return true;
  }

  /* The edges of the bed, and those of the surface where it falls. The ones of a level surface are straight, so there
   * is nothing to say about them. Both parts beside a line are of one piece, so the surface falls in both or in none. */
  bool add_edges(string &why)
  {
    for (const WaterLines::Line &line : lines_.lines) {
      if (!add_edge(line, true, bed_ref_, why) ||
          (!cells_.is_level(cells_.parts()[std::max(line.left, line.right)]) &&
           !add_edge(line, false, falling_ref_, why)))
      {
        return false;
      }
    }
    return true;
  }
  bool add_edge(const WaterLines::Line &line, bool low, const PoolRef &surface, string &why)
  {
    BodyParts::Edge edge;
    edge.from = vertex(line.from, low);
    edge.to = vertex(line.to, low);
    const auto a = geom::to_double3<geom::Lattice>(out_.vertices[edge.from].at);
    const auto b = geom::to_double3<geom::Lattice>(out_.vertices[edge.to].at);
    curves::Drape3 curve;
    if (const char *error = curves::Drape3::make(out_.geometry, surface, a[0], a[1], b[0], b[1], curve)) {
      why = error;
      return false;
    }
    edge.curve = curves::store_interner(out_.geometry)(curves::drape3_kind(), curve);
    edge.t1 = 1;
    out_.edges.append(edge);
    return true;
  }

  uint32_t vertex(int node, bool low) const
  {
    return uint32_t(2 * lines_.corner[node] + low);
  }

  void add_face(ident::PersistentId id, int piece, int loops, uint32_t name, ident::PersistentId draw_key,
                PoolRef surface, bool reversed = false)
  {
    BodyParts::Face face;
    face.id = id;
    face.side[1] = out_.inside[piece].first;
    face.loops = uint32_t(loops);
    face.name = name;
    face.draw_key = draw_key;
    face.surface = surface;
    face.reversed = reversed;
    out_.faces.append(face);
  }

  /* The surface and the bed of each part. No loop goes through a corner twice, since cells never touch only at a
   * corner, so each node has one way on. */
  void add_surfaces()
  {
    const int columns = cells_.node_columns();
    Vector<int> next;
    next.resize(lines_.corner.size());
    std::fill(next.begin(), next.end(), -1);
    Vector<uint32_t> corners, sizes;
    for (int p = 0; p < int(cells_.parts().size()); p++) {
      const BodyCells::Part &part = cells_.parts()[p];
      const int *all = cells_.cells().data() + part.first;
      /* the edge of the part, with its cells on the left */
      for (int i = 0; i < part.count; i++) {
        const int row = all[i] / cells_.columns(), column = all[i] % cells_.columns(), node = row * columns + column;
        const auto step = [&](int r, int c, int from, int to) {
          if (cells_.part(r, c) != p) {
            next[from] = to;
          }
        };
        step(row - 1, column, node, node + 1);
        step(row, column + 1, node + 1, node + 1 + columns);
        step(row + 1, column, node + 1 + columns, node + columns);
        step(row, column - 1, node + columns, node);
      }
      corners.clear();
      sizes.clear();
      for (int i = 0; i < part.count; i++) {
        /* every loop has a lowest edge with a cell above it, or below it if it is one round a hole */
        const int node = all[i] / cells_.columns() * columns + all[i] % cells_.columns();
        for (const int start : {node, node + 1 + columns}) {
          if (next[start] < 0) {
            continue;
          }
          const int before = int(corners.size());
          for (int at = start; next[at] >= 0;) {
            if (lines_.corner[at] >= 0) {
              corners.append(uint32_t(lines_.corner[at]));
            }
            const int to = next[at];
            next[at] = -1;
            at = to;
          }
          sizes.append(uint32_t(int(corners.size()) - before));
        }
      }
      const auto draw_key = [&](const char *what) {
        return ident::derive(ident::tag::ProcDraw, what, part.block_row, part.block_column, part.number_in_block);
      };
      const ident::PersistentId source = source_id(part.source);
      add_face(ids_.surface(source, part), part.piece, int(sizes.size()), 0, draw_key(kSurfaceClass),
               cells_.is_level(part) ? PoolRef() : falling_ref_);
      for (const uint32_t size : sizes) {
        out_.loop_sizes.append(size);
      }
      for (const uint32_t corner : corners) {
        out_.corners.append(2 * corner);
      }
      /* the bed is seen from below */
      add_face(ids_.bed(source, part), part.piece, int(sizes.size()), 1, draw_key(kBedClass), bed_ref_, true);
      int first = 0;
      for (const uint32_t size : sizes) {
        out_.loop_sizes.append(size);
        for (int i = int(size) - 1; i >= 0; i--) {
          out_.corners.append(2 * corners[first + i] + 1);
        }
        first += int(size);
      }
    }
  }

  void add_sides()
  {
    const int columns = cells_.node_columns();
    for (const WaterLines::Line &line : lines_.lines) {
      if ((line.left < 0) == (line.right < 0)) {
        continue;
      }
      /* with the water on the left of the way from a to b, the outside is on the right */
      const bool turned = line.left < 0;
      const int a = turned ? line.to : line.from, b = turned ? line.from : line.to;
      const int row = fine(line.from / columns), column = fine(line.from % columns);
      const bool north = line.to - line.from >= columns;
      const int part = turned ? line.right : line.left;
      add_face(ids_.side(row, column, north), cells_.parts()[part].piece, 1, 2,
               ident::derive(ident::tag::ProcDraw, kSideClass, row, column, north), PoolRef());
      out_.loop_sizes.append(4);
      for (const uint32_t corner : {vertex(a, true), vertex(b, true), vertex(b, false), vertex(a, false)}) {
        out_.corners.append(corner);
      }
    }
  }

  const terrain::Terrain &terrain_;
  const curves::Heightfield &field_;
  const Water &water_;
  const BodyCells &cells_;
  const WaterLines &lines_;
  WaterIds &ids_;
  BodyParts &out_;
  /* the bed, and the surface of the water where it falls */
  curves::Heightfield bed_, falling_;
  PoolRef bed_ref_, falling_ref_;
};

} // namespace

bool water_parts(const terrain::Terrain &terrain, const Water &water, const BodyCells &cells, const WaterLines &lines,
                 const string &material, WaterIds &ids, BodyParts &out, string &why)
{
  return Maker(terrain, water, cells, lines, ids, out).make(material, why);
}

} // namespace ubertopo::water
