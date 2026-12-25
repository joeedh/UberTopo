/* Picking on the block `ubertopo.Generated` (dcc/proc/generated_picking.h), against rays through every triangle that is
 * drawn: coredcc's pickScene has to name the placement and the face of the nearest one, at the same distance. And
 * pickRegion has to give the faces with a triangle in a rectangle. */

#include "proc_barriers_proof.h"
#include "proc_generated_rig.h"

#include "ubertopo/dcc/region_clip.h"

#include "coredcc/draw/view.h"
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

/* The mesh that an object shows, in the world. Nothing here is taken from the code that picks. */
struct Drawn {
  struct Triangle {
    double3 p[3], normal; /* of the face, outwards */
    uint32_t face;        /* in the picture */
  };
  std::vector<Triangle> triangles;
  MeshPtr mesh;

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
std::set<uint32_t> faces_in(World &w, const World::Shown &s, const cd::ViewRegion &region)
{
  litestl::util::Vector<cd::RegionHit> hits;
  UT_CHECK(ok(cd::evaluateScene(w.ctx)));
  UT_CHECK(ok(cd::pickRegion(w.ctx, w.scene, region, cd::ElementDomain::Face, {}, hits)) && hits.size() <= 1);
  std::set<uint32_t> out;
  if (hits.size() == 1) {
    const auto &e = hits[0].elements;
    UT_CHECK(hits[0].object == s.object && std::is_sorted(e.begin(), e.end()));
    out.insert(e.begin(), e.end());
    UT_CHECK(out.size() == e.size());
  }
  /* an object is in the region if a face is, and not if only its box is */
  UT_CHECK(ok(cd::pickRegion(w.ctx, w.scene, region, cd::ElementDomain::None, {}, hits)));
  UT_CHECK((hits.size() == 1) == !out.empty());
  return out;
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
  int hit = 0, missed = 0, behind = 0, doubtful = 0, wrong = 0, marked = 0;
  std::set<int> placements;
  UT_CHECK(!drawn.triangles.empty());
  for (int i = 0; i < rays && !drawn.triangles.empty(); i++) {
    const Drawn::Triangle &aim = drawn.triangles[size_t(rng.below(int(drawn.triangles.size())))];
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
        const PlacedMesh::Face face = drawn.mesh->face(want.face);
        placements.insert(face.placement);
        good = h.object == s.object && h.domain == cd::ElementDomain::Face && h.covers() && !h.thin;
        good = good && number == want.face && h.instance == face.placement && uint32_t(h.element) == face.row;
        good = good && dcc::picked_face(*drawn.mesh, number) == dcc::PickedFace{h.instance, h.element};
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
      const std::set<uint32_t> got = faces_in(w, s, grown(0));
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
  printf("%s: %d triangles; %d rays hit (%d from behind, %d placements), %d missed, %d too near an edge; %d faces in "
         "rectangles\n",
         name, int(drawn.triangles.size()), hit, behind, int(placements.size()), missed, doubtful, marked);
  UT_CHECK(wrong == 0 && hit > rays / 2 && doubtful < rays / 5);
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

/* A courtyard, whose floor and roof have a hole, at three places: as it is, turned about two axes, and mirrored. */
Recipe courtyard_recipe()
{
  Recipe r("yard");
  RecipeDef &d = r.def("yard");
  Steps s{d};
  std::vector<Entry> corners;
  for (const auto &[name, x, y, ring] : {std::tuple("a", 0.0, 0.0, 0),
                                         {"b", 16.0, 0.0, 0},
                                         {"c", 16.0, 12.0, 0},
                                         {"d", 0.0, 12.0, 0},
                                         {"p", 5.0, 4.0, 1},
                                         {"q", 5.0, 8.0, 1},
                                         {"r", 11.0, 8.0, 1},
                                         {"s", 11.0, 4.0, 1}}) {
    corners.push_back({{"key", lit(name)}, {"x", lit(x)}, {"y", lit(y)}, {"ring", lit(ring)}});
  }
  const Arg profile = s.add("profile.make", "profile", {}, {entry_list(d, 0, "corner", "corners", corners).rest});
  const Arg court = part(s, solid(s, upright(s, profile, lit(0.0), 3.0, "wall", false)), 0, {});
  const auto put = [&](const Arg &at, const Arg &x, const Arg &z, bool mirrored) {
    const Arg frame = s.add("frame.make", "frame", {{"at", at}, {"x", x}, {"z", z}});
    return s.add("place.set", "items", {{"prototype", court}, {"frame", frame}, {"mirrored", lit(mirrored)}});
  };
  give(d, "plain", "coll", put(lit(0.0, 0.0, 0.0), kAlong, kUp, false));
  give(d, "turned", "coll", put(lit(30.0, -4.0, 2.0), lit(0.6, 0.8, 0.0), lit(-0.48, 0.36, 0.8), false));
  give(d, "mirrored", "coll", put(lit(-5.0, 9.0, -1.0), lit(0.28, -0.96, 0.0), kUp, true));
  return r;
}

double3 middle_of_g1()
{
  World w;
  const World::Shown s = w.show("House", w.root);
  dcc::Generators gens(w.lib);
  update(w, gens);
  const PlacedMesh &m = *w.mesh(s.block);
  return double3((m.lo[0] + m.hi[0]) / 2, (m.lo[1] + m.hi[1]) / 2, (m.lo[2] + m.hi[2]) / 2);
}

void test_building()
{
  World w;
  const World::Shown s = w.show("House", w.root);
  dcc::Generators gens(w.lib);
  /* nothing is shown yet, so there is nothing to hit: not even the bounds */
  const double3 middle = middle_of_g1();
  const cd::ViewMath view = view_from(along(middle, 1, double3(-25, -30, 12)), middle);
  UT_CHECK(pick(w, view, 400, 300).size() == 0 && faces_in(w, s, view.regionFromRect(0, 0, 800, 600)).empty());
  update(w, gens);

  /* only a pick makes the search structures */
  const std::shared_ptr<const dcc::GeneratedPicking> first = w.data(s.block).shown->picking;
  UT_CHECK(first && &first->mesh() == w.mesh(s.block).get() && !first->built() && first->bytes() == 0);
  UT_CHECK(ok(cd::evaluateScene(w.ctx)) && !first->built());
  check("G1", w, s, 600, 1);
  UT_CHECK(first->built() && first->bytes() > 0);
  UT_CHECK(faces_in(w, s, view.regionFromRect(0, 0, 800, 600)).size() == w.mesh(s.block)->parts.size());

  /* edges and corners can't be picked, and faces aren't given for them */
  cd::PickOptions points;
  points.domains = cd::domainBit(cd::ElementDomain::Point) | cd::domainBit(cd::ElementDomain::Edge);
  points.radius = 10;
  UT_CHECK(pick(w, view, 400, 300).size() == 1 && pick(w, view, 400, 300, points).size() == 0);

  /* a pick answers with what is shown: the old building until the update, and the new one after it */
  UT_CHECK(w.set(test::kStoreys, cd::PropValue::ofInt(5)) && w.state(s.block) == State::Stale);
  check("G1, stale", w, s, 100, 2);
  update(w, gens);
  UT_CHECK(w.data(s.block).shown->picking != first && !w.data(s.block).shown->picking->built());
  check("G1 with 5 storeys", w, s, 300, 3);
  UT_CHECK(w.undo());
  update(w, gens);
  UT_CHECK(w.data(s.block).shown->picking == first);
  check("G1 again", w, s, 100, 4);

  /* stretched and mirrored as an object */
  put(w, s, double3(0, 2, 0), double3(1, 0, 0), double3(0, 0, 0.5), double3(100, -7, 3));
  check("G1, stretched and mirrored", w, s, 300, 5);

  UT_CHECK(w.set(test::kStoreyHeight, number(-1)) && one_run(w, gens).state == State::Failed);
  UT_CHECK(pick(w, view, 400, 300).size() == 0);
}

void test_placements()
{
  World w(courtyard_recipe());
  const World::Shown s = w.show("Yards", w.root);
  dcc::Generators gens(w.lib);
  update(w, gens);
  UT_CHECK(w.state(s.block) == State::Ready && w.mesh(s.block)->placements.size() == 3);
  check("Three courtyards", w, s, 900, 6);
  /* one body has one search structure */
  const int64_t three = w.data(s.block).shown->picking->bytes();
  UT_CHECK(w.set_output(s, "mirrored"));
  update(w, gens);
  check("The mirrored one", w, s, 300, 7);
  UT_CHECK(three - w.data(s.block).shown->picking->bytes() < 400);
  put(w, s, double3(-1, 0, 0), double3(0, 1, 0), double3(0, 0, 1), double3(0, 0, 0));
  check("Mirrored twice", w, s, 300, 8);
}

void test_lines()
{
  {
    World w(power_line_recipe());
    const World::Shown s = w.show("Line", w.root);
    dcc::Generators gens(w.lib);
    update(w, gens);
    /* 45 parts, and 32 wires, which can't be hit */
    UT_CHECK(w.state(s.block) == State::Ready && w.mesh(s.block)->placements.size() == 77);
    check("Power line", w, s, 600, 9);
  }
  {
    /* a sheet, which is drawn from its front, is hit from both sides */
    World w(barriers_recipe());
    const World::Shown s = w.show("Fence", w.root);
    dcc::Generators gens(w.lib);
    UT_CHECK(w.set_output(s, "fence"));
    update(w, gens);
    UT_CHECK(w.state(s.block) == State::Ready);
    check("Fence", w, s, 300, 10);
    UT_CHECK(w.set_output(s, "posts"));
    update(w, gens);
    check("Posts", w, s, 200, 11);
  }
}

/* Blocks that show one mesh share what finds its faces. */
void test_sharing()
{
  World w;
  const World::Shown a = w.show("A", w.root), b = w.show("B", w.root);
  dcc::Generators gens(w.lib);
  update(w, gens);
  UT_CHECK(w.data(a.block).shown->picking == w.data(b.block).shown->picking && gens.counts().meshes == 1);
  put(w, b, double3(1, 0, 0), double3(0, 1, 0), double3(0, 0, 1), double3(40, 0, 0));
  const double3 middle = along(middle_of_g1(), 40, double3(1, 0, 0));
  const cd::ViewMath view = view_from(along(middle, 1, double3(5, -40, 12)), middle);
  const Hits hits = pick(w, view, 400, 300);
  UT_CHECK(hits.size() == 1 && hits[0].object == b.object);

  /* another object with the same block, which runs once and is hit at both places */
  auto dup = w.run(cd::kDuplicateObjectCommand,
                   {{"objects", cd::PropValue::ofList({w.any(b.object)})}, {"linkData", cd::PropValue::ofBool(true)}});
  UT_CHECK(ok(dup.status()) && w.count(dcc::kGeneratedType) == 2 && w.objects() == 3);
  cd::BlockHandle copy;
  for (const cd::BlockHandle h : cd::Scene::of(w.lib, w.scene)->objects(w.lib)) {
    copy = h == a.object || h == b.object ? copy : h;
  }
  put(w, World::Shown{copy, b.block, b.graph, b.id}, double3(1, 0, 0), double3(0, 1, 0), double3(0, 0, 1),
      double3(80, 0, 0));
  UT_CHECK(update(w, gens).size() == 0);
  check("B", w, b, 60, 12);
  const cd::ViewMath farther = view_from(along(middle, 1, double3(45, -40, 12)), along(middle, 40, double3(1, 0, 0)));
  const Hits second = pick(w, farther, 400, 300);
  UT_CHECK(second.size() == 1 && second[0].object == copy);
  UT_CHECK(second[0].instance == 0 && second[0].element >= 0);
  UT_CHECK(w.set(test::kStoreys, cd::PropValue::ofInt(1)) && update(w, gens).size() == 2);
  UT_CHECK(pick(w, farther, 400, 300).size() <= 1 && gens.counts().meshes == 2);
}

} // namespace

int main()
{
  test_building();
  test_placements();
  test_lines();
  test_sharing();
  return ut_test_end();
}
