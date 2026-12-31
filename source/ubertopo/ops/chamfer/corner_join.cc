#include "ubertopo/ops/chamfer/corner_join.h"

#include <map>

namespace ubertopo::ops::chamfer_detail {

namespace {

template <typename T> void add_all(litestl::util::Vector<T> &to, const litestl::util::Vector<T> &from)
{
  for (const T &x : from) {
    to.append(x);
  }
  std::sort(to.begin(), to.end());
  to.resize(size_t(std::unique(to.begin(), to.end()) - to.begin()));
}

/** Renumbers the points of an outline and leaves out sides of no length. False if it comes back to a point. */
bool renumber(litestl::util::Vector<uint32_t> &list, const std::vector<uint32_t> &now, bool closed)
{
  std::vector<uint32_t> kept;
  for (const uint32_t i : list) {
    if (kept.empty() || kept.back() != now[i]) {
      kept.push_back(now[i]);
    }
  }
  while (closed && kept.size() > 1 && kept.front() == kept.back()) {
    kept.pop_back();
  }
  list.clear();
  for (const uint32_t i : kept) {
    list.append(i);
  }
  std::sort(kept.begin(), kept.end());
  return std::unique(kept.begin(), kept.end()) == kept.end();
}

} // namespace

bool join_points(CornerWay &way, const std::vector<uint32_t> &place, std::vector<uint32_t> &now)
{
  const uint32_t n = uint32_t(place.size());
  std::vector<uint32_t> to(n);
  for (uint32_t i = 0; i < n; i++) {
    to[i] = i;
  }
  const auto root = [&](uint32_t i) {
    while (to[i] != i) {
      i = to[i];
    }
    return i;
  };
  for (const CornerWay::Edge &e : way.new_edges) {
    const uint32_t a = root(e.a), b = root(e.b);
    if (a != b && place[a] == place[b]) {
      to[std::max(a, b)] = std::min(a, b);
    }
  }
  for (uint32_t i = 0; i < n; i++) {
    for (uint32_t j = 0; j < i; j++) {
      if (place[i] == place[j] && root(i) != root(j)) {
        return false;
      }
    }
  }

  CornerWay out = way;
  out.points.clear();
  now.assign(n, 0);
  for (uint32_t i = 0; i < n; i++) {
    if (root(i) == i) {
      now[i] = uint32_t(out.points.size());
      out.points.append(way.points[i]);
      continue;
    }
    now[i] = now[root(i)]; /* the root has the smallest index */
    add_all(out.points[now[i]].planes, way.points[i].planes);
    add_all(out.points[now[i]].rays, way.points[i].rays);
  }
  if (out.points.size() == n) {
    return true;
  }

  for (auto *lists : {&out.faces, &out.chamfers}) {
    for (auto &list : *lists) {
      if (!renumber(list, now, false)) {
        return false;
      }
    }
  }
  if (!renumber(out.end, now, true)) {
    return false;
  }
  const bool end_gone = way.end.size() != 0 && out.end.size() < 3;
  if (end_gone) {
    out.end.clear();
  }
  /* the new number of each face of the patch, or the old count for one that is gone */
  const uint32_t patches = uint32_t(way.patch.size());
  std::vector<uint32_t> number(patches, patches);
  out.patch.clear();
  for (uint32_t i = 0; i < patches; i++) {
    CornerWay::PatchFace f = way.patch[i];
    if (!renumber(f.outline, now, true)) {
      return false;
    }
    if (f.outline.size() > 2) {
      number[i] = uint32_t(out.patch.size());
      out.patch.append(f);
    }
  }
  const auto gone = [&](const CornerPlane &p) {
    return p.is_patch() ? number[p.number] == patches : end_gone && p == way.end_plane;
  };
  const auto renamed = [&](CornerPlane p) {
    p.number = p.is_patch() ? number[p.number] : p.number;
    return p;
  };
  if (patches != 0) {
    for (CornerWay::Point &p : out.points) {
      const litestl::util::Vector<CornerPlane> all = p.planes;
      p.planes.clear();
      for (const CornerPlane &plane : all) {
        if (!gone(plane)) {
          p.planes.append(renamed(plane)); /* still in order: the numbers don't change places */
        }
      }
    }
  }

  /* An edge beside a face that is gone falls together with another one of that face. The faces that remain at each pair of
   * points are then the two of one edge. */
  struct Sides {
    std::vector<CornerPlane> left, right; /* seen along `edge` */
    CornerWay::Edge edge;
  };
  std::vector<Sides> edges;
  std::map<std::pair<uint32_t, uint32_t>, size_t> at;
  for (CornerWay::Edge e : way.new_edges) {
    e.a = now[e.a], e.b = now[e.b];
    if (e.a == e.b) {
      continue;
    }
    const auto [it, isnew] = at.emplace(std::minmax(e.a, e.b), edges.size());
    if (isnew) {
      edges.push_back({{}, {}, e});
    }
    Sides &s = edges[it->second];
    const bool along = s.edge.a == e.a;
    if (!gone(e.left)) {
      (along ? s.left : s.right).push_back(renamed(e.left));
    }
    if (!gone(e.right)) {
      (along ? s.right : s.left).push_back(renamed(e.right));
    }
  }
  out.new_edges.clear();
  for (const Sides &s : edges) {
    if (s.left.empty() && s.right.empty()) {
      continue;
    }
    if (s.left.size() != 1 || s.right.size() != 1) {
      return false;
    }
    out.new_edges.append({s.edge.a, s.edge.b, s.left[0], s.right[0]});
  }
  way = std::move(out);
  return true;
}

} // namespace ubertopo::ops::chamfer_detail
