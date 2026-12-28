/* shape/draw/kept_triangles.h: a mesh that takes over triangles of bodies is the same to the last bit as one that
 * doesn't (docs/plans/2026-12-27-vegetation-stand-outcome/stage-9b-updates.md). test_dcc_proc_generated_ground.cc does
 * the same with documents.
 *
 *   test_shape_kept_triangles                all tests
 *   test_shape_kept_triangles --rounds N     this many random rounds
 *   test_shape_kept_triangles --memory       what the tile of 2 km keeps */

#include "support/body_copies_check.h"
#include "support/placed_road.h"
#include "support/random_roads.h"
#include "support/same_placed_mesh.h"
#include "support/shape_build.h"
#include "support/small_roads.h"

#include "ubertopo/proc/nodes/place/assembly.h"
#include "ubertopo/shape/draw/tessellated_body.h"
#include "ubertopo/topo/for_each_pulled.h"

#include <cstring>
#include <set>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using shape::CopyRule;
using shape::KeptTriangles;
using shape::MeshLimits;
using shape::TessellatedBody;

namespace {

/* AddressSanitizer keeps freed memory aside a while, so a new body may never get an old address there
 * (gcc-asan-full, CI run 52268247108: 0 addresses used again from 2000 triangles) */
#if defined(__SANITIZE_ADDRESS__)
constexpr bool kAddressSanitizer = true;
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
constexpr bool kAddressSanitizer = true;
#else
constexpr bool kAddressSanitizer = false;
#endif
#else
constexpr bool kAddressSanitizer = false;
#endif

using Bodies = Vector<PlacedBody, 1>;
using Objects = std::set<const Object *>;

/* Its bench is gone afterwards, so nobody else holds the body. */
ObjectPtr storey(const Outline &outline, double height)
{
  Built built(Building{outline, equal_storeys(1, height)});
  return built.r.outputs[1].shared_object();
}
/* 200 m of ground with a road: about 4,000 triangles with three curved surfaces. */
ObjectPtr road_tile(double above)
{
  PlaceCase c;
  c.road = curved();
  c.road.above = above;
  PlacedBench b(c);
  b.run_ok();
  return b.r.outputs[0].shared_object();
}
Bodies once(const ObjectPtr &body)
{
  PlacedBody b;
  b.body = body;
  b.id = ident::derive(ident::tag::TestOnly, "once");
  Bodies out;
  out.append(b);
  return out;
}

/* Bodies with at least @p least triangles in the arrays of a mesh, found from its parts. */
Objects large_bodies(const PlacedMesh &m, uint32_t least)
{
  std::map<const Object *, std::pair<int, uint32_t>> triangles; /* the first placement, and its triangles */
  for (size_t p = 0; p < m.parts.size(); p++) {
    const int at = m.face(m.parts[p].face).placement;
    auto &[first, count] = triangles.insert({m.placements[at].body.get(), {at, 0u}}).first->second;
    count += at == first ? (m.index_end(p) - m.parts[p].first_index) / 3 : 0;
  }
  Objects out;
  for (const auto &[body, found] : triangles) {
    if (found.second >= least) {
      out.insert(body);
    }
  }
  return out;
}

class Session {
public:
  Session(uint64_t seed, uint32_t least) : rng_(seed), least_(least)
  {
    kept_.set_least(least);
    for (int i = 0; i < kSlots; i++) {
      renew(i);
    }
    bodies_[kSlots] = road_tile(0.3);
    bodies_[kSlots + 1] = road_tile(1);
  }
  bool round();

  int meshes = 0, refused = 0, taken = 0, copies = 0, reused = 0;

private:
  static constexpr int kSlots = 6, kBodies = kSlots + 2, kShown = 3;

  double between(double lo, double hi)
  {
    return lo + (hi - lo) * double(rng_.next() >> 11) * 0x1p-53;
  }
  /* The old body goes, if no mesh has it, and the new one can get its address. */
  void renew(int slot)
  {
    old_.insert(bodies_[slot].get());
    bodies_[slot] = ObjectPtr();
    const Outline *const outlines[] = {&kRectangle, &kEll, &kCourtyard};
    const int what = rng_.below(5);
    /* a post has 116 triangles, enough for a copy */
    bodies_[slot] = what < 3 ? storey(*outlines[what], 2 + 0.25 * rng_.below(8)) :
                               body_of(post(30, 1 + 0.25 * rng_.below(8)), 0, {{"top", "wood"}});
    reused += old_.count(bodies_[slot].get()) > 0;
  }
  Bodies any_bodies();

  Random rng_;
  uint32_t least_;
  ObjectPtr bodies_[kBodies];
  Objects old_;
  KeptTriangles kept_;
  /* What three blocks show, or null. */
  std::unique_ptr<PlacedMesh> shown_[kShown];
};

Bodies Session::any_bodies()
{
  Bodies out;
  const int kinds = rng_.below(4);
  for (int k = 0; k < kinds; k++) {
    const int which = rng_.below(4) == 0 ? kSlots + rng_.below(2) : rng_.below(kSlots);
    /* enough of a small one for copies */
    const int times = which < kSlots && rng_.below(3) == 0 ? 9 : 1 + rng_.below(2);
    const char *material = rng_.below(2) ? "brick" : "";
    for (int i = 0; i < times; i++) {
      Frame f;
      for (int c = 0; c < 3; c++) {
        f.at[c] = between(-50, 50);
      }
      const double half = between(0, 3);
      f.turn[0] = std::cos(half);
      f.turn[3] = std::sin(half);
      PlacedBody b;
      b.body = bodies_[which];
      b.id = ident::derive(ident::tag::TestOnly, "body", out.size());
      b.mirrored = rng_.below(3) == 0;
      b.scale = rng_.below(3) == 0 ? between(0.5, 2) : 1;
      b.matrix = placement_matrix(f, b.mirrored, b.scale);
      b.material = material;
      b.output = k;
      out.append(b);
    }
  }
  return out;
}

/* One block shows something else. False at the first difference. */
bool Session::round()
{
  std::unique_ptr<PlacedMesh> &mesh = shown_[rng_.below(kShown)];
  if (rng_.below(3) == 0) {
    mesh.reset(); /* before new bodies are made, so that they can get the addresses of old ones */
  }
  for (int i = rng_.below(3); i > 0; i--) {
    renew(rng_.below(kSlots));
  }
  const Bodies bodies = any_bodies();
  CopyRule rule;
  rule.on = rng_.below(2) == 0;
  MeshLimits limits;
  if (rng_.below(6) == 0) {
    limits.vertices = uint64_t(rng_.below(400));
  }
  Objects known;
  for (const PlacedBody &b : bodies) {
    if (kept_.has(b.body.get())) {
      known.insert(b.body.get());
    }
  }
  const size_t entries = kept_.size();
  const int64_t before = kept_.taken();

  auto next = std::make_unique<PlacedMesh>();
  PlacedMesh plain;
  string why, plain_why;
  bool ok, wanted;
  {
    const litestl::task::ScopedBandCount bands(1 + rng_.below(12));
    ok = build_placed_mesh({bodies.data(), bodies.size()}, limits, *next, why, rule, &kept_);
  }
  {
    const litestl::task::ScopedBandCount bands(1 + rng_.below(12));
    wanted = build_placed_mesh({bodies.data(), bodies.size()}, limits, plain, plain_why, rule);
  }
  std::string wrong = ok != wanted || !(why == plain_why) ? "the reason" : "";
  if (wrong.empty() && ok) {
    wrong = mesh_difference(*next, plain, line_table());
  }
  if (wrong.empty() && kept_.taken() - before != int64_t(known.size())) {
    wrong = "how many bodies were taken over";
  }
  if (wrong.empty() && !ok && kept_.size() != entries) {
    wrong = "something was kept without a mesh";
  }
  const Objects in_arrays = large_bodies(*next, 0);
  for (const shape::BodyCopy &copy : next->copies) {
    const Object *body = next->placements[copy.placement].body.get();
    if (wrong.empty() && !known.count(body) && !in_arrays.count(body) && kept_.has(body)) {
      wrong = "a body was kept that is only there as copies";
    }
  }
  meshes += ok;
  refused += !ok;
  taken += int(known.size());
  copies += int(next->copies.size());

  mesh = ok ? std::move(next) : nullptr;
  if (rng_.below(3) > 0) {
    Vector<const PlacedMesh *> shown;
    Objects large;
    for (const auto &m : shown_) {
      if (m) {
        shown.append(m.get());
        large.merge(large_bodies(*m, least_));
      }
    }
    kept_.keep_only({shown.data(), shown.size()});
    bool same = kept_.size() == large.size();
    for (const Object *body : large) {
      same = same && kept_.has(body);
    }
    wrong = wrong.empty() && !same ? "other bodies are kept than those that are shown" : wrong;
  }
  if (!wrong.empty()) {
    fprintf(stderr, "different: %s\n", wrong.c_str());
  }
  return wrong.empty();
}

void test_random(int rounds)
{
  /* everything is kept, then only what has some corners, then the default */
  for (const uint32_t least : {1u, 20u, KeptTriangles::kLeast}) {
    Session s(least, least);
    int i = 0;
    while (i < rounds && s.round()) {
      i++;
    }
    UT_CHECK(i == rounds);
    printf("  from %u triangles: %d meshes and %d refused, %d bodies taken over, %d copies, %d addresses used again\n",
           least, s.meshes, s.refused, s.taken, s.copies, s.reused);
    UT_CHECK(rounds < 100 || (s.meshes > 0 && s.refused > 0 && s.taken > 0 && (s.reused > 0 || kAddressSanitizer) && s.copies > 0));
  }
}

/* An entry holds its body, so no other body can get the address. */
void test_address()
{
  KeptTriangles kept;
  kept.set_least(1);
  const Object *old;
  {
    const ObjectPtr body = storey(kRectangle, 3);
    PlacedMesh m;
    string why;
    old = body.get();
    UT_CHECK(build_placed_mesh({once(body).data(), 1}, MeshLimits(), m, why, CopyRule(), &kept));
  }
  UT_CHECK(kept.size() == 1 && kept.has(old));
  std::vector<ObjectPtr> others;
  for (int i = 0; i < 20; i++) {
    others.push_back(storey(kEll, 3));
    UT_CHECK(others.back().get() != old);
  }
  kept.keep_only({});
  UT_CHECK(kept.size() == 0 && kept.bytes() == 0);
}

/* What is kept is small next to the mesh, and all of it goes. */
void test_memory(const ObjectPtr &tile, bool print)
{
  for (int i = 0; i < 2; i++) { /* the first one also makes what stays for good */
    const size_t before = litestl::alloc::getMemorySize();
    KeptTriangles kept;
    size_t with_mesh;
    int64_t of_mesh, triangles;
    {
      PlacedMesh m;
      string why;
      UT_CHECK(build_placed_mesh({once(tile).data(), 1}, MeshLimits(), m, why, CopyRule(), &kept));
      with_mesh = litestl::alloc::getMemorySize();
      of_mesh = m.array_bytes();
      triangles = int64_t(m.indices.size() / 3);
    }
    const size_t now = litestl::alloc::getMemorySize();
    const int64_t keeps = int64_t(now - before);
    UT_CHECK(kept.size() == 1 && with_mesh > now && keeps > 0);
    /* the estimate leaves out the surfaces, and an array has room for more */
    UT_CHECK(kept.bytes() > keeps / 3 && kept.bytes() <= keeps);
    if (print && i > 0) {
      printf("  %d triangles: %.2f MB are kept, %.2f MB by the estimate. The arrays of the mesh have %.2f MB\n",
             int(triangles), double(keeps) / (1 << 20), double(kept.bytes()) / (1 << 20),
             double(of_mesh) / (1 << 20));
    }
    kept.keep_only({});
    if (i > 0) {
      UT_CHECK(litestl::alloc::getMemorySize() == before);
    }
  }
}

/* The surfaces are prepared side by side. The result is that of one thread, also inside another parallel loop. */
void test_threads(const ObjectPtr &tile)
{
  const Body &body = static_cast<const Body &>(*tile);
  const auto normals_of = [&](const TessellatedBody &t) {
    Hasher128 h(ident::tag::TestOnly);
    Vector<litestl::math::double3> normals;
    for (const topo::FaceMeshPart &p : t.mesh.parts) {
      t.surfaces.normals(body, topo::FaceRef{p.face}, t.triangles.face(p.face), p.normal, normals);
      h.raw_bytes(normals.data(), normals.size() * sizeof(normals[0]));
    }
    return h.u32(t.rows).u64(t.wires).u32(t.mesh.indices).finish();
  };
  const auto with_bands = [&](int n) {
    const litestl::task::ScopedBandCount bands(n);
    TessellatedBody t;
    t.build(body);
    return normals_of(t);
  };
  const Hash128 wanted = with_bands(1);
  UT_CHECK(with_bands(2) == wanted && with_bands(12) == wanted);
  constexpr int kTimes = 24;
  Hash128 inside[kTimes];
  topo::for_each_pulled(kTimes, [&](int i) {
    TessellatedBody t;
    t.build(body);
    inside[i] = normals_of(t);
  });
  for (const Hash128 &hash : inside) {
    UT_CHECK(hash == wanted);
  }
}

/* A tile of 2 km with a road, as in test_road_place_large.cc. */
ObjectPtr large_tile()
{
  PlaceCase c;
  c.road.ground = Heights(421, 421, wide_hills);
  c.road.points = {{"a", -1060, -300},      {"b", -600, -250, 250, 60}, {"c", -150, 200, 200, 60},
                   {"d", 350, 50, 220, 60}, {"e", 650, 420, 180, 50},   {"f", 1060, 460}};
  c.block = 10;
  c.depth = 100;
  PlacedBench b(c);
  b.run_ok();
  return b.r.outputs[0].shared_object();
}

} // namespace

int main(int argc, char **argv)
{
  int rounds = 120;
  if (argc == 2 && !strcmp(argv[1], "--memory")) {
    test_memory(large_tile(), true);
    return ut_test_end();
  }
  if (argc == 3 && !strcmp(argv[1], "--rounds")) {
    rounds = atoi(argv[2]);
  }
  const ObjectPtr tile = road_tile(0.3);
  test_random(rounds);
  test_address();
  test_memory(tile, true);
  test_threads(tile);
  return ut_test_end();
}
