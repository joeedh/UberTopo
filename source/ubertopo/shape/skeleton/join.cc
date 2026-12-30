/* What happens when corners and sides meet. All that is at one place is joined at once: outlines with right angles need
 * that, because many things happen together there. */

#include "ubertopo/shape/skeleton/wavefront.h"

#include <algorithm>

namespace ubertopo::shape {

struct Wavefront::Places {
  /* by place */
  Vector<PlaneVector> at;
  Vector<int> corners;
  /* whether something met there, and the node, or -1 as long as there is none */
  Vector<char> met;
  Vector<int> node;
  /* by corner, ring by ring: its place */
  Vector<int> of_corner;
};

/* A corner belongs to the place of one that is close to it in x, if that place is near enough. */
Wavefront::Places Wavefront::find_places() const
{
  Vector<PlaneVector> corners;
  for (const Vector<MovingCorner> &ring : rings) {
    for (const MovingCorner &c : ring) {
      corners.append(c.at);
    }
  }
  const int size = int(corners.size());
  Vector<int> order;
  Places out;
  for (int i = 0; i < size; i++) {
    order.append(i);
    out.of_corner.append(-1);
  }
  std::sort(order.begin(), order.end(), [&](int a, int b) {
    return corners[a].x != corners[b].x ? corners[a].x < corners[b].x : a < b;
  });
  for (int i = 0; i < size; i++) {
    const int corner = order[i];
    int &place = out.of_corner[corner];
    for (int j = i - 1; j >= 0 && corners[corner].x - corners[order[j]].x <= 2 * tolerance_; j--) {
      const int other = out.of_corner[order[j]];
      if (length(corners[corner] - out.at[other]) <= 2 * tolerance_) {
        place = other;
        out.corners[other]++;
        break;
      }
    }
    if (place < 0) {
      place = int(out.at.size());
      out.at.append(corners[corner]);
      out.corners.append(1);
    }
  }
  for (const int count : out.corners) {
    out.met.append(count > 1);
    out.node.append(-1);
  }
  return out;
}

/* The sides as pieces between places. One that has a place on it is cut there. */
Vector<Wavefront::Piece> Wavefront::cut_sides(Places &places) const
{
  struct Cut {
    double along;
    int place;
  };
  Vector<Piece> pieces;
  int first = 0;
  for (const Vector<MovingCorner> &ring : rings) {
    const int size = int(ring.size());
    for (int i = 0; i < size; i++) {
      const int from = places.of_corner[first + i], to = places.of_corner[first + (i + 1) % size];
      const int side = ring[i].out;
      if (from == to) {
        continue;
      }
      const PlaneVector start = places.at[from], along = directions[side];
      const double end = dot(places.at[to] - start, along);
      Vector<Cut> cuts;
      for (int place = 0; place < int(places.at.size()); place++) {
        const PlaneVector offset = places.at[place] - start;
        if (place == from || place == to || std::fabs(dot(offset, normals[side])) > 2 * tolerance_) {
          continue;
        }
        const double at = dot(offset, along);
        if (at > 0 && at < end) {
          cuts.append(Cut{at, place});
          places.met[place] = true;
        }
      }
      std::sort(cuts.begin(), cuts.end(), [](const Cut &a, const Cut &b) {
        return a.along != b.along ? a.along < b.along : a.place < b.place;
      });
      int last = from;
      for (const Cut &cut : cuts) {
        pieces.append(Piece{last, cut.place, side});
        last = cut.place;
      }
      pieces.append(Piece{last, to, side});
    }
    first += size;
  }
  return pieces;
}

/* Two pieces that lie on each other, one there and one back, are a ridge. They are taken out: their side becomes -1. */
void Wavefront::take_ridges(Places &places, Vector<Piece> &pieces)
{
  const auto node = [&](int place) {
    if (places.node[place] < 0) {
      places.node[place] = add_node(places.at[place]);
    }
    places.met[place] = true;
    return places.node[place];
  };
  for (Piece &a : pieces) {
    if (a.side < 0) {
      continue;
    }
    for (Piece &b : pieces) {
      if (b.side >= 0 && b.from == a.to && b.to == a.from) {
        const int from = node(a.from), to = node(a.to);
        edges.append(FaceEdge{a.side, to, from});
        edges.append(FaceEdge{b.side, from, to});
        a.side = b.side = -1;
        break;
      }
    }
  }
}

/* Whether, turning left from @p start, @p a comes before @p b. The direction of @p start itself comes last: a turn by
 * less than 1e-9 counts as a full one. All three have the length 1. */
static bool comes_first(PlaneVector start, PlaneVector a, PlaneVector b)
{
  const auto beyond_half = [&](PlaneVector v) {
    const double left = cross(start, v);
    return !(dot(start, v) < 0 ? left >= 0 : left >= 1e-9);
  };
  const bool a_beyond = beyond_half(a), b_beyond = beyond_half(b);
  return a_beyond != b_beyond ? b_beyond : cross(a, b) > 0;
}

/* The piece that follows each piece: at its end, the next one around what lies on its left. */
bool Wavefront::find_next(const Places &places, const Vector<Piece> &pieces, Vector<int> &next, const char *&why) const
{
  const int count = int(places.at.size());
  Vector<Vector<int>> ins, outs;
  ins.resize(count);
  outs.resize(count);
  for (int i = 0; i < int(pieces.size()); i++) {
    next.append(-1);
    if (pieces[i].side >= 0) {
      outs[pieces[i].from].append(i);
      ins[pieces[i].to].append(i);
    }
  }
  for (int place = 0; place < count; place++) {
    if (ins[place].size() != outs[place].size()) {
      why = "a place has more sides that end than sides that start";
      return false;
    }
    for (const int out : outs[place]) {
      const PlaneVector start = directions[pieces[out].side];
      const auto back = [&](int piece) { return directions[pieces[piece].side] * -1; };
      int found = ins[place][0];
      for (const int in : ins[place]) {
        if (comes_first(start, back(in), back(found))) {
          found = in;
        }
      }
      if (next[found] >= 0) {
        why = "two sides follow the same side";
        return false;
      }
      next[found] = out;
    }
  }
  return true;
}

bool Wavefront::join(const char *&why)
{
  Places places = find_places();
  Vector<Piece> pieces = cut_sides(places);
  take_ridges(places, pieces);

  const auto node = [&](int place) {
    if (places.node[place] < 0) {
      places.node[place] = add_node(places.at[place]);
    }
    return places.node[place];
  };
  /* where nothing met there is one corner, which goes on */
  Vector<MovingCorner> goes_on;
  goes_on.resize(places.at.size());
  int corner = 0;
  for (const Vector<MovingCorner> &ring : rings) {
    for (const MovingCorner &c : ring) {
      const int place = places.of_corner[corner++];
      if (places.met[place]) {
        end_path(c, node(place));
      }
      else {
        goes_on[place] = c;
      }
    }
  }

  Vector<int> next;
  if (!find_next(places, pieces, next, why)) {
    return false;
  }
  Vector<Vector<MovingCorner>> made;
  Vector<char> seen;
  seen.resize(pieces.size());
  std::fill(seen.begin(), seen.end(), char(0));
  for (int start = 0; start < int(pieces.size()); start++) {
    if (pieces[start].side < 0 || seen[start]) {
      continue;
    }
    Vector<MovingCorner> ring;
    int at = start;
    do {
      seen[at] = true;
      const int place = pieces[at].to, in = pieces[at].side, out = pieces[next[at]].side;
      if (!places.met[place]) {
        ring.append(goes_on[place]);
      }
      else if (in != out) {
        ring.append(MovingCorner{places.at[place], speed(in, out), in, out, node(place)});
      }
      at = next[at];
    } while (!seen[at]);
    if (ring.size() < 3) {
      why = "a ring has fewer than three corners";
      return false;
    }
    made.append(std::move(ring));
  }
  rings = std::move(made);
  return true;
}

} // namespace ubertopo::shape
