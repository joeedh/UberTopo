/* Clicks and rectangles on repeated bodies that the block `ubertopo.Generated` shows as copies (dcc/proc/
 * generated_copies.h). Two documents get the same graph and the same edits, and one of them lists its repeated bodies.
 * Every click has to hit the same point in both, to the last bit, and name the same face by the same key.
 * test_dcc_proc_generated_picking.cc compares the picks without copies with rays through the triangles.
 *
 *   test_dcc_proc_generated_copy_picks          all tests
 *   test_dcc_proc_generated_copy_picks --long   many more random edits */

#include "proc_generated_copies.h"

#include <cstdlib>
#include <cstring>

namespace {

std::string key_text(const cd::StableRef &ref)
{
  return ref.isNull() ? "" : str(ref.key[1].text);
}
/* Whether two documents say the same of a face: key, class, material, area and normal. */
bool same_facts(World &a, const cd::StableRef &of_a, World &b, const cd::StableRef &of_b)
{
  bool same = true;
  for (const char *name : {"key", "class", "material", "area", "normal"}) {
    const auto read = [name](World &w, const cd::StableRef &ref) {
      const cd::PrefixScope scope(w.ctx, &ref);
      cd::Result<cd::PropValue> v = cd::getValue(w.ctx, name);
      UT_CHECK(ok(v.status()));
      return v.ok() ? *v : cd::PropValue();
    };
    const cd::PropValue x = read(a, of_a), y = read(b, of_b);
    if (!strcmp(name, "area")) {
      same = same && std::fabs(x.asFloat() - y.asFloat()) <= 1e-3 * x.asFloat();
    }
    else if (!strcmp(name, "normal")) {
      for (int c = 0; c < 3; c++) {
        same = same && std::fabs(x.component(c) - y.component(c)) < 1e-6;
      }
    }
    else {
      same = same && str(x.asString()) == str(y.asString());
    }
  }
  return same;
}

struct Clicked {
  int hits = 0, on_copies = 0, on_wires = 0, on_mesh = 0, shared = 0, rectangles = 0;
  std::set<std::string> nodes; /* the placements that were hit */

  void add(const Clicked &b)
  {
    hits += b.hits, on_copies += b.on_copies, on_wires += b.on_wires, on_mesh += b.on_mesh, shared += b.shared;
    rectangles += b.rectangles;
    nodes.insert(b.nodes.begin(), b.nodes.end());
  }
};

/* The placements with a face in the rectangle, and the wires. */
std::set<uint32_t> bodies_in(World &w, const World::Shown &s, const cd::ViewRegion &region)
{
  std::set<uint32_t> out;
  const MeshPtr m = w.mesh(s.block);
  for (const uint32_t face : faces_in(w, s, region)) {
    out.insert(uint32_t(m->face(face).placement));
    UT_CHECK(!m->copy_at(uint32_t(m->face(face).placement)));
  }
  for (const uint32_t place : wires_in(w, s, region)) {
    const dcc::GeneratedCopy copy = dcc::generated_copy(w.data(s.block), int32_t(place));
    UT_CHECK(copy.kind != CopyKind::None);
    out.insert(copy.kind == CopyKind::Body ? uint32_t(copy.placement) : 1000000 + place);
  }
  return out;
}

/* @p rays clicks at what is drawn, half of them at copies if there are both. */
Clicked clicks(const char *name, Pair &p, int rays, uint64_t seed)
{
  Clicked out;
  const Drawn drawn(p.off, p.a);
  const MeshPtr m = p.on.mesh(p.b.block);
  std::vector<uint32_t> aims[2];
  for (uint32_t i = 0; i < uint32_t(drawn.triangles.size()); i++) {
    const uint32_t face = drawn.triangles[i].face;
    aims[!drawn.is_wire(face) && m->copy_at(uint32_t(m->face(face).placement))].push_back(i);
  }
  Random rng(seed);
  int wrong = 0;
  for (int i = 0; i < rays; i++) {
    const std::vector<uint32_t> &from = aims[aims[0].empty() || (!aims[1].empty() && i % 2)];
    if (from.empty()) {
      break;
    }
    const Drawn::Triangle &aim = drawn.triangles[from[size_t(rng.below(int(from.size())))]];
    double u = between(rng, 0, 1), v = between(rng, 0, 1);
    if (u + v > 1) {
      u = 1 - u, v = 1 - v;
    }
    const double3 at = along(along(aim.p[0], u, minus(aim.p[1], aim.p[0])), v, minus(aim.p[2], aim.p[0]));
    const double turn = between(rng, 0, 6.2831853), up = between(rng, -0.95, 0.95), far = between(rng, 0.5, 30);
    const double flat = std::sqrt(1 - up * up);
    const double3 eye = along(at, far, double3(std::cos(turn) * flat, std::sin(turn) * flat, up));
    const cd::ViewMath view = view_from(eye, along(at, between(rng, 0, far / 3), double3(0, 0.6, 0.8)));
    const cd::ViewPoint pixel = view.project(at);
    const Hits h0 = pick(p.off, view, pixel.x, pixel.y), h1 = pick(p.on, view, pixel.x, pixel.y);
    if (h0.size() != 1 || h1.size() != 1) {
      wrong += h0.size() != h1.size();
      continue;
    }
    const cd::PickHit &x = h0[0], &y = h1[0];
    const dcc::Generated &block = p.on.data(p.b.block);
    const cd::StableRef ref0 = dcc::generated_hit_ref(p.off.lib, p.a.block, p.off.version(p.a.block), x);
    const cd::StableRef ref1 = dcc::generated_hit_ref(p.on.lib, p.b.block, p.on.version(p.b.block), y);
    const dcc::GeneratedCopy copy = dcc::generated_copy(block, y.instance);
    out.hits++;
    (copy.kind == CopyKind::Body ? out.on_copies : copy.kind == CopyKind::Wire ? out.on_wires : out.on_mesh)++;
    const double3 off = minus(x.point, y.point), turned = minus(x.normal, y.normal);
    bool good = y.object == p.b.object && y.domain == cd::ElementDomain::Face && y.covers() && !y.thin;
    good = good && (y.instance < 0 ? y.instanceKey == cd::Hash128() : y.instanceKey == block.instanceKey(y.instance));
    good = good && !dcc::generated_hit_ref(p.on.lib, p.b.block, p.on.version(p.b.block) - 1, y).key.size();
    /* the same numbers are compared, so also where two faces are at one place the same one is hit */
    good = good && x.viewDistance == y.viewDistance && x.backFacing == y.backFacing;
    good = good && dot(off, off) == 0 && dot(turned, turned) == 0;
    good = good && key_text(ref0) == key_text(ref1) && ref0.isNull() == ref1.isNull();
    out.shared += !first_met(drawn, view.rayFromPixel(pixel.x, pixel.y)).clear;
    if (good && ref1.isNull()) {
      good = copy.kind == CopyKind::Wire && x.instance == y.instance && x.instanceKey == y.instanceKey;
    }
    else if (good) {
      const uint32_t number = dcc::generated_hit_face(block, y);
      const PlacedMesh::Face face = m->face(number);
      good = ref1.owner.block == p.b.id && same_facts(p.off, ref0, p.on, ref1);
      good = good && number == dcc::picture_face(*p.off.mesh(p.a.block), x);
      good = good && dcc::generated_picked_face(block, number) == dcc::PickedFace{y.instance, y.element};
      good = good && (copy.kind == CopyKind::Body ? copy.placement == face.placement : y.instance == -1);
      good = good && ref1 == dcc::generated_face_ref(p.on.lib, p.b.block, p.on.version(p.b.block), float(number));
      out.nodes.insert(key_text(ref1).substr(0, 32));
    }
    if (!good && wrong++ < 5) {
      fprintf(stderr, "%s, ray %d: without copies %s, with copies %s (instance %d, element %d), %.7f and %.7f away\n",
              name, i, key_text(ref0).c_str(), key_text(ref1).c_str(), y.instance, y.element, x.viewDistance,
              y.viewDistance);
    }
    if (i % 8 == 0) {
      const double half_x = between(rng, 0.6, 120), half_y = between(rng, 0.6, 120);
      const cd::ViewRegion region =
          view.regionFromRect(pixel.x - half_x, pixel.y - half_y, pixel.x + half_x, pixel.y + half_y);
      const std::set<uint32_t> in = bodies_in(p.off, p.a, region);
      const bool same = in == bodies_in(p.on, p.b, region) && object_in(p.on, region) && !in.empty();
      if (!same && wrong++ < 5) {
        fprintf(stderr, "%s, ray %d: other bodies in a rectangle\n", name, i);
      }
      out.rectangles++;
    }
  }
  UT_CHECK(wrong == 0);
  return out;
}
void say(const char *name, const Clicked &c)
{
  printf("%s: %d clicks hit: %d copies, %d wires, %d faces of the mesh, %d placements; %d where faces meet; "
         "%d rectangles\n",
         name, c.hits, c.on_copies, c.on_wires, c.on_mesh, int(c.nodes.size()), c.shared, c.rectangles);
}

void test_scenes()
{
  {
    Pair p(posts_recipe());
    const Clicked c = clicks("posts", p, 1200, 1);
    say("posts", c);
    UT_CHECK(c.on_copies > 400 && c.on_mesh > 400 && c.nodes.size() == 48);
    /* an object that is mirrored and stretched */
    const double3 x(0, 2, 0), y(1, 0, 0), z(0, 0, 0.5), at(100, -7, 3);
    put(p.off, p.a, x, y, z, at);
    put(p.on, p.b, x, y, z, at);
    p.bring_over();
    UT_CHECK(clicks("posts, stretched and mirrored", p, 300, 2).hits > 200);
  }
  {
    Pair p(posts_recipe(40, false));
    const Clicked c = clicks("only copies", p, 300, 3);
    say("only copies", c);
    UT_CHECK(c.on_copies == c.hits && c.hits > 200);
  }
  {
    Pair p(power_line_recipe());
    const Clicked c = clicks("power line", p, 600, 4);
    say("power line", c);
    UT_CHECK(c.on_copies > 150 && c.on_wires > 50 && c.on_mesh > 50);
  }
  {
    Pair p(house_with_posts());
    const Clicked c = clicks("house and posts", p, 600, 5);
    say("house and posts", c);
    UT_CHECK(c.on_copies > 100 && c.on_mesh > 100);
  }
}

/* Posts through each other whose tops are in one plane, of which some are copies and some aren't. The rays that hit two
 * tops at one place have to name the same one, whether the copies come first or last. */
void test_flush()
{
  for (const bool few_last : {false, true}) {
    Recipe r("site");
    RecipeDef &d = r.def("site");
    Steps s{d};
    s.last = 10000;
    const auto few = [&] { row_of(d, s, "few", turned_post(s, 0.5, "post", "stone", 40), 0, 5.0, 2.0, kFew); };
    if (!few_last) {
      few();
    }
    row_of(d, s, "many", turned_post(s, 0.4, "post", "wood", 40), 0.1, 11.0, 0.5, kMany);
    if (few_last) {
      few();
    }
    Pair p(r);
    UT_CHECK(p.copies > 20);
    const Clicked c = clicks("one plane", p, 1200, 8);
    say("one plane", c);
    UT_CHECK(c.shared > 100);
  }
}

/* Clicks after each of @p edits random edits and undos. */
void test_random_edits(int edits, int rays)
{
  Pair p(posts_recipe());
  Random rng(7);
  Clicked all;
  int kept_lists = 0, none = 0, only = 0;
  bool narrowed = false;
  for (int i = 0; i < edits; i++) {
    const double version = p.on.version(p.b.block), list = p.on.data(p.b.block).instancesVersion();
    const int what = narrowed ? 5 : rng.below(8);
    const int step = narrowed ? 0 : rng.below(4);
    p.change([&](World &w, const World::Shown &s) {
      const double few[] = {2.0, 1.5, 1.2, 0.6}, many[] = {2.0, 1.9, 3.0, 5.0};
      const char *outputs[] = {"", "many", "wood", "few"};
      switch (what) {
      case 0:
      case 1:
      case 2:
        return set_spacing(w, kFew, few[step]);
      case 3:
      case 4:
        return set_spacing(w, kMany, many[step]);
      case 5:
        return w.set_output(s, outputs[step]);
      default:
        return !w.history.canUndo() || w.undo();
      }
    });
    narrowed = str(p.on.data(p.b.block).output) != "";
    kept_lists += p.on.version(p.b.block) != version && p.on.data(p.b.block).instancesVersion() == list && p.copies > 0;
    none += p.copies == 0;
    only += p.on.triangles(p.b.block) == 0;
    p.compare_drawn();
    all.add(clicks("random edits", p, rays, uint64_t(100 + i)));
  }
  say("random edits", all);
  printf("  %d edits kept the list and changed the mesh, %d left no copies, %d nothing else\n", kept_lists, none, only);
  UT_CHECK(kept_lists >= 3 && none >= 1 && only >= 1);
}

/* A click beside things, and all hits under the cursor. */
void test_near()
{
  Pair p(posts_recipe());
  const Drawn drawn(p.off, p.a);
  Random rng(11);
  cd::PickOptions wide;
  wide.radius = 12;
  wide.maxHits = 8;
  int beside = 0, several = 0, wrong = 0;
  for (int i = 0; i < 300; i++) {
    const Drawn::Triangle &aim = drawn.triangles[size_t(rng.below(int(drawn.triangles.size())))];
    const double turn = between(rng, 0, 6.2831853), far = between(rng, 5, 30);
    const cd::ViewMath view = view_from(along(aim.p[0], far, double3(std::cos(turn), std::sin(turn), 0.3)), aim.p[0]);
    const double x = 400 + between(rng, -30, 30), y = 300 + between(rng, -30, 30);
    const Hits h0 = pick(p.off, view, x, y, wide), h1 = pick(p.on, view, x, y, wide);
    if (h0.size() == 0 || h1.size() == 0) {
      wrong += h0.size() != h1.size();
      continue;
    }
    const auto number = [](World &w, const World::Shown &s, const cd::PickHit &h) {
      return dcc::generated_hit_face(w.data(s.block), h);
    };
    wrong += h0.size() != h1.size() || h0[0].distance != h1[0].distance;
    wrong += number(p.off, p.a, h0[0]) != number(p.on, p.b, h1[0]);
    beside += !h0[0].covers();
    several += h0.size() > 1;
  }
  printf("near: %d beside a body, %d with more than one hit\n", beside, several);
  UT_CHECK(wrong == 0 && beside > 20);
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 3 && !strcmp(argv[1], "--random")) {
    test_random_edits(atoi(argv[2]), 300);
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--long")) {
    test_random_edits(400, 300);
    return ut_test_end();
  }
  test_scenes();
  test_flush();
  test_random_edits(40, 60);
  test_near();
  return ut_test_end();
}
