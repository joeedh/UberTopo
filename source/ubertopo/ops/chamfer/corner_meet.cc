#include "ubertopo/ops/chamfer/corner_meet.h"

#include <algorithm>

namespace ubertopo::ops::corner_detail {

namespace {

/** Three planes whose normals span less than this have no common point that can be computed. */
constexpr double kLeastSpan = 1e-9;
/** A point this close to a plane lies on it. */
constexpr double kOnPlane = 1e-12;

bool on_plane(const Plane &p, V3 at)
{
  return std::fabs(p.height(at)) <= kOnPlane * std::max({1.0, std::fabs(at.x), std::fabs(at.y), std::fabs(at.z)});
}

} // namespace

Vector<EndPlane> list_end_planes(const Ring &ring)
{
  /* faces first, so that a plane has the same name whichever edges are selected */
  Vector<EndPlane> all;
  for (const bool edges : {false, true}) {
    const int from = int(all.size());
    for (int p = 0; p < ring.size(); p++) {
      const RingPlane &r = ring.planes[p];
      if (r.name.is_chamfer() != edges || r.plane.rim) {
        continue;
      }
      const V3 n = edges ? ring.rays[p].dir : r.plane.n;
      all.append({make_plane(n, 0), {r.name.id, edges ? CornerPlaneKind::EndAlongEdge : CornerPlaneKind::EndLikeFace}});
      all.append({make_plane(-1.0 * n, 0),
                  {r.name.id, edges ? CornerPlaneKind::EndAgainstEdge : CornerPlaneKind::EndAgainstFace}});
    }
    std::sort(all.data() + from, all.data() + all.size(), [](const EndPlane &a, const EndPlane &b) {
      return a.name.kind != b.name.kind ? a.name.kind < b.name.kind : a.name.id < b.name.id;
    });
  }
  Vector<EndPlane> out;
  for (const EndPlane &e : all) {
    bool known = false;
    for (const EndPlane &o : out) {
      known = known || (dot(e.plane.n, o.plane.n) > 0 && length(cross(e.plane.n, o.plane.n)) <= 1e-9);
    }
    if (!known) {
      out.append(e);
    }
  }
  return out;
}

std::optional<Meeting> meet_planes(const Plane &a, const Plane &b, const Plane &c)
{
  const V3 bc = cross(b.n, c.n);
  const double span = dot(a.n, bc);
  if (std::fabs(span) <= kLeastSpan) {
    return {};
  }
  const V3 at = (1 / span) * (a.d * bc + b.d * cross(c.n, a.n) + c.d * cross(a.n, b.n));
  return Meeting{{&a, &b, &c}, std::fabs(span), at};
}

void merge_meetings(const Ring &ring, const Vector<Meeting> &all, Points &points, Vector<int> &ids)
{
  Vector<int> order;
  for (int i = 0; i < int(all.size()); i++) {
    order.append(i);
  }
  std::stable_sort(order.data(), order.data() + order.size(), [&](int a, int b) { return all[a].span > all[b].span; });
  ids.resize(all.size());
  for (const int i : order) {
    const Meeting &m = all[i];
    int id = -1;
    for (int q = 0; q < int(points.at.size()) && id < 0; q++) {
      const V3 at = points.at[q];
      if (points.same(ring, at, m.at) ||
          (on_plane(*m.plane[0], at) && on_plane(*m.plane[1], at) && on_plane(*m.plane[2], at)))
      {
        id = q;
      }
    }
    if (id < 0) {
      id = int(points.at.size());
      points.at.append(m.at);
    }
    ids[i] = id;
  }
}

Meetings::Meetings(const Ring &ring, const Vector<EndPlane> &ends) : n_(ring.size())
{
  const int n = n_, count = int(ends.size());
  in_ring_.resize(n * n * n);
  with_end_.resize(count * n * n);
  std::fill(in_ring_.data(), in_ring_.data() + in_ring_.size(), -1);
  std::fill(with_end_.data(), with_end_.data() + with_end_.size(), -1);
  Vector<Meeting> all;
  Vector<int *> slots;
  for (int i = 0; i < n; i++) {
    for (int j = i + 1; j < n; j++) {
      const Plane &a = ring.planes[i].plane, &b = ring.planes[j].plane;
      for (int k = j + 1; k < n; k++) {
        if (const std::optional<Meeting> m = meet_planes(a, b, ring.planes[k].plane)) {
          all.append(*m);
          slots.append(&in_ring_[(i * n + j) * n + k]);
        }
      }
      for (int e = 0; e < count; e++) {
        if (const std::optional<Meeting> m = meet_planes(a, b, ends[e].plane)) {
          all.append(*m);
          slots.append(&with_end_[(e * n + i) * n + j]);
        }
      }
    }
  }
  Vector<int> ids;
  merge_meetings(ring, all, points_, ids);
  for (int m = 0; m < int(all.size()); m++) {
    *slots[m] = ids[m];
  }
  for (int e = 0; e < count; e++) {
    for (int i = 0; i < n; i++) {
      for (int j = 0; j < i; j++) {
        with_end_[(e * n + i) * n + j] = with_end_[(e * n + j) * n + i];
      }
    }
  }
  merged_ = points_.at.size() < all.size();
}

int Meetings::of(int i, int j, int k) const
{
  int p[3] = {i, j, k};
  std::sort(p, p + 3);
  return in_ring_[(p[0] * n_ + p[1]) * n_ + p[2]];
}

} // namespace ubertopo::ops::corner_detail
