/* Reading a body of ground, and removing the blocks at a road. */

#include "ubertopo/gen/road/place/ground.h"

#include "ubertopo/curves/heightfield.h"

#include "litestl/util/map.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::road {

using litestl::util::Map;
using proc::append;
using shape::BodyParts;

/* How far from the road a block has to be to stay. */
constexpr double kBuffer = 10 * terrain::kSteps;

/* ---- Reading ---- */

/* The margin that fits the size of the bottom, or -1. */
static int margin_of(const curves::Heightfield &f, double half_x, double half_y)
{
  const double beyond = (f.x0 + (f.nx - 1) * f.h - half_x) / f.h;
  if (!(beyond > -1 && beyond < f.nx)) {
    return -1;
  }
  const int margin = int(std::floor(beyond + 0.5));
  const bool fits = margin >= 0 && 2 * margin < int(f.nx) - 1 && 2 * margin < int(f.ny) - 1 &&
                    std::trunc(f.x0 + (int(f.nx) - 1 - margin) * f.h) == half_x &&
                    std::trunc(f.y0 + (int(f.ny) - 1 - margin) * f.h) == half_y;
  return fits ? margin : -1;
}

bool read_ground(const shape::Body &body, Ground &out, string &why)
{
  if (!shape::parts_of(body, out.parts)) {
    why = "isn't a body that terrain.body makes";
    return false;
  }
  const BodyParts &parts = out.parts;
  const curves::Heightfield *field = nullptr;
  int loop = 0;
  uint32_t corner = 0;
  for (const BodyParts::Face &face : parts.faces) {
    out.first.append(corner);
    const uint32_t from = corner;
    for (uint32_t l = 0; l < face.loops; l++) {
      corner += parts.loop_sizes[loop++];
    }
    const std::string_view name = proc::view(parts.classes[int(face.name)]);
    if (name == terrain::kBlockClass && !field) {
      field = parts.geometry.try_get<curves::HeightfieldPool>(face.surface);
    }
    else if (name == terrain::kBottomClass) {
      for (uint32_t c = from; c < corner; c++) {
        const auto &p = parts.vertices[int(parts.corners[int(c)])].at;
        out.half_x = std::max(out.half_x, std::fabs(double(p[0].raw)));
        out.half_y = std::max(out.half_y, std::fabs(double(p[1].raw)));
        out.bottom = double(p[2].raw);
      }
    }
  }
  out.first.append(corner);
  if (!field) {
    why = "isn't a body that terrain.body makes: it has no block of ground";
    return false;
  }
  /* without a margin that fits, find_ground_faces() says what is wrong */
  terrain::Terrain terrain(*field, std::max(margin_of(*field, out.half_x, out.half_y), 0));
  if (!terrain::find_ground_faces(parts, terrain, out.faces, why)) {
    return false;
  }
  for (const uint32_t block : out.faces.blocks) {
    if (out.first[int(block) + 1] - out.first[int(block)] != 4) {
      why = "isn't a body that terrain.body makes, or has a road already: a block hasn't four corners";
      return false;
    }
  }
  out.terrain = proc::make_object(std::move(terrain));
  return true;
}

/* ---- Which blocks the road touches ---- */

struct Box {
  double x0 = INFINITY, y0 = INFINITY, x1 = -INFINITY, y1 = -INFINITY;

  void add(Place p)
  {
    x0 = std::min(x0, p.x);
    y0 = std::min(y0, p.y);
    x1 = std::max(x1, p.x);
    y1 = std::max(y1, p.y);
  }
  bool meets(const Box &o) const
  {
    return x0 <= o.x1 && o.x0 <= x1 && y0 <= o.y1 && o.y0 <= y1;
  }
};

static bool meets(const Box &box, const OutlinePiece &piece)
{
  Box own;
  own.add(piece.a);
  own.add(piece.b);
  if (!box.meets(own)) {
    return false;
  }
  /* whether all four corners are on one side of its line */
  const double x = piece.b.x - piece.a.x, y = piece.b.y - piece.a.y;
  int left = 0, right = 0;
  for (const Place p : {Place{box.x0, box.y0}, Place{box.x1, box.y0}, Place{box.x1, box.y1}, Place{box.x0, box.y1}}) {
    const double turn = x * (p.y - piece.a.y) - y * (p.x - piece.a.x);
    left += turn > 0;
    right += turn < 0;
  }
  return left < 4 && right < 4;
}

/* By block. */
static Vector<uint8_t> blocks_beyond(const Ground &ground, const Vector<OutlinePiece> &outline)
{
  /* so many pieces are looked at together first */
  constexpr int kGroup = 16;
  Vector<Box> groups;
  for (int i = 0; i < int(outline.size()); i++) {
    if (i % kGroup == 0) {
      groups.append(Box());
    }
    groups.last().add(outline[i].a);
    groups.last().add(outline[i].b);
  }
  Vector<uint8_t> out;
  for (const uint32_t block : ground.faces.blocks) {
    Box box;
    for (uint32_t c = ground.first[int(block)]; c < ground.first[int(block) + 1]; c++) {
      box.add(ground.place(ground.parts.corners[int(c)]));
    }
    box = {box.x0 - kBuffer, box.y0 - kBuffer, box.x1 + kBuffer, box.y1 + kBuffer};
    bool found = false;
    for (int g = 0; g < int(groups.size()) && !found; g++) {
      if (box.meets(groups[g])) {
        const int end = std::min((g + 1) * kGroup, int(outline.size()));
        for (int i = g * kGroup; i < end && !found; i++) {
          found = meets(box, outline[i]);
        }
      }
    }
    out.append(found ? 0 : 1);
  }
  return out;
}

/* ---- Neighbours ---- */

/* The blocks as a net: which one is beyond each edge. */
class BlockNet {
public:
  static constexpr int kCorners = 4;

  explicit BlockNet(const Ground &ground) : ground_(ground), count_(int(ground.faces.blocks.size()))
  {
    Map<uint64_t, int> edges;
    edges.reserve(size_t(count_) * kCorners);
    for (int b = 0; b < count_; b++) {
      for (int i = 0; i < kCorners; i++) {
        edges.add(key(corner(b, i), corner(b, i + 1)), b);
      }
    }
    for (int b = 0; b < count_; b++) {
      for (int i = 0; i < kCorners; i++) {
        const int *other = edges.lookup_ptr(key(corner(b, i + 1), corner(b, i)));
        beyond_.append(other ? *other : -1);
      }
    }
  }
  int size() const
  {
    return count_;
  }
  uint32_t corner(int block, int i) const
  {
    const uint32_t face = ground_.faces.blocks[block];
    return ground_.parts.corners[int(ground_.first[int(face)]) + i % kCorners];
  }
  /* Across the edge from corner i to the next one. -1 at the edge of the tile. */
  int beyond(int block, int i) const
  {
    return beyond_[block * kCorners + i];
  }
  /* The middle of a block, times 4. */
  Place middle(int block) const
  {
    Place out;
    for (int i = 0; i < kCorners; i++) {
      const Place p = ground_.place(corner(block, i));
      out = {out.x + p.x, out.y + p.y};
    }
    return out;
  }

private:
  static uint64_t key(uint32_t a, uint32_t b)
  {
    return uint64_t(a) << 32 | b;
  }
  const Ground &ground_;
  int count_ = 0;
  Vector<int> beyond_;
};

/* Removes the blocks that no way through others leads from to the edge of the tile. */
static bool remove_cut_off(const BlockNet &net, Vector<uint8_t> &stays)
{
  Vector<uint8_t> reached;
  Vector<int> open;
  for (int b = 0; b < net.size(); b++) {
    bool at_edge = false;
    for (int i = 0; i < BlockNet::kCorners; i++) {
      at_edge = at_edge || net.beyond(b, i) < 0;
    }
    reached.append(at_edge && stays[b] ? 1 : 0);
    if (reached[b]) {
      open.append(b);
    }
  }
  while (open.size() > 0) {
    const int b = open.pop_back();
    for (int i = 0; i < BlockNet::kCorners; i++) {
      const int other = net.beyond(b, i);
      if (other >= 0 && stays[other] && !reached[other]) {
        reached[other] = 1;
        open.append(other);
      }
    }
  }
  bool changed = false;
  for (int b = 0; b < net.size(); b++) {
    changed = changed || stays[b] != reached[b];
    stays[b] = reached[b];
  }
  return changed;
}

/* Where two blocks that stay only touch at a corner, removes the southern one. Which ones those are is found before
 * the first is removed, so the order of the blocks makes no difference. */
static bool remove_touching(const BlockNet &net, Vector<uint8_t> &stays)
{
  Map<uint32_t, int> at; /* by corner: a block that stays, and has no neighbour
                            along its edge from there */
  Vector<int> removed;
  for (int b = 0; b < net.size(); b++) {
    for (int i = 0; i < BlockNet::kCorners && stays[b]; i++) {
      const int other = net.beyond(b, i);
      if (other < 0 || stays[other]) {
        continue;
      }
      if (at.add(net.corner(b, i), b)) {
        continue;
      }
      const int first = at.lookup(net.corner(b, i));
      const Place p = net.middle(first), q = net.middle(b);
      removed.append(p.y < q.y || (p.y == q.y && p.x < q.x) ? first : b);
    }
  }
  for (const int b : removed) {
    stays[b] = 0;
  }
  return removed.size() > 0;
}

bool open_ground(const Ground &ground, const Vector<OutlinePiece> &outline, OpenGround &out, string &why)
{
  const BlockNet net(ground);
  out.stays = blocks_beyond(ground, outline);
  do {
    remove_cut_off(net, out.stays);
  } while (remove_touching(net, out.stays));

  /* the outline of what is gone: from each corner of it to the next one */
  Map<uint32_t, OpenGround::Corner> next;
  uint32_t start = 0;
  int count = 0;
  bool good = true;
  for (int b = 0; b < net.size(); b++) {
    for (int i = 0; i < BlockNet::kCorners && !out.stays[b]; i++) {
      const int other = net.beyond(b, i);
      if (other >= 0 && !out.stays[other]) {
        continue;
      }
      good = next.add(net.corner(b, i), OpenGround::Corner{net.corner(b, i + 1), other < 0}) && good;
      start = net.corner(b, i);
      count++;
    }
  }
  uint32_t at = start;
  while (good && int(out.ring.size()) < count) {
    const OpenGround::Corner *to = next.lookup_ptr(at);
    good = to != nullptr;
    if (good) {
      out.ring.append(OpenGround::Corner{at, to->at_edge});
      at = to->vertex;
      good = at != start || int(out.ring.size()) == count;
    }
  }
  if (!good || count == 0) {
    why = "the road doesn't cross the tile in one piece";
    return false;
  }
  return true;
}

} // namespace ubertopo::road
