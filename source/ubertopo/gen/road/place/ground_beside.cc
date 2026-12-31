/* The faces of ground between the road and the blocks that stay. Without gaps there is one on each side of the road.
 * With gaps they are joined through them, and are one face. */

#include "ubertopo/curves/drape.h"
#include "ubertopo/gen/road/place/placing.h"

namespace ubertopo::road {

using shape::BodyParts;

/* The corners of the hole strictly between two places on the edge of the tile, counterclockwise from the one to the
 * other. False if there is no way. */
bool Placing::walk(const OpenGround &open, uint32_t from, uint32_t to, Vector<uint32_t> &out) const
{
  const Place a = place(from), b = place(to);
  const double all = edge_.length();
  const auto behind = [&](double at, double start) { return at < start ? at - start + all : at - start; };
  const int count = int(open.ring.size());
  /* how far a place is behind the start of an edge of the hole, or -1 if it isn't on it */
  const auto on_edge = [&](int i, Place p) {
    if (!open.ring[i].at_edge) {
      return -1.0;
    }
    const double start = edge_.along(ground_.place(open.ring[i].vertex));
    const double end = edge_.along(ground_.place(open.ring[(i + 1) % count].vertex));
    const double at = behind(edge_.along(p), start);
    return at < behind(end, start) ? at : -1.0;
  };
  int i = 0;
  while (i < count && on_edge(i, a) < 0) {
    i++;
  }
  if (i == count) {
    return false;
  }
  if (on_edge(i, b) >= on_edge(i, a)) {
    return true;
  }
  for (int steps = 0; steps < count; steps++) {
    i = (i + 1) % count;
    const Place p = ground_.place(open.ring[i].vertex);
    if (!(p.x == a.x && p.y == a.y) && !(p.x == b.x && p.y == b.y)) {
      out.append(open.ring[i].vertex);
    }
    if (on_edge(i, b) >= 0) {
      return true;
    }
  }
  return false;
}

/* An edge between two of the new vertices that lies on the ground. */
bool Placing::lay_edge(uint32_t from, uint32_t to, string &why)
{
  const Place a = place(from), b = place(to);
  curves::Drape3 curve;
  if (const char *error = curves::Drape3::make(parts_.geometry, ground_.faces.surface, a.x, a.y, b.x, b.y, curve)) {
    why = error;
    return false;
  }
  BodyParts::Edge edge;
  edge.from = from;
  edge.to = to;
  edge.curve = curves::store_interner(parts_.geometry)(curves::drape3_kind(), curve);
  edge.t1 = 1;
  parts_.edges.append(edge);
  return true;
}

/* ---- Parts of an outline ---- */

/* From one corner of the road on the edge of the tile to another one, counterclockwise round the tile, and without the
 * second one. */
bool Placing::follow_tile(const OpenGround &open, uint32_t from, uint32_t to, string &why)
{
  Vector<uint32_t> between;
  if (!walk(open, from, to, between)) {
    why = "the road doesn't meet the edge of the tile where the ground ends";
    return false;
  }
  uint32_t last = from;
  add_corner(from);
  for (int i = 0; i <= int(between.size()); i++) {
    const bool end = i == int(between.size());
    const uint32_t next = end ? to : keep_vertex(between[i]);
    if (!end && i > 0 && old_edges_.lookup_ptr(either_key(between[i - 1], between[i]))) {
      keep_edge(between[i - 1], between[i]);
    }
    else if (!lay_edge(last, next, why)) {
      return false;
    }
    if (!end) {
      add_corner(next);
    }
    last = next;
  }
  return true;
}

/* Along the foot of a slope, over the pieces from @p first to the one before @p last, and without the last corner. The
 * ground is on the left: on the right side of the road it goes against the road's direction. */
void Placing::follow_foot(int side, int first, int last)
{
  Vector<Step> steps;
  for (int i = first; i < last; i++) {
    net_.along(c_.foot(side), side == kRight ? first + last - 1 - i : i, side == kLeft, steps);
  }
  for (const Step &step : steps) {
    add_corner(step.vertex);
  }
}

/* Below the walls at one end of a gap, without the last corner. */
void Placing::follow_wall(const OpenPiece &open, int end)
{
  const Vector<uint32_t> &low = open.low[end];
  const int last = int(low.size()) - 1;
  for (int i = 0; i < last; i++) {
    add_corner(low[end == 0 ? last - i : i]);
  }
}

/* ---- The faces ---- */

void Placing::add_ground(const char *key, int foot)
{
  PlacedFace made;
  made.kind = PlacedFace::Kind::Ground;
  made.key = key;
  made.id = ids_.make({"ground", nullptr, key});
  made.draw_key = ident::derive(ident::tag::ProcDraw, "beside", key);
  made.face_class = terrain::kBlockClass;
  const BodyParts::Face &block = ground_.parts.faces[int(ground_.faces.blocks[0])];
  made.material = ground_.parts.materials[int(block.material)];
  made.distance = c_.distance(c_.borders[foot].enter);
  add_made(std::move(made), ground_.faces.surface);
}

bool Placing::close_side(const OpenGround &open, int side, string &why)
{
  const int foot = c_.foot(side);
  /* On the right the ground's outline begins where the road enters, and goes back along the foot. */
  const uint32_t from = net_.end_of(foot, side == kRight ? 0 : 1), to = net_.end_of(foot, side == kRight ? 1 : 0);
  if (!follow_tile(open, from, to, why)) {
    return false;
  }
  follow_foot(side, 0, net_.pieces());
  add_ground(kSideNames[side], foot);
  return true;
}

/* The outline goes once round the tile. Where the road enters and where it leaves, it goes round the road up to the
 * first gap. Each part of the road between two gaps is a hole. */
bool Placing::close_around_gaps(const OpenGround &open, string &why)
{
  const int right = c_.foot(kRight), left = c_.foot(kLeft);
  const OpenPiece &first = open_[0], &last = open_.last();
  if (!follow_tile(open, net_.end_of(right, 0), net_.end_of(right, 1), why)) {
    return false;
  }
  follow_foot(kRight, last.piece + 1, net_.pieces());
  follow_wall(last, 1);
  follow_foot(kLeft, last.piece + 1, net_.pieces());
  if (!follow_tile(open, net_.end_of(left, 1), net_.end_of(left, 0), why)) {
    return false;
  }
  follow_foot(kLeft, 0, first.piece);
  follow_wall(first, 0);
  follow_foot(kRight, 0, first.piece);
  close_loop();
  for (int i = 0; i + 1 < int(open_.size()); i++) {
    const OpenPiece &before = open_[i], &behind = open_[i + 1];
    follow_foot(kLeft, before.piece + 1, behind.piece);
    follow_wall(behind, 0);
    follow_foot(kRight, before.piece + 1, behind.piece);
    follow_wall(before, 1);
    close_loop();
  }
  add_ground(kBesideKey, right);
  return true;
}

} // namespace ubertopo::road
