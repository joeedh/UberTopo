/* The abutments: at each end of a gap an upright wall from the road down to the ground, with one face for each strip.
 * The upper edge of a face is straight, and the lower corners are right below the upper ones. So it is exactly flat. */

#include "ubertopo/gen/road/place/placing.h"
#include "ubertopo/gen/terrain/follow.h"
#include "ubertopo/topo/curve_geom.h"

namespace ubertopo::road {

using proc::append;
using proc::append_excerpt;

/* The corners of the walls on the ground at one end, and the edges between them. */
bool Placing::add_low_corners(OpenPiece &open, int end, string &why)
{
  const curves::HeightfieldView ground(&static_cast<const terrain::Terrain &>(*ground_.terrain).field());
  const int piece = open.piece + end;
  Vector<uint32_t> &low = open.low[end];
  for (int border = 0; border < int(c_.borders.size()); border++) {
    const uint32_t top = net_.corner_at(border, piece);
    if (border == c_.foot(kRight) || border == c_.foot(kLeft)) {
      low.append(top);
      continue;
    }
    const Place at = place(top);
    shape::BodyParts::Vertex vertex;
    if (!topo::round_point<geom::Lattice>(litestl::math::double3(at.x, at.y, ground.height(at.x, at.y)), vertex.at) ||
        !(vertex.at[2] < parts_.vertices[int(top)].at[2]))
    {
      why = "the ground is as high as the road where the gap ";
      append_excerpt(why, view(net_.begin_of(piece).key));
      append(why, end == 0 ? " begins" : " ends");
      return false;
    }
    vertex.id = ids_.make({"wall foot", &net_.begin_of(piece), view(net_.border_name(border))});
    low.append(uint32_t(parts_.vertices.size()));
    parts_.vertices.append(vertex);
  }
  for (int strip = 0; strip < c_.strips(); strip++) {
    if (!lay_edge(low[strip], low[strip + 1], why)) {
      return false;
    }
  }
  return true;
}

/* It is seen from the gap. Below a slope it has three corners, as the foot is on the ground. */
void Placing::add_wall(const OpenPiece &open, int end, int strip)
{
  const int piece = open.piece + end;
  const uint32_t right = net_.corner_at(strip, piece), left = net_.corner_at(strip + 1, piece);
  const uint32_t low_right = open.low[end][strip], low_left = open.low[end][strip + 1];
  const uint32_t loops[2][4] = {{left, right, low_right, low_left}, {right, left, low_left, low_right}};
  for (int i = 0; i < 4; i++) {
    if (loops[end][i] != loops[end][(i + 3) % 4]) {
      add_corner(loops[end][i]);
    }
  }
  const Station &station = net_.begin_of(piece);
  PlacedFace made = face_of(strip, "slope wall", "lane wall", station);
  made.kind = PlacedFace::Kind::Wall;
  made.face_class = kWallClass;
  made.material = c_.wall_material;
  made.number = piece;
  made.distance = c_.distance(station.at);
  add_made(std::move(made), curves::attr::PoolRef());
}

bool Placing::add_walls(string &why)
{
  for (int piece = 0; piece < net_.pieces(); piece++) {
    if (!c_.is_open(piece)) {
      continue;
    }
    OpenPiece open;
    open.piece = piece;
    for (int end = 0; end < 2; end++) {
      if (!add_low_corners(open, end, why)) {
        return false;
      }
      for (int strip = 0; strip < c_.strips(); strip++) {
        add_wall(open, end, strip);
      }
    }
    open_.append(std::move(open));
  }
  return true;
}

} // namespace ubertopo::road
