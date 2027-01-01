#pragma once

/* The work of place_corridor(): it takes the ground apart and adds faces to the parts of a new body. Its functions are
 * in place_corridor.cc, in walls.cc for the ends of the gaps, and in ground_beside.cc. */

#include "ubertopo/gen/road/place/road_net.h"

#include "litestl/util/map.h"

#include <algorithm>

namespace ubertopo::road {

using litestl::util::Map;
using proc::view;

/* Names, before they are sorted. */
class Names {
public:
  uint32_t number(std::string_view name)
  {
    for (int i = 0; i < int(names_.size()); i++) {
      if (view(names_[i]) == name) {
        return uint32_t(i);
      }
    }
    names_.append(proc::make_string(name));
    return uint32_t(names_.size()) - 1;
  }
  /* Gives the sorted list, and the place in it by number. */
  Vector<uint32_t> sort(Vector<string, 1> &out) const
  {
    Vector<uint32_t> order, place;
    for (uint32_t i = 0; i < names_.size(); i++) {
      order.append(i);
      place.append(0);
    }
    std::sort(order.begin(), order.end(),
              [&](uint32_t a, uint32_t b) { return view(names_[int(a)]) < view(names_[int(b)]); });
    for (int i = 0; i < int(order.size()); i++) {
      place[int(order[i])] = uint32_t(i);
      out.append(names_[int(order[i])]);
    }
    return place;
  }

private:
  Vector<string> names_;
};

/* A stretch of the road that is left out. */
struct OpenPiece {
  int piece = 0;
  /* The lower corners of the walls, where the piece begins (0) and ends (1), by border. At the foot of a slope the
   * road's corner serves as the lower corner. */
  Vector<uint32_t> low[2];
};

class Placing {
public:
  Placing(Ground &ground, const Corridor &corridor, PlaceIds &ids, PlacedRoad &out)
      : ground_(ground), edge_(ground.edge()), c_(corridor), ids_(ids), out_(out), parts_(out.parts),
        net_(corridor, ids, out.parts)
  {
  }
  bool run(string &why);

private:
  static uint64_t key(uint32_t a, uint32_t b)
  {
    return uint64_t(a) << 32 | b;
  }
  static uint64_t either_key(uint32_t a, uint32_t b)
  {
    return key(std::min(a, b), std::max(a, b));
  }
  uint32_t keep_vertex(uint32_t old);
  void keep_edge(uint32_t from, uint32_t to);

  /* ---- Faces ---- */

  /* The next corner of the loop that is being made. */
  void add_corner(uint32_t vertex, curves::attr::PoolRef line = curves::attr::PoolRef())
  {
    parts_.corners.append(vertex);
    parts_.lines.append(line);
  }
  void close_loop();
  /* It gets the loops that were closed since the last face, and the corners added since then as one more. */
  void add_face(shape::BodyParts::Face face, std::string_view face_class, std::string_view material, int old);
  void add_made(PlacedFace made, curves::attr::PoolRef surface);
  void keep_face(uint32_t old);
  void add_blocks(const OpenGround &open);

  /* ---- The road ---- */

  /* What a face on one strip is called. */
  PlacedFace face_of(int strip, const char *slope, const char *lane, const Station &station);
  void add_pieces();
  bool add_walls(string &why);
  bool add_low_corners(OpenPiece &open, int end, string &why);
  void add_wall(const OpenPiece &open, int end, int strip);

  /* ---- The ground beside it ---- */

  bool walk(const OpenGround &open, uint32_t from, uint32_t to, Vector<uint32_t> &out) const;
  bool lay_edge(uint32_t from, uint32_t to, string &why);
  bool follow_tile(const OpenGround &open, uint32_t from, uint32_t to, string &why);
  void follow_foot(int side, int first, int last);
  void follow_wall(const OpenPiece &open, int end);
  void add_ground(const char *key, int foot);
  bool close_side(const OpenGround &open, int side, string &why);
  bool close_around_gaps(const OpenGround &open, string &why);

  /* ---- The rest ---- */

  bool add_sides(string &why);
  bool check_area(string &why) const;
  bool add_columns(string &why);

  Place place(uint32_t vertex) const
  {
    const auto &p = parts_.vertices[int(vertex)].at;
    return {double(p[0].raw), double(p[1].raw)};
  }

  Ground &ground_;
  const TileEdge edge_;
  const Corridor &c_;
  PlaceIds &ids_;
  PlacedRoad &out_;
  shape::BodyParts &parts_;
  RoadNet net_;
  Names classes_, materials_;
  /* by vertex and by edge of the ground */
  Vector<uint32_t> new_vertex_;
  Map<uint64_t, uint32_t> old_edges_;
  Vector<uint8_t> has_edge_;
  /* by face: which one of the ground it was, or -1 */
  Vector<int> old_face_;
  /* of the next face: how many loops are closed, and where the open one begins */
  uint32_t loops_ = 0, loop_start_ = 0;
  /* along the road */
  Vector<OpenPiece> open_;
  static constexpr uint32_t kNew = UINT32_MAX;
};

} // namespace ubertopo::road
