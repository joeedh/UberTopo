#pragma once

/* What the tests of picking on the block `ubertopo.Generated` share: rays through every triangle that is drawn, the
 * faces' and the wires', to compare with coredcc's pickScene and pickRegion. */

#include "proc_generated_rig.h"

#include "ubertopo/dcc/proc/generated_faces.h"
#include "ubertopo/dcc/region_clip.h"

#include "coredcc/draw/view.h"
#include "coredcc/scene/geometry_buffers.h"
#include "coredcc/scene/instance_buffers.h"
#include "coredcc/scene/pick_scene.h"

#include "litestl/math/matrix.h"

#include <cmath>
#include <set>

namespace {

using litestl::math::double3;
using Hits = litestl::util::Vector<cd::PickHit>;

double3 minus(const double3 &a, const double3 &b)
{
  return double3(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
}
double3 along(const double3 &a, double t, const double3 &d)
{
  return double3(a[0] + t * d[0], a[1] + t * d[1], a[2] + t * d[2]);
}
double dot(const double3 &a, const double3 &b)
{
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
double3 cross(const double3 &a, const double3 &b)
{
  return double3(a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]);
}
double3 unit(const double3 &a)
{
  const double length = std::sqrt(dot(a, a));
  return double3(a[0] / length, a[1] / length, a[2] / length);
}

/* 800 by 600 pixels. */
cd::ViewMath view_from(const double3 &eye, const double3 &target)
{
  cd::View view;
  view.viewport[2] = 800, view.viewport[3] = 600;
  view.depthRange = cd::DepthRange::ZeroToOne;
  view.view = litestl::math::lookAt(eye, target, double3(0, 0, 1));
  view.proj = litestl::math::perspective(0.8, 800.0 / 600.0, 0.05, 3000.0, view.depthRange, false);
  cd::ViewMath math;
  UT_CHECK(ok(math.set(view)));
  return math;
}

/* The mesh and the wires that an object shows, in the world: the mesh as the block has it, and the wires as coredcc
 * gives them to a renderer. Nothing here is taken from the code that picks. */
struct Drawn {
  struct Triangle {
    double3 p[3], normal; /* of the face, outwards */
    uint32_t face;        /* in the picture; for a wire the mesh's faces and its place in the list */
  };
  /* The wires' triangles come last. */
  std::vector<Triangle> triangles;
  size_t of_faces = 0;
  MeshPtr mesh;
  /* By place. */
  std::vector<cd::Hash128> wires;

  bool is_wire(uint32_t face) const
  {
    return face != PlacedMesh::kNoFace && face >= mesh->faces;
  }

  Drawn(World &w, const World::Shown &s) : mesh(w.mesh(s.block))
  {
    cd::ObjectEval e;
    UT_CHECK(ok(cd::evaluateScene(w.ctx)) && cd::Scene::of(w.lib, w.scene)->evaluated(s.object, e));
    if (!mesh) {
      return;
    }
    const double *m = static_cast<const double *>(e.dataWorld());
    const double3 x(m[0], m[1], m[2]), y(m[4], m[5], m[6]), z(m[8], m[9], m[10]), at(m[12], m[13], m[14]);
    const double turns = dot(cross(x, y), z) < 0 ? -1 : 1;
    for (size_t p = 0; p < mesh->parts.size(); p++) {
      const PlacedMesh::Part &part = mesh->parts[p];
      /* the cofactors take a normal into the world */
      const double3 n = along(
          along(along(double3(0, 0, 0), turns * part.normal[0], cross(y, z)), turns * part.normal[1], cross(z, x)),
          turns * part.normal[2], cross(x, y));
      for (uint32_t i = part.first_index; i < mesh->index_end(p); i += 3) {
        Triangle t;
        for (int c = 0; c < 3; c++) {
          const float *v = &mesh->positions[3 * size_t(mesh->indices[i + c])];
          t.p[c] = along(along(along(at, v[0], x), v[1], y), v[2], z);
        }
        t.normal = unit(n);
        t.face = part.face;
        triangles.push_back(t);
      }
    }
    of_faces = triangles.size();
    add_wires(w, s, e.dataWorld());
  }

private:
  void add_wires(World &w, const World::Shown &s, const cd::mat4d &world)
  {
    cd::InstanceBuffers copies;
    UT_CHECK(ok(copies.update(w.ctx, s.block)) && copies.valid());
    const cd::InstanceList &list = copies.list();
    wires.assign(list.keys.begin(), list.keys.end());
    std::vector<std::unique_ptr<cd::GeometryBuffers>> tubes(list.prototypes.size());
    for (size_t i = 0; i < list.count(); i++) {
      std::unique_ptr<cd::GeometryBuffers> &tube = tubes[list.prototype[i]];
      if (!tube) {
        tube = std::make_unique<cd::GeometryBuffers>();
        UT_CHECK(ok(tube->init({})) && ok(tube->update(w.ctx, copies, int32_t(list.prototype[i]))));
      }
      const cd::mat4d matrix = cd::instanceMatrix(list, i);
      const double *m = static_cast<const double *>(matrix), *o = static_cast<const double *>(world);
      const auto apply = [](const double *by, const double3 &p) {
        return double3(by[0] * p[0] + by[4] * p[1] + by[8] * p[2] + by[12],
                       by[1] * p[0] + by[5] * p[1] + by[9] * p[2] + by[13],
                       by[2] * p[0] + by[6] * p[1] + by[10] * p[2] + by[14]);
      };
      const auto mirrors = [](const double *by) {
        const double3 x(by[0], by[1], by[2]), y(by[4], by[5], by[6]), z(by[8], by[9], by[10]);
        return dot(cross(x, y), z) < 0;
      };
      const double turns = mirrors(m) != mirrors(o) ? -1 : 1;
      for (size_t k = 0; k < tube->indices().size(); k += 3) {
        Triangle t;
        for (int c = 0; c < 3; c++) {
          const float *v = &tube->positions()[3 * size_t(tube->indices()[k + c])];
          t.p[c] = apply(o, apply(m, double3(v[0], v[1], v[2])));
        }
        t.normal = unit(along(double3(0, 0, 0), turns, cross(minus(t.p[1], t.p[0]), minus(t.p[2], t.p[0]))));
        t.face = mesh->faces + uint32_t(i);
        triangles.push_back(t);
      }
    }
  }
};

/* What a ray meets first. */
struct Met {
  double t = INFINITY;
  uint32_t face = PlacedMesh::kNoFace;
  double3 normal;
  /* False if rounding decides which face is first: near an edge, along a face, or with another face at the place. */
  bool clear = true;
};
Met first_met(const Drawn &drawn, const cd::Ray &ray)
{
  constexpr double kNear = 1e-3;
  struct One {
    double t;
    const Drawn::Triangle *triangle;
    bool inside, doubtful;
  };
  std::vector<One> all;
  for (const Drawn::Triangle &one : drawn.triangles) {
    const double3 e1 = minus(one.p[1], one.p[0]), e2 = minus(one.p[2], one.p[0]);
    const double3 h = cross(ray.dir, e2), s = minus(ray.origin, one.p[0]), q = cross(s, e1);
    const double det = dot(e1, h);
    if (det == 0) {
      continue;
    }
    const double u = dot(s, h) / det, v = dot(ray.dir, q) / det, t = dot(e2, q) / det;
    const double least = std::min({u, v, 1 - u - v});
    if (least > -kNear && t > -kNear) {
      const bool flat = std::fabs(dot(ray.dir, one.normal)) < 0.02;
      all.push_back({t, &one, least >= 0 && t >= 0, flat || t < kNear || least < kNear});
    }
  }
  Met out;
  for (const One &one : all) {
    if (one.inside && one.t < out.t) {
      out.t = one.t;
      out.face = one.triangle->face;
      out.normal = one.triangle->normal;
    }
  }
  for (const One &one : all) {
    /* an edge between two triangles of one face is no doubt */
    const bool there = one.t < out.t + 5 * kNear;
    out.clear = out.clear && !(there && (one.triangle->face != out.face || (one.doubtful && !one.inside)));
    out.clear = out.clear && !(there && std::fabs(dot(ray.dir, one.triangle->normal)) < 0.02);
  }
  return out;
}

Hits pick(World &w, const cd::ViewMath &view, double x, double y, const cd::PickOptions &options = {})
{
  Hits hits;
  UT_CHECK(ok(cd::evaluateScene(w.ctx)) && ok(cd::pickScene(w.ctx, w.scene, view, x, y, options, {}, hits)));
  return hits;
}
/* The elements of an object in a region, which are ascending. */
std::set<uint32_t> elements_in(World &w, const World::Shown &s, const cd::ViewRegion &region, cd::ElementDomain domain)
{
  litestl::util::Vector<cd::RegionHit> hits;
  UT_CHECK(ok(cd::evaluateScene(w.ctx)));
  UT_CHECK(ok(cd::pickRegion(w.ctx, w.scene, region, domain, {}, hits)) && hits.size() <= 1);
  std::set<uint32_t> out;
  if (hits.size() == 1) {
    const auto &e = hits[0].elements;
    UT_CHECK(hits[0].object == s.object && std::is_sorted(e.begin(), e.end()));
    out.insert(e.begin(), e.end());
    UT_CHECK(out.size() == e.size() && !out.empty());
    for (size_t i = 0; i < e.size() && domain == cd::ElementDomain::Instance; i++) {
      UT_CHECK(hits[0].instanceKeys[i] == w.data(s.block).instanceKey(e[i]));
    }
  }
  return out;
}
std::set<uint32_t> faces_in(World &w, const World::Shown &s, const cd::ViewRegion &region)
{
  return elements_in(w, s, region, cd::ElementDomain::Face);
}
/* The places in the list. */
std::set<uint32_t> wires_in(World &w, const World::Shown &s, const cd::ViewRegion &region)
{
  return elements_in(w, s, region, cd::ElementDomain::Instance);
}
/* Whether a selection of objects takes the object. */
bool object_in(World &w, const cd::ViewRegion &region)
{
  litestl::util::Vector<cd::RegionHit> hits;
  UT_CHECK(ok(cd::evaluateScene(w.ctx)));
  UT_CHECK(ok(cd::pickRegion(w.ctx, w.scene, region, cd::ElementDomain::None, {}, hits)));
  return hits.size() == 1;
}

double between(Random &rng, double lo, double hi)
{
  return lo + (hi - lo) * rng.below(1 << 20) / double(1 << 20);
}

/* Compares @p rays picks, most of them at a drawn triangle and some at any pixel, and a rectangle for every tenth. */
void check(const char *name, World &w, const World::Shown &s, int rays, uint64_t seed)
{
  const Drawn drawn(w, s);
  Random rng(seed);
  int hit = 0, missed = 0, behind = 0, doubtful = 0, wrong = 0, marked = 0, on_wires = 0;
  std::set<int> placements;
  UT_CHECK(!drawn.triangles.empty());
  for (int i = 0; i < rays && !drawn.triangles.empty(); i++) {
    /* every other ray at a wire, if there are wires and faces */
    const bool both = drawn.of_faces > 0 && drawn.of_faces < drawn.triangles.size();
    const size_t from = both && i % 2 ? drawn.of_faces : 0;
    const size_t to = both && i % 2 == 0 ? drawn.of_faces : drawn.triangles.size();
    const Drawn::Triangle &aim = drawn.triangles[from + size_t(rng.below(int(to - from)))];
    double u = between(rng, 0, 1), v = between(rng, 0, 1);
    if (u + v > 1) {
      u = 1 - u, v = 1 - v;
    }
    const double3 at = along(along(aim.p[0], u, minus(aim.p[1], aim.p[0])), v, minus(aim.p[2], aim.p[0]));
    const double turn = between(rng, 0, 6.2831853), up = between(rng, -0.95, 0.95), far = between(rng, 1, 40);
    const double flat = std::sqrt(1 - up * up);
    const double3 eye = along(at, far, double3(std::cos(turn) * flat, std::sin(turn) * flat, up));
    const cd::ViewMath view = view_from(eye, along(at, between(rng, 0, far / 3), double3(0, 0.6, 0.8)));
    const cd::ViewPoint pixel = view.project(at);
    const bool any = i % 4 == 0;
    const double px = any ? between(rng, 0, 800) : pixel.x, py = any ? between(rng, 0, 600) : pixel.y;
    const cd::Ray ray = view.rayFromPixel(px, py);
    const Met want = first_met(drawn, ray);
    const Hits hits = pick(w, view, px, py);
    if (!want.clear) {
      doubtful++;
    }
    else if (want.face == PlacedMesh::kNoFace) {
      missed++;
      wrong += hits.size() != 0;
    }
    else {
      hit++;
      bool good = hits.size() == 1;
      if (good) {
        const cd::PickHit &h = hits[0];
        const uint32_t number = dcc::picture_face(*drawn.mesh, h);
        const cd::StableRef ref = dcc::generated_hit_ref(w.lib, s.block, w.version(s.block), h);
        good = h.object == s.object && h.domain == cd::ElementDomain::Face && h.covers() && !h.thin;
        if (drawn.is_wire(want.face)) {
          const uint32_t place = want.face - drawn.mesh->faces;
          on_wires++;
          good = good && h.instance == int32_t(place) && h.element == 0 && h.instanceKey == drawn.wires[place];
          good = good && number == PlacedMesh::kNoFace && ref.isNull();
        }
        else {
          placements.insert(drawn.mesh->face(want.face).placement);
          good = good && number == want.face && h.instance == -1 && h.element == int32_t(number);
          good = good && h.instanceKey == cd::Hash128();
          good = good && dcc::picked_face(*drawn.mesh, number) == dcc::PickedFace{h.instance, h.element};
          good = good && !ref.isNull();
          good = good && ref == dcc::generated_face_ref(w.lib, s.block, w.version(s.block), float(want.face));
        }
        const double cosine = dot(want.normal, ray.dir);
        const double3 off = minus(h.point, along(ray.origin, want.t, ray.dir));
        good = good && std::sqrt(dot(off, off)) < 1e-4 / std::fabs(cosine);
        good = good && dot(h.normal, want.normal) > 0.9999 && h.backFacing == (cosine > 0);
        behind += h.backFacing;
      }
      if (!good && wrong++ < 5) {
        const cd::PickHit none, &h = hits.size() ? hits[0] : none;
        fprintf(stderr, "%s, ray %d: face %u at %.6f; the pick gives %d hits, instance %d, element %d (%u)\n", name, i,
                want.face, want.t, int(hits.size()), h.instance, h.element, dcc::picture_face(*drawn.mesh, h));
      }
    }
    if (i % 10 == 0) {
      const double half_x = between(rng, 0.6, 150), half_y = between(rng, 0.6, 150);
      const auto grown = [&](double by) {
        return view.regionFromRect(px - half_x - by, py - half_y - by, px + half_x + by, py + half_y + by);
      };
      std::set<uint32_t> got = faces_in(w, s, grown(0));
      for (const uint32_t place : wires_in(w, s, grown(0))) {
        got.insert(drawn.mesh->faces + place);
      }
      /* an object is in the region if a face or a wire is, and not if only its box is */
      wrong += object_in(w, grown(0)) == got.empty();
      const cd::RegionQuery inner(grown(-0.05), litestl::math::mat4d().identity()),
          outer(grown(0.05), litestl::math::mat4d().identity());
      std::set<uint32_t> must, may;
      for (const Drawn::Triangle &t : drawn.triangles) {
        if (dcc::region::triangle_in(inner.planes(), t.p[0], t.p[1], t.p[2])) {
          must.insert(t.face);
        }
        if (dcc::region::triangle_in(outer.planes(), t.p[0], t.p[1], t.p[2])) {
          may.insert(t.face);
        }
      }
      marked += int(got.size());
      wrong += !std::includes(got.begin(), got.end(), must.begin(), must.end());
      wrong += !std::includes(may.begin(), may.end(), got.begin(), got.end());
      wrong += want.clear && want.face != PlacedMesh::kNoFace && !got.count(want.face);
    }
  }
  printf("%s: %d triangles; %d rays hit (%d from behind, %d placements, %d on wires), %d missed, %d too near an edge; "
         "%d faces and wires in rectangles\n",
         name, int(drawn.triangles.size()), hit, behind, int(placements.size()), on_wires, missed, doubtful, marked);
  UT_CHECK(wrong == 0 && hit > rays / 2 && doubtful < rays / 5);
  UT_CHECK((on_wires > 0) == !drawn.wires.empty());
}

/* Moves, turns, mirrors and stretches an object. Undoable. */
void put(World &w, const World::Shown &s, const double3 &x, const double3 &y, const double3 &z, const double3 &at)
{
  cd::mat4d m;
  m.identity();
  double *e = static_cast<double *>(m);
  const double3 *columns[] = {&x, &y, &z, &at};
  for (int c = 0; c < 4; c++) {
    for (int r = 0; r < 3; r++) {
      e[4 * c + r] = (*columns[c])[r];
    }
  }
  UT_CHECK(w.run(cd::kSetObjectWorldCommand,
                 {{"objects", cd::PropValue::ofList({w.any(s.object)})},
                  {"matrices", cd::PropValue::ofList({cd::PropValue::ofComponents(cd::PropValue::Type::Mat4, m)})}})
               .ok());
}

} // namespace
