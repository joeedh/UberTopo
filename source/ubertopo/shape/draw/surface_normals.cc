#include "ubertopo/shape/draw/surface_normals.h"

#include "ubertopo/topo/coedge_pcurve.h"
#include "ubertopo/topo/face_mesh.h"
#include "ubertopo/topo/for_each_pulled.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

using curves::SurfaceEval;
using curves::Vec;
using litestl::attr::PoolRef;
using litestl::math::double3;
using Face = topo::TessFace<geom::Lattice>;

namespace {

/* A place on a road's surface: the station, and the distance to the left of the line. */
struct RoadPlace {
  double s = 0, t = 0;
};

/* Moves @p at to where the surface has the x and y of @p p, by Newton's method. Along the line and across it are at a
 * right angle, so it only fails if it starts far away. */
bool find_place(const SurfaceEval &surface, const double3 &p, RoadPlace &at)
{
  constexpr int kMost = 12;
  constexpr double kClose = 1e-3; /* steps */
  const curves::Interval all = surface.domain_u();
  for (int i = 0; i < kMost; i++) {
    Vec<3> d[3];
    surface.eval_piece(at.s, at.t, 1, d, 0);
    const double x = p[0] - d[0][0], y = p[1] - d[0][1];
    const double area = d[1][0] * d[2][1] - d[1][1] * d[2][0];
    if (!(area > 0)) {
      return false;
    }
    const double ds = (x * d[2][1] - y * d[2][0]) / area, dt = (d[1][0] * y - d[1][1] * x) / area;
    const double s = std::clamp(at.s + ds, all.lo, all.hi);
    /* a corner at the end of the surface can be rounded to a place beyond it */
    const bool done = std::fabs(s - at.s) < kClose && std::fabs(dt) < kClose;
    at.s = s;
    at.t += dt;
    if (done) {
      return std::isfinite(at.t);
    }
  }
  return false;
}

/* The place of the first corner, from the line of its coedge on the surface. */
bool first_place(const Body &body, const curves::SurfaceKindOps &kind, topo::CoedgeRef c, RoadPlace &at)
{
  topo::CoedgePcurve line;
  if (topo::coedge_pcurve(body.k, c, kind, line) != topo::PcurveRead::Ok) {
    return false;
  }
  const topo::EdgeRef e = body.k.edge_of(c);
  const bool along = body.k.edge_verts(e)[0] == body.k.start_vert(c);
  const auto range = body.k.edges.get<".e.range">()[e.i];
  double lambda = range[along ? 0 : 1];
  if (body.k.edges.get<".e.curve">()[e.i].none()) {
    lambda = along ? line.eval->domain().lo : line.eval->domain().hi;
  }
  Vec<2> p[1];
  line.eval->eval(lambda, 0, p);
  at = {p[0][0], p[0][1]};
  return true;
}

/* The strip of the surface that has the most of the face, by the middles of its triangles. */
int strip_of(const SurfaceEval &surface, const Face &face, const Vector<RoadPlace> &places)
{
  const int count = surface.piece_count();
  if (count == 1) {
    return 0;
  }
  Vector<double> area;
  area.resize(size_t(count));
  std::fill(area.begin(), area.end(), 0.0);
  for (const geom::Triangle &tri : face.tris) {
    const RoadPlace &a = places[int(tri[0])], &b = places[int(tri[1])], &c = places[int(tri[2])];
    const int strip = surface.piece_at((a.s + b.s + c.s) / 3, (a.t + b.t + c.t) / 3);
    area[std::clamp(strip, 0, count - 1)] += std::fabs((b.s - a.s) * (c.t - a.t) - (b.t - a.t) * (c.s - a.s));
  }
  return int(std::max_element(area.begin(), area.end()) - area.begin());
}

double3 normal_of(const Vec<3> &u, const Vec<3> &v, double up, const double3 &otherwise)
{
  const double3 n(up * (u[1] * v[2] - u[2] * v[1]), up * (u[2] * v[0] - u[0] * v[2]), up * (u[0] * v[1] - u[1] * v[0]));
  double3 unit;
  return topo::unit_normal(n, unit) ? unit : otherwise;
}

bool road_normals(const Body &body, const curves::SurfaceKindOps &kind, const SurfaceEval &surface, const Face &face,
                  const double3 &normal, Vector<double3> &out)
{
  if (face.coedges.empty() || face.pts.empty()) {
    return false;
  }
  RoadPlace at;
  if (!first_place(body, kind, topo::CoedgeRef(face.coedges[0]), at)) {
    return false;
  }
  Vector<RoadPlace> places;
  places.reserve_exact(face.pts.size());
  double sum = 0;
  for (const auto &corner : face.pts) {
    if (!find_place(surface, geom::to_double3<geom::Lattice>(corner), at)) {
      return false;
    }
    places.append(at);
    sum += at.s;
  }
  /* A height can bend at a station where faces end, so the surface is read a little inside the face. */
  constexpr double kInside = 2; /* steps, more than what a corner is rounded by */
  const double middle = sum / double(face.pts.size()), up = normal[2] < 0 ? -1 : 1;
  const int strip = strip_of(surface, face, places);
  for (const RoadPlace &p : places) {
    Vec<3> d[3];
    surface.eval_piece(p.s + std::clamp(middle - p.s, -kInside, kInside), p.t, 1, d, strip);
    out.append(normal_of(d[1], d[2], up, normal));
  }
  return true;
}

} // namespace

void PreparedSurfaces::prepare(const Body &body, std::span<const PoolRef> refs)
{
  for (const PoolRef ref : refs) {
    Prepared p;
    p.ref = ref;
    p.kind = curves::surface_kind_of(body.k.geom, ref);
    surfaces_.append(std::move(p));
  }
  /* one that is made of a road's line looks at the whole line */
  topo::for_each_pulled(int(surfaces_.size()), [&](int i) {
    Prepared &p = surfaces_[i];
    if (p.kind) {
      p.surface = curves::surface(body.k.geom, p.ref);
    }
  });
}

void PreparedSurfaces::normals(const Body &body, topo::FaceRef f, const Face &face, const double3 &normal,
                               Vector<double3> &out) const
{
  const PoolRef ref = body.k.faces.get<".f.surface">()[f.i];
  out.clear();
  for (const Prepared &p : surfaces_) {
    if (!(p.ref == ref) || !p.surface) {
      continue;
    }
    if (!p.kind->implicit_pcurves()) {
      if (road_normals(body, *p.kind, *p.surface, face, normal, out)) {
        return;
      }
      break;
    }
    const double up = normal[2] < 0 ? -1 : 1;
    for (const auto &corner : face.pts) {
      const double3 at = geom::to_double3<geom::Lattice>(corner);
      Vec<3> d[3]; /* the point, and how it moves along x and along y */
      p.surface->eval(at[0], at[1], 1, d);
      const double3 n(-up * d[1][2], -up * d[2][2], up);
      double3 unit;
      out.append(topo::unit_normal(n, unit) ? unit : normal);
    }
    return;
  }
  topo::corner_normals(face, normal, out);
}

} // namespace ubertopo::shape
