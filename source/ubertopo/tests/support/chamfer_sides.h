#pragma once

/* Which face is side A of each chamfer, and which one it follows, by the rules as chamfer.h states them. This looks only at
 * places and ids, and uses nothing of the operator.
 *
 * Two edges in one line are one straight edge if exactly two planes meet at the vertex between them. All edges of such a line
 * have the same side A, and the areas of all faces that touch it count for the face that they follow.
 *
 * The faces around a vertex on the rim of a sheet leave a gap. It counts as one more plane, through both rim edges, so a line can
 * go on along a rim. There it has a face on one side only. Such a part is never chamfered and has no side A of its own.
 *
 * If several fans touch in a vertex, a line only sees the one that it goes through, and it goes on only if a chamfer ends in
 * that fan. */

#include <algorithm>
#include <array>

#include "chamfer_picture.h"

namespace chamfer_test {

/* The direction from an edge into one of its faces, square to the edge, and whether the face is on the left when walking
 * along the edge from its first end, seen from the face's front. */
struct Inwards {
  D3 dir{0, 0, 0};
  bool left = false;
};
inline Inwards into_face(const FaceShape &f, const EdgeShape &e)
{
  for (const auto &loop : f.loops) {
    for (size_t c = 0; c < loop.size(); c++) {
      const D3 &p = loop[c], &q = loop[(c + 1) % loop.size()];
      if ((p == e.at[0] && q == e.at[1]) || (p == e.at[1] && q == e.at[0])) {
        return {unit(cross(unit(f.normal), sub(q, p))), p == e.at[0]};
      }
    }
  }
  return {};
}

/* Faces by id. */
struct EdgeRules {
  PersistentId side_a, follows;
};

/* How far rounding can have tilted a face. */
template <geom::CoordType C> double tilt_of(const FaceShape &f)
{
  double around = 0;
  for (const auto &loop : f.loops) {
    for (size_t i = 0; i < loop.size(); i++) {
      around += len(sub(loop[(i + 1) % loop.size()], loop[i]));
    }
  }
  return slack<C>() * around / len(f.normal);
}

/* What to assume where rounding decides whether two faces are in one plane, or which side of a line is larger. A result is
 * right if it fits one of the assumptions. GapApart is TwoPlanes, and the gap at a straight rim isn't in the plane of the faces
 * beside it either. */
enum class Doubt { SamePlane, TwoPlanes, GapApart };
constexpr Doubt kDoubts[] = {Doubt::SamePlane, Doubt::TwoPlanes, Doubt::GapApart};

template <geom::CoordType C> class Expected {
public:
  /* @p side_a are the ids of ChamferEdge::side_a */
  Expected(const Picture &body, const std::vector<ChamferEdge> &edges, const std::vector<PersistentId> &edge_ids,
           const std::vector<PersistentId> &side_a, Doubt doubt)
      : body_(body), doubt_(doubt), fans_(body)
  {
    std::map<PersistentId, size_t> input;
    for (size_t i = 0; i < edge_ids.size(); i++) {
      input[edge_ids[i]] = i;
    }
    chamfered_.insert(edge_ids.begin(), edge_ids.end());
    for (const auto &[id, first] : input) {
      if (!rules_.count(id)) {
        use(walk(id), input, edges, side_a);
      }
    }
  }

  const EdgeRules &of(PersistentId edge) const
  {
    return rules_.at(edge);
  }
  bool in_straight_edge(PersistentId vertex, const Fan &fan) const
  {
    return meeting(vertex, fan).straight;
  }

private:
  /* The faces on both sides of a line, and its edges with their own face on each side. At a rim, that is no id. */
  struct Line {
    std::set<PersistentId> side[2];
    std::map<PersistentId, std::array<PersistentId, 2>> parts;
  };
  struct Meeting {
    bool straight = false;
    PersistentId part[2];
    std::map<PersistentId, int> group; /* of each face: 0 or 1. The gap at a rim has no id */
  };

  const Picture &body_;
  Doubt doubt_;
  Fans fans_;
  std::set<PersistentId> chamfered_;
  std::map<PersistentId, EdgeRules> rules_;

  double tilt(PersistentId face) const
  {
    return tilt_of<C>(body_.faces.at(face));
  }

  Meeting meeting(PersistentId vertex, const Fan &fan) const
  {
    Meeting out;
    for (const Fan &f : fans_.at(vertex)) {
      if (f.faces.empty()) {
        return out; /* an edge without faces, which stops the operator */
      }
    }
    std::map<PersistentId, PersistentId> root; /* faces that lie in one plane, edge by edge */
    const auto find = [&](PersistentId f) {
      while (!(root.at(f) == f)) {
        f = root.at(f);
      }
      return f;
    };
    /* The operator has one limit for all faces at the vertex, which depends on the face that rounding can have tilted most. A
     * narrow face there can make two others one plane. */
    double most = 0;
    for (const PersistentId &f : fan.faces) {
      most = std::max(most, tilt(f));
    }
    const std::set<PersistentId> &edges = fan.edges;
    std::vector<const EdgeShape *> rim;
    for (const PersistentId &id : edges) {
      const EdgeShape &e = body_.edges.at(id);
      if (e.faces.size() == 1) {
        rim.push_back(&e);
        root.emplace(e.faces[0], e.faces[0]);
        continue;
      }
      if (e.faces.size() != 2) {
        return out;
      }
      for (const PersistentId &f : e.faces) {
        root.emplace(f, f);
      }
      /* two faces are one plane if they go away from the edge in opposite directions */
      const D3 a = into_face(body_.faces.at(e.faces[0]), e).dir, b = into_face(body_.faces.at(e.faces[1]), e).dir;
      const double bend = len(plus(a, b));
      /* The operator cannot detect rounding in an exactly flat face. Every triangle is rounded. */
      double seen = 0;
      for (const PersistentId &f : e.faces) {
        seen += flat_exactly(f) ? 0 : tilt(f);
      }
      const bool same = bend <= std::max(1e-9, seen);
      const bool unsure = bend < std::max(10 * most, std::is_same_v<C, float> ? 2e-4 : 0);
      if (same || (unsure && doubt_ == Doubt::SamePlane)) {
        root[find(e.faces[0])] = find(e.faces[1]);
      }
    }
    if (!rim.empty()) {
      if (rim.size() != 2) {
        return out;
      }
      const PersistentId gap = ident::kNoId;
      root.emplace(gap, gap);
      for (size_t i = 0; i < 2; i++) {
        if (gap_in_plane(vertex, *rim[i], *rim[1 - i])) {
          root[find(gap)] = find(rim[i]->faces[0]);
        }
      }
    }
    std::map<PersistentId, int> number;
    for (const auto &[f, x] : root) {
      out.group[f] = number.emplace(find(f), int(number.size())).first->second;
    }
    std::vector<PersistentId> between;
    for (const PersistentId &id : edges) {
      const EdgeShape &e = body_.edges.at(id);
      if (out.group.at(e.faces[0]) != out.group.at(e.faces.size() == 2 ? e.faces[1] : ident::kNoId)) {
        between.push_back(id);
      }
    }
    if (number.size() == 2 && between.size() == 2 && edges.size() == root.size()) {
      out.straight = true;
      out.part[0] = between[0];
      out.part[1] = between[1];
    }
    return out;
  }

  /* Whether the gap between two rim edges lies in the plane of @p own's face. It does if @p other lies in it. The test
   * gives no answer when both edges lie on one line. Then the gap is on the other side of the line than the faces
   * beside it, so it is in the plane of either only if both are in one plane. */
  bool gap_in_plane(PersistentId vertex, const EdgeShape &own, const EdgeShape &other) const
  {
    const auto away = [&](const EdgeShape &e) { return sub(e.at[e.ends[0] == vertex ? 1 : 0], e.at[e.ends[0] == vertex ? 0 : 1]); };
    const D3 a = away(own), b = away(other);
    const FaceShape &f = body_.faces.at(own.faces[0]), &g = body_.faces.at(other.faces[0]);
    const double bend = len(cross(unit(a), unit(b))), rounded = slack<C>() * (1 / len(a) + 1 / len(b));
    if (bend <= std::max(1e-9, 2 * rounded)) {
      const double tilts = tilt(own.faces[0]) + tilt(other.faces[0]);
      const double apart = len(sub(into_face(f, own).dir, into_face(g, other).dir));
      return apart <= 1e-9 || (doubt_ != Doubt::GapApart && apart <= 5 * tilts);
    }
    const double off = std::fabs(dot(unit(f.normal), unit(b))) / bend, rounding = (tilt(own.faces[0]) + rounded) / bend;
    return off <= 1e-9 || (doubt_ == Doubt::SamePlane && off <= 5 * rounding);
  }

  /* Lattice input keeps every number in this code a whole number below 2^53. */
  bool flat_exactly(PersistentId face) const
  {
    if (!std::is_same_v<C, geom::Lattice>) {
      return false;
    }
    std::vector<D3> from_first;
    const FaceShape &f = body_.faces.at(face);
    for (const auto &loop : f.loops) {
      for (const D3 &p : loop) {
        const D3 d = sub(p, f.point);
        from_first.push_back({d[0] * unit_of<C>(), d[1] * unit_of<C>(), d[2] * unit_of<C>()});
      }
    }
    D3 n{0, 0, 0};
    for (size_t i = 2; i < from_first.size() && dot(n, n) == 0; i++) {
      n = cross(from_first[i - 1], from_first[i]);
    }
    return std::all_of(from_first.begin(), from_first.end(), [&](const D3 &d) { return dot(n, d) == 0; });
  }

  Line walk(PersistentId start) const
  {
    Line line;
    const EdgeShape &first = body_.edges.at(start);
    if (first.faces.size() != 2) {
      return line;
    }
    line.parts[start] = {first.faces[0], first.faces[1]};
    line.side[0].insert(first.faces[0]);
    line.side[1].insert(first.faces[1]);
    for (PersistentId v : first.ends) {
      PersistentId at = start;
      while (true) {
        const Fan &fan = fans_.with(v, at);
        const bool ends_here = std::any_of(fan.edges.begin(), fan.edges.end(), [&](const PersistentId &e) { return chamfered_.count(e) > 0; });
        if (fans_.at(v).size() > 1 && !ends_here) {
          break;
        }
        const Meeting m = meeting(v, fan);
        if (!m.straight || !(m.part[0] == at || m.part[1] == at)) {
          break;
        }
        const PersistentId next = m.part[m.part[0] == at ? 1 : 0];
        if (line.parts.count(next)) {
          break;
        }
        const int zero = m.group.at(line.parts.at(at)[0]); /* the group that is side 0 */
        for (const auto &[f, g] : m.group) {
          if (!(f == ident::kNoId)) {
            line.side[g == zero ? 0 : 1].insert(f);
          }
        }
        const EdgeShape &e = body_.edges.at(next);
        const PersistentId beside[2] = {e.faces[0], e.faces.size() == 2 ? e.faces[1] : ident::kNoId};
        const bool swap = m.group.at(beside[0]) != zero;
        line.parts[next] = {beside[swap], beside[!swap]};
        v = e.ends[e.ends[0] == v ? 1 : 0];
        at = next;
      }
    }
    return line;
  }

  void use(const Line &line, const std::map<PersistentId, size_t> &input, const std::vector<ChamferEdge> &edges,
           const std::vector<PersistentId> &side_a)
  {
    using From = ops::ChamferMaterial::From;
    /* the first edge with a named side A decides, or else the first edge of all */
    int a = -1;
    for (const auto &[id, faces] : line.parts) {
      const auto it = input.find(id);
      if (a < 0 && it != input.end() && !(side_a[it->second] == ident::kNoId)) {
        a = side_a[it->second] == faces[0] ? 0 : 1;
      }
    }
    for (const auto &[id, faces] : line.parts) {
      if (a < 0 && body_.edges.at(id).faces.size() == 2) {
        /* Seen from outside, the face with the smaller id is on the left, or else the other one is. The code treats the
         * front of the smaller-id face as outside if only the back side is solid, or if solidity is unknown. */
        const int smaller = faces[0] < faces[1] ? 0 : 1;
        const FaceShape &f = body_.faces.at(faces[size_t(smaller)]);
        const bool from_behind = f.solid_in_front && !f.solid_behind;
        a = into_face(f, body_.edges.at(id)).left != from_behind ? smaller : 1 - smaller;
      }
    }
    double area[2] = {0, 0};
    for (int s = 0; s < 2; s++) {
      for (const PersistentId &f : line.side[s]) {
        area[s] += len(body_.faces.at(f).normal) / 2;
      }
    }
    const double more = area[0] - area[1], close = 1e-9 * std::max(area[0], area[1]);
    const double limit = doubt_ == Doubt::SamePlane ? 1.1 * close : 0.9 * close;
    const int larger = std::fabs(more) > limit ? (more > 0 ? 0 : 1) : *line.side[0].begin() < *line.side[1].begin() ? 0 : 1;
    for (const auto &[id, faces] : line.parts) {
      const auto it = input.find(id);
      if (it == input.end()) {
        continue;
      }
      const PersistentId named = side_a[it->second];
      const int own = named == ident::kNoId ? a : named == faces[0] ? 0 : 1;
      const auto &material = edges[it->second].material;
      const From from = material ? material->from : From::Automatic;
      rules_[id] = {faces[size_t(own)],
                    faces[size_t(from == From::SideA ? own : from == From::SideB ? 1 - own : larger)]};
    }
  }
};

} // namespace chamfer_test
