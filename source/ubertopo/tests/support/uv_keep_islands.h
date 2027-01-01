#pragma once

/* For test_uv_keep_islands.cc: bodies with seams, and a check of uv::keep_islands() after a chamfer. The islands come from
 * build_chart_set(), as an unwrap sees them, and the exception of the rule is worked out a second time in a slower way. */

#include <cstring>

#include "chamfer_bodies.h"
#include "chamfer_run.h"
#include "ubertopo/uv/chart/chart_set.h"
#include "ubertopo/uv/keep_islands.h"

namespace keep_islands_test {

using namespace chamfer_test;
using topo::NONE;

/* The chart of each face in an unwrap by seams. NONE if it leaves the face out. */
using Charts = std::map<PersistentId, uint32_t>;

template <geom::CoordType C> Charts charts(const topo::Complex<C> &k, std::string_view layout)
{
  uv::ChartSet cs;
  UT_CHECK(uv::build_chart_set<C>(k, layout, {}, cs) == uv::ChartBuildCode::Ok);
  Charts out;
  k.faces.for_each_live([&](uint32_t f) { out[k.face_id(FaceRef(f))] = cs.chart_of_face[int(f)]; });
  return out;
}
inline uint32_t count(const Charts &c)
{
  std::set<uint32_t> all;
  for (const auto &[id, x] : c) {
    all.insert(x);
  }
  all.erase(NONE);
  return uint32_t(all.size());
}

/* Two faces of @p a are together in @p b if, and only if, they are in @p a. Faces that only @p b has don't count. */
inline bool same_groups(const Charts &a, const Charts &b)
{
  std::map<uint32_t, uint32_t> there, back;
  for (const auto &[id, x] : a) {
    const auto it = b.find(id);
    if (it == b.end() || (x == NONE) != (it->second == NONE) || there.emplace(x, it->second).first->second != it->second ||
        back.emplace(it->second, x).first->second != x)
    {
      return false;
    }
  }
  return true;
}

/* uv::islands_of() in the same form. */
inline Charts listed(const topo::ComplexBase &k, const uv::Islands &islands)
{
  Charts out;
  k.faces.for_each_live([&](uint32_t f) { out[k.face_id(FaceRef(f))] = islands.find(k.face_id(FaceRef(f))); });
  return out;
}

struct Seam {
  bool is;
  double length;
  std::vector<PersistentId> faces;
};
template <geom::CoordType C> std::map<PersistentId, Seam> seams(const topo::Complex<C> &k, std::string_view layout)
{
  const uv::LayoutView v = uv::LayoutView::of(k, layout);
  std::map<PersistentId, Seam> out;
  k.edges.for_each_live([&](uint32_t e) {
    const auto ends = k.edge_verts(EdgeRef(e));
    const auto d = geom::to_double3<C>(k.pos(ends[1])) - geom::to_double3<C>(k.pos(ends[0]));
    Seam s{v.is_seam(e), d[0] * d[0] + d[1] * d[1] + d[2] * d[2], {}};
    k.for_each_radial(EdgeRef(e), [&](ident::CoedgeRef c) { s.faces.push_back(k.face_id(k.face_of(c))); });
    out[k.edge_id(EdgeRef(e))] = s;
  });
  return out;
}

template <geom::CoordType C> void set_seams(topo::Editor<C> &ed, std::string_view layout, const std::vector<uint32_t> &edges)
{
  const auto name = uv::UvFamily::column_name<"seam">(layout);
  const std::vector<uint8_t> ones(edges.size(), 1);
  if (!edges.empty()) {
    UT_CHECK(ed.set_attr_bulk(topo::Grp::Edges, uint32_t(ed.complex().edges.group().index_of(std::string_view(name))), edges,
                              ones) == EditCode::Ok);
  }
}

struct Sum {
  int layouts = 0, left_out = 0; /* layouts, and those with a face that an unwrap leaves out */
  int needed = 0;                /* without marks, two islands would be one */
  int cut_off = 0, cut_off_end = 0, cleared = 0;
};

/**
 * What is wrong after keep_islands(), or null.
 *
 * @p was has the charts before the edit, @p before and @p after the seams before and after keep_islands(), @p now the charts.
 * @p old_edges are those from before the edit. @p can_move has the new faces that can be cut off.
 */
inline const char *wrong(const Charts &was, const std::map<PersistentId, PersistentId> &follows,
                         const std::set<PersistentId> &old_edges, const std::set<PersistentId> &can_move,
                         const std::map<PersistentId, Seam> &before, const std::map<PersistentId, Seam> &after,
                         const Charts &now, Sum &sum)
{
  if (!same_groups(was, now)) {
    return "old faces are in other islands than before";
  }
  std::map<uint32_t, uint32_t> chart; /* now, by the chart before */
  std::set<uint32_t> with_old;
  for (const auto &[id, x] : was) {
    chart[x] = now.at(id);
    with_old.insert(now.at(id));
  }
  for (const auto &[id, x] : now) {
    if (!with_old.count(x)) {
      return "an island has only new faces";
    }
  }
  /* The islands that the faces should be in, with the exception: new faces move one group at a time, the one with the longest
   * edge first. */
  Charts want;
  for (const auto &[id, x] : now) {
    const auto f = follows.find(id);
    want[id] = chart.at(was.at(f == follows.end() ? id : f->second));
  }
  std::map<PersistentId, std::vector<std::pair<PersistentId, PersistentId>>> beside; /* by face: edges and faces */
  for (const auto &[id, e] : before) {
    if (e.faces.size() == 2 && now.at(e.faces[0]) != NONE && now.at(e.faces[1]) != NONE) {
      beside[e.faces[0]].push_back({id, e.faces[1]});
      beside[e.faces[1]].push_back({id, e.faces[0]});
    }
  }
  std::set<PersistentId> opened;
  for (;;) {
    std::set<PersistentId> reached;
    std::vector<PersistentId> todo;
    const auto reach = [&](const PersistentId &f) {
      if (reached.insert(f).second) {
        todo.push_back(f);
      }
    };
    for (const auto &[id, x] : was) {
      reach(id);
    }
    while (!todo.empty()) {
      const PersistentId f = todo.back();
      todo.pop_back();
      for (const auto &[e, g] : beside[f]) {
        if ((!before.at(e).is || opened.count(e)) && want.at(f) == want.at(g)) {
          reach(g);
        }
      }
    }
    if (reached.size() == now.size()) {
      break;
    }
    PersistentId best, moves, to;
    for (const auto &[id, x] : now) {
      if (reached.count(id)) {
        continue;
      }
      if (!can_move.count(id)) {
        return "a chamfer is cut off from the face it follows";
      }
      for (const auto &[e, g] : beside[id]) {
        if (reached.count(g) && (best == ident::kNoId || before.at(e).length > before.at(best).length ||
                                 (before.at(e).length == before.at(best).length && e < best)))
        {
          best = e, moves = id, to = g;
        }
      }
    }
    if (best == ident::kNoId) {
      return "a group of new faces has no way out";
    }
    /* all that are cut off together with it */
    const uint32_t from = want.at(moves);
    std::vector<PersistentId> group = {moves};
    want.at(moves) = want.at(to);
    while (!group.empty()) {
      const PersistentId f = group.back();
      group.pop_back();
      for (const auto &[e, g] : beside[f]) {
        if (!before.at(e).is && !reached.count(g) && want.at(g) == from && from != want.at(to)) {
          want.at(g) = want.at(to);
          group.push_back(g);
        }
      }
    }
    opened.insert(best);
    sum.cut_off_end++;
  }
  sum.cut_off += !opened.empty();
  if (want != now) {
    return "a new face is in the wrong island";
  }
  for (const auto &[id, e] : after) {
    const bool is = before.at(id).is;
    if (e.is == is) {
      continue;
    }
    if (old_edges.count(id)) {
      return "the mark of an old edge has changed";
    }
    if (e.is && (e.faces.size() != 2 || now.at(e.faces[0]) == now.at(e.faces[1]))) {
      return "a mark that divides nothing";
    }
    if (!e.is && !opened.count(id)) {
      return "a mark is gone";
    }
    sum.cleared += !e.is;
  }
  return nullptr;
}

/* Chamfers with the islands of all layouts kept, as the command does, and checks them. False if the chamfer is refused. */
template <geom::CoordType C>
bool chamfer_and_check(Body<C> &b, const ops::ChamferInput &in, const std::string &what, Sum &sum,
                       uv::KeptIslands *made = nullptr)
{
  const auto names = uv::layouts(b.k);
  std::vector<Charts> was;
  for (const auto &n : names) {
    was.push_back(charts<C>(b.k, std::string_view(n)));
  }
  std::set<PersistentId> old_edges;
  b.k.edges.for_each_live([&](uint32_t e) { old_edges.insert(b.k.edge_id(EdgeRef(e))); });

  std::vector<VertRef> ends;
  for (const ChamferEdge &e : in.edges) {
    for (const VertRef v : b.k.edge_verts(e.edge)) {
      ends.push_back(v);
    }
  }
  const auto around = uv::faces_around<C>(b.k, ends);
  const auto islands = uv::islands_of(b.k, {around.data(), around.size()});
  ops::ChamferResult r;
  if (ops::chamfer<C>(*b.ed, in, r) != EditCode::Ok) {
    return false;
  }
  std::vector<uv::NewFace> faces;
  std::vector<PersistentId> verts;
  std::map<PersistentId, PersistentId> follows;
  std::set<PersistentId> small;
  for (const auto &x : r.chamfers) {
    faces.push_back({x.face, x.follows});
  }
  for (const auto &c : r.corners) {
    verts.insert(verts.end(), c.verts.begin(), c.verts.end());
    for (const auto &x : c.closing) {
      faces.push_back({x.face, x.follows});
      small.insert(x.face);
    }
  }
  for (const uv::NewFace &f : faces) {
    follows[f.face] = f.follows;
  }
  std::vector<std::map<PersistentId, Seam>> before;
  for (size_t l = 0; l < was.size(); l++) {
    before.push_back(seams<C>(b.k, std::string_view(names[int(l)])));
    sum.needed += !same_groups(was[l], charts<C>(b.k, std::string_view(names[int(l)])));
  }
  const PersistentId h0 = content_hash(b.k);
  const uint32_t undo = b.j.undo_count(), columns = b.k.edges.group().column_count();
  uv::KeptIslands kept;
  UT_CHECK(uv::keep_islands<C>(*b.ed, {islands.data(), islands.size()}, faces, verts, kept) == EditCode::Ok);
  UT_CHECK(kept.missing == 0 && b.k.edges.group().column_count() == columns);
  UT_CHECK(b.j.undo_count() == undo + (kept.marked + kept.cleared > 0));
  uint32_t marked = 0, cleared = 0;
  const char *why = nullptr;
  for (size_t l = 0; l < was.size() && !why; l++) {
    const std::string_view name(names[int(l)]);
    const auto after = seams<C>(b.k, name);
    const Charts now = charts<C>(b.k, name);
    for (const auto &[id, e] : after) {
      marked += e.is && !before[l].at(id).is;
      cleared += !e.is && before[l].at(id).is;
    }
    why = wrong(was[l], follows, old_edges, small, before[l], after, now, sum);
    why = why ? why : !same_groups(now, listed(b.k, uv::islands_of(b.k, name))) ? "islands_of() and the charts" : nullptr;
    sum.layouts++;
    sum.left_out += std::any_of(was[l].begin(), was[l].end(), [](const auto &x) { return x.second == NONE; });
  }
  why = why ? why : marked != kept.marked || cleared != kept.cleared ? "the counts" : nullptr;
  if (why) {
    fprintf(stderr, "  %s: %s\n", what.c_str(), why);
    UT_CHECK(false);
  }
  if (b.j.undo_count() > undo) {
    UT_CHECK(b.ed->undo() == EditCode::Ok && content_hash(b.k) == h0 && b.ed->redo() == EditCode::Ok);
  }
  if (made) {
    *made = kept;
  }
  return true;
}

} // namespace keep_islands_test
