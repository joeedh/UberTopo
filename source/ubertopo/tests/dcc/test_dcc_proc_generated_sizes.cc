/* Instances of other sizes than 1 on the block `ubertopo.Generated`: clicks, rectangles, what a face says of itself, the
 * list of copies after edits, and a document that was saved (docs/plans/2026-12-27-vegetation-stand/proof.md, S11).
 * test_shape_scale.cc has the shapes.
 *
 *   test_dcc_proc_generated_sizes          all tests
 *   test_dcc_proc_generated_sizes --times  updates of 84,000 copies with sizes and without. By hand only */

#include "proc_generated_copies.h"
#include "proc_times.h"

#include <cstring>

namespace {

using Key = std::pair<uint64_t, uint64_t>;

constexpr double kSizes[] = {0.5, 1, 2, 1.37};
/* The node whose input `number` is the size of the row k. */
constexpr int64_t kSizeNode = 90300;

/* A column with one number in all rows of @p items, which have the column @p from with numbers. */
Arg constant(Steps &s, const Arg &items, const char *from, double v, int64_t node = 0)
{
  const Arg zero = s.add("column.math", "values", {{"a", s.get(items, from)}, {"number", lit(0.0)}},
                         {Steps::text("op", "mul")});
  const int64_t id = node ? node : ++s.last;
  s.d.node(id, "column.math", {{"a", zero}, {"number", lit(v)}}, {Steps::text("op", "add")});
  return at(id, "values");
}
/* An upright bar with 26 corners, which isn't its own mirror image and has 100 triangles. All its lengths are @p size
 * times as large, also the thickness that its faces state. */
Arg bar(Steps &s, double size)
{
  std::vector<std::pair<Arg, Arg>> corners;
  for (int i = 0; i < 26; i++) {
    const double turn = 6.283185307179586 * i / 26, r = size * (0.4 + 0.03 * ((i * 7) % 5) + 0.01 * i);
    corners.push_back({lit(r * std::cos(turn)), lit(r * std::sin(turn))});
  }
  Arg shape = upright(s, outline(s, 0, corners), lit(0.0), 1.5 * size, "bar", false);
  const Arg faces = s.add("shape.faces", "faces", {{"shape", shape}});
  const Arg thick = s.set(faces, "thickness", constant(s, faces, "area", 0.08 * size));
  shape = s.add("shape.set_faces", "shape", {{"shape", shape}, {"faces", thick}});
  return part(s, solid(s, shape), 0, {});
}
/* Four rows of 11 bars, each row in one of the sizes. The first four of a row are mirrored. With @p made the bars were
 * made in the size and have the size 1, and all nodes have the same ids. The rows climb, and lie at an angle. */
Recipe bars_recipe(bool made)
{
  Recipe r("site");
  RecipeDef &d = r.def("site");
  Steps s{d};
  s.last = 10000;
  for (int k = 0; k < 4; k++) {
    const Arg one = bar(s, made ? kSizes[k] : 1);
    const double y = 7.0 * k;
    const Arg curve = path(d, 20000 + k, {{"a", 0, y, 0}, {"b", 30, y + 9, 2}}, false);
    d.node(90200 + k, "curve.stations", {{"curve", curve}, {"spacing", lit(3.0)}, {"anchor", lit(0.0)}},
           {Steps::text("spread", "exact")});
    Arg items = s.add("place.at", "items", {{"frames", at(90200 + k, "items")}, {"prototype", one}});
    const Arg first = s.add("column.compare", "flags", {{"a", s.get(items, "distance")}, {"number", lit(10.0)}},
                            {Steps::text("op", "less")});
    items = s.set(items, "mirrored", first);
    items = s.set(items, "scale", constant(s, items, "distance", made ? 1 : kSizes[k], kSizeNode + k));
    give(d, ("row" + std::to_string(k)).c_str(), "coll", with_text(s, items, "material", lit("wood")));
  }
  return r;
}
bool set_size(World &w, int row, double size)
{
  return w.edit(w.root, "Size", [=](cd::GraphEdit &g) {
    return g.setLiteral(cd::NodeId{kSizeNode + row}, "number", number(size));
  });
}

std::string key_text(const cd::StableRef &ref)
{
  return ref.isNull() ? "" : str(ref.key[1].text);
}
cd::PropValue read(World &w, const cd::StableRef &ref, const char *name)
{
  const cd::PrefixScope scope(w.ctx, &ref);
  cd::Result<cd::PropValue> v = cd::getValue(w.ctx, name);
  UT_CHECK(ok(v.status()));
  return v.ok() ? *v : cd::PropValue();
}

/* ---- Clicks ---- */

/* The same clicks on copies that are resized, on the same bodies in the mesh, and on bodies that were made in the size.
 *
 * - With and without copies all is the same to the last bit, but for the area.
 * - The corners of a resized body and of one that was made so are at most e = sqrt(3) * (2 + 1) / 2 steps apart, as
 *   test_shape_scale.cc explains. So a face is as near to the other along its normal, and along a ray that divided by
 *   the cosine. Rays that pass an edge within 2 mm can hit another face and are left out. */
void compare_clicks(const char *name, Pair &p, World &made, const World::Shown &m, int rays, uint64_t seed)
{
  const double e = std::sqrt(3.0) * 1.5 / 8192;
  const Drawn drawn(made, m);
  Random rng(seed);
  int hit = 0, copies = 0, near_edge = 0, wrong = 0;
  std::set<std::string> placements;
  for (int i = 0; i < rays; i++) {
    const Drawn::Triangle &aim = drawn.triangles[size_t(rng.below(int(drawn.triangles.size())))];
    double u = between(rng, 0, 1), v = between(rng, 0, 1);
    if (u + v > 1) {
      u = 1 - u, v = 1 - v;
    }
    const double3 at = along(along(aim.p[0], u, minus(aim.p[1], aim.p[0])), v, minus(aim.p[2], aim.p[0]));
    const double turn = between(rng, 0, 6.2831853), up = between(rng, -0.95, 0.95), far = between(rng, 1, 20);
    const double flat = std::sqrt(1 - up * up);
    const cd::ViewMath view =
        view_from(along(at, far, double3(std::cos(turn) * flat, std::sin(turn) * flat, up)), at);
    const cd::ViewPoint pixel = view.project(at);
    const Hits x = pick(p.on, view, pixel.x, pixel.y), y = pick(p.off, view, pixel.x, pixel.y);
    const Hits z = pick(made, view, pixel.x, pixel.y);
    if (x.size() != 1 || y.size() != 1 || z.size() != 1) {
      wrong += x.size() != y.size();
      near_edge++;
      continue;
    }
    const auto ref_of = [](World &w, const World::Shown &s, const cd::PickHit &h) {
      return dcc::generated_hit_ref(w.lib, s.block, w.version(s.block), h);
    };
    const cd::StableRef a = ref_of(p.on, p.b, x[0]), b = ref_of(p.off, p.a, y[0]), c = ref_of(made, m, z[0]);
    const double3 apart = minus(x[0].point, y[0].point);
    bool good = key_text(a) == key_text(b) && dot(apart, apart) == 0 && x[0].viewDistance == y[0].viewDistance;
    /* the faces 2 mm beside the point, in the direction of each side of the picture */
    const double beside = 2e-3 * 600 / (2 * std::tan(0.4) * far);
    bool clear = true;
    for (const auto &[dx, dy] : {std::pair(-1, 0), std::pair(1, 0), std::pair(0, -1), std::pair(0, 1)}) {
      const Hits other = pick(made, view, pixel.x + dx * beside, pixel.y + dy * beside);
      clear = clear && other.size() == 1 && key_text(ref_of(made, m, other[0])) == key_text(c);
    }
    if (clear) {
      hit++;
      copies += x[0].instance >= 0;
      placements.insert(key_text(a).substr(0, 32));
      good = good && !a.isNull() && key_text(a) == key_text(c) && x[0].backFacing == z[0].backFacing;
      const double cosine = std::fabs(dot(z[0].normal, view.rayFromPixel(pixel.x, pixel.y).dir));
      const double3 off = minus(x[0].point, z[0].point);
      good = good && std::sqrt(dot(off, off)) <= (e + 1e-5) / cosine + 1e-5;
      good = good && dot(x[0].normal, z[0].normal) > 0.9995 && std::fabs(dot(x[0].normal, x[0].normal) - 1) < 1e-5;
      /* what a face says of itself. The narrowest are 5 cm wide in the size 0.5, so 1% of the area is e */
      const double area = read(made, c, "area").asFloat(), thickness = read(made, c, "thickness").asFloat();
      good = good && std::fabs(read(p.on, a, "area").asFloat() / area - 1) < 0.02;
      good = good && std::fabs(read(p.on, a, "thickness").asFloat() - thickness) < 1e-9 && thickness > 0;
      double cos_of_facts = 0;
      const cd::PropValue one = read(p.on, a, "normal"), other = read(made, c, "normal");
      for (int k = 0; k < 3; k++) {
        cos_of_facts += one.component(k) * other.component(k);
      }
      good = good && cos_of_facts > 0.9995 && cos_of_facts < 1.00001;
    }
    else {
      near_edge++;
    }
    if (!good && wrong++ < 5) {
      fprintf(stderr, "%s, ray %d: copies %s, mesh %s, made in the size %s; %.7f, %.7f and %.7f away\n", name, i,
              key_text(a).c_str(), key_text(b).c_str(), key_text(c).c_str(), x[0].viewDistance, y[0].viewDistance,
              z[0].viewDistance);
    }
  }
  printf("%s: %d clicks compared, %d on copies, %d placements; %d too near an edge\n", name, hit, copies,
         int(placements.size()), near_edge);
  UT_CHECK(wrong == 0 && hit > rays / 2 && copies == hit && placements.size() == 44);
}

/* A bar in the size 2 reaches 0.8 m to each side. */
constexpr double kLoose = 0.8;

void test_clicks()
{
  Pair p(bars_recipe(false), kLoose);
  UT_CHECK(p.copies == 44 && p.on.triangles(p.b.block) == 0 && p.off.triangles(p.a.block) == 4400);
  p.compare_drawn();
  /* rays and rectangles against all triangles: the mesh here, and copies against it in compare_clicks() */
  check("bars in four sizes", p.off, p.a, 600, 1);

  World made(bars_recipe(true));
  const World::Shown m = made.show("Made", made.root);
  dcc::Generators gens(made.lib);
  update(made, gens);
  UT_CHECK(made.state(m.block) == State::Ready && made.triangles(m.block) == 4400);
  compare_clicks("bars", p, made, m, 700, 2);

  /* an object that is mirrored and stretched, so that the matrix of a copy and that of the object both have a size */
  const double3 x(0, 1.5, 0), y(1.5, 0, 0), z(0, 0, 1.5), at(100, -7, 3);
  for (const auto &[w, s] : {std::pair<World *, const World::Shown *>(&p.off, &p.a),
                             std::pair<World *, const World::Shown *>(&p.on, &p.b),
                             std::pair<World *, const World::Shown *>(&made, &m)}) {
    put(*w, *s, x, y, z, at);
  }
  check("stretched and mirrored", p.off, p.a, 300, 3);
}

/* Rectangles name the same bodies with copies and without. coredcc gives the planes of a rectangle to a copy in its own
 * space, where they aren't 1 long if the copy has a size. */
void test_rectangles()
{
  Pair p(bars_recipe(false), kLoose);
  const PlacedMesh &m = *p.on.mesh(p.b.block);
  const double3 middle((m.placements[0].matrix.m[0][3] + 15), 16, 2);
  Random rng(5);
  int some = 0, all = 0, wrong = 0;
  for (int i = 0; i < 300; i++) {
    const double turn = between(rng, 0, 6.2831853), up = between(rng, -0.6, 0.9), far = between(rng, 8, 60);
    const cd::ViewMath view = view_from(along(middle, far, double3(std::cos(turn), std::sin(turn), up)), middle);
    const double x = between(rng, 0, 800), y = between(rng, 0, 600), w = between(rng, 1, 150), h = between(rng, 1, 150);
    const cd::ViewRegion region = view.regionFromRect(x - w, y - h, x + w, y + h);
    std::set<int> in_mesh, in_copies;
    for (const uint32_t face : faces_in(p.off, p.a, region)) {
      in_mesh.insert(p.off.mesh(p.a.block)->face(face).placement);
    }
    for (const uint32_t place : wires_in(p.on, p.b, region)) {
      in_copies.insert(dcc::generated_copy(p.on.data(p.b.block), int32_t(place)).placement);
    }
    wrong += in_mesh != in_copies;
    some += !in_mesh.empty();
    all += int(in_mesh.size());
  }
  printf("rectangles: %d with bodies, %d bodies\n", some, all);
  UT_CHECK(wrong == 0 && some > 100);
}

/* Wires that get a size after they were hung: thicker, and with more sag. */
void test_wires()
{
  Recipe r = power_line_recipe();
  RecipeDef &d = r.def("site");
  Steps s{d};
  s.last = 50000;
  int resized = 0;
  for (NamedArg &result : d.results) {
    if (result.arg.kind == Arg::Kind::Node && result.arg.out == key(44)) {
      result.arg = s.set(result.arg, "scale", constant(s, result.arg, "distance", 1.37));
      resized++;
    }
  }
  UT_CHECK(resized == 1);
  Pair p(r);
  UT_CHECK(p.copies == 27 && p.wires() == 32);
  p.compare_drawn();
  check("wires in the size 1.37", p.off, p.a, 600, 6);
}

/* ---- Documents ---- */

/* The matrix of each copy, by its key. */
using Matrices = std::map<Key, std::array<double, 16>>;
Matrices matrices_of(World &w, const World::Shown &s)
{
  cd::InstanceBuffers copies;
  UT_CHECK(ok(copies.update(w.ctx, s.block)) && copies.valid());
  Matrices out;
  for (size_t i = 0; i < copies.list().count(); i++) {
    const cd::mat4d matrix = cd::instanceMatrix(copies.list(), i);
    const cd::Hash128 key = copies.list().keys[i];
    std::array<double, 16> &to = out[Key(key.hi, key.lo)];
    std::copy_n(static_cast<const double *>(matrix), 16, to.begin());
  }
  UT_CHECK(out.size() == copies.list().count());
  return out;
}
/* How long the x axis of a copy is, which is its size. */
double size_of(const std::array<double, 16> &m)
{
  return std::sqrt(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
}
std::map<int, int> count_sizes(const Matrices &all)
{
  std::map<int, int> out; /* by the size in hundredths */
  for (const auto &[key, m] : all) {
    out[int(std::lround(100 * size_of(m)))]++;
  }
  return out;
}

void test_documents()
{
  World w(bars_recipe(false));
  const World::Shown s = w.show("Bars", w.root);
  dcc::Generators gens(w.lib);
  gens.set_list_bodies(true);
  w.history.clear();
  update(w, gens);
  const Matrices first = matrices_of(w, s);
  UT_CHECK(count_sizes(first) == (std::map<int, int>{{50, 11}, {100, 11}, {137, 11}, {200, 11}}));
  const double version = w.version(s.block), list = w.data(s.block).instancesVersion();
  /* the triangles of a prototype don't depend on the sizes of its copies, so a renderer keeps them */
  const auto mesh_key = [&] { return w.data(s.block).shown->copies->bodies().kinds[0].mesh->key; };
  const ubertopo::ident::PersistentId triangles = mesh_key();

  /* only the size of one row changes: the same keys at the same places, and another list */
  UT_CHECK(set_size(w, 2, 0.75));
  UT_CHECK(one_run(w, gens).body_copies == 44);
  UT_CHECK(w.version(s.block) != version && w.data(s.block).instancesVersion() != list);
  const Matrices other = matrices_of(w, s);
  UT_CHECK(count_sizes(other) == (std::map<int, int>{{50, 11}, {75, 11}, {100, 11}, {137, 11}}));
  int changed = 0, wrong = 0;
  for (const auto &[key, m] : first) {
    const auto found = other.find(key);
    if (found == other.end()) {
      wrong++;
      continue;
    }
    changed += found->second != m;
    wrong += !std::equal(m.begin() + 12, m.end(), found->second.begin() + 12);
  }
  UT_CHECK(changed == 11 && wrong == 0 && mesh_key() == triangles);
  UT_CHECK(w.undo());
  update(w, gens);
  UT_CHECK(matrices_of(w, s) == first && mesh_key() == triangles);

  /* a size that isn't allowed is an error with the row, and undo brings the bodies back */
  UT_CHECK(set_size(w, 1, 0) && one_run(w, gens).state == State::Failed);
  UT_CHECK(w.error(s.block).find("has the size 0 in the column \"scale\"") != std::string::npos);
  UT_CHECK(w.undo());
  update(w, gens);
  UT_CHECK(matrices_of(w, s) == first);

  /* saved with an edit and loaded */
  UT_CHECK(set_size(w, 0, 1.7));
  update(w, gens);
  const Matrices edited = matrices_of(w, s);
  UT_CHECK(edited != first);
  World again(false);
  UT_CHECK(again.load(w.save()));
  dcc::Generators others(again.lib);
  others.set_list_bodies(true);
  update(again, others);
  World::Shown loaded = s;
  loaded.block = again.lib.find(s.id);
  UT_CHECK(matrices_of(again, loaded) == edited);
  UT_CHECK(test::same_drawn(drawn_by(again, loaded), drawn_by(w, s), 0));
}

/* ---- Times ---- */

/* 84,000 posts of 156 triangles, whose size goes from 0.5 to 1.5 along the row, and the same without the column. */
void times()
{
  constexpr int kCount = 84000;
  for (const bool sized : {false, true}) {
    Recipe r = one_row(kCount, 0.5, 0.1, 40);
    if (sized) {
      RecipeDef &d = r.def("site");
      Steps s{d};
      s.last = 50000;
      const Arg items = d.results[0].arg;
      const Arg part = s.add("column.math", "values",
                             {{"a", s.get(items, "distance")}, {"number", lit(1 / (0.5 * kCount))}},
                             {Steps::text("op", "mul")});
      d.results[0].arg = s.set(items, "scale",
                               s.add("column.math", "values", {{"a", part}, {"number", lit(0.5)}},
                                     {Steps::text("op", "add")}));
    }
    World w(r);
    const World::Shown s = w.show("Shown", w.root);
    dcc::Generators gens(w.lib);
    gens.set_list_bodies(true);
    update(w, gens);
    std::vector<double> whole, meshes;
    uint64_t copies = 0;
    for (int i = 0; i < 9; i++) {
      UT_CHECK(set_spacing(w, kMany, 0.5 + 1e-7 * (i + 1)));
      dcc::GeneratedRun run;
      whole.push_back(median_ms(1, [&] { run = one_run(w, gens); }));
      meshes.push_back(run.mesh_ms);
      copies = run.body_copies;
      if (run.state != State::Ready) {
        printf("%s\n", w.error(s.block).c_str());
        return;
      }
    }
    std::sort(whole.begin(), whole.end());
    std::sort(meshes.begin(), meshes.end());
    printf("%s: update %.1f ms, of which mesh and lists %.1f; %d copies\n", sized ? "with sizes" : "without   ",
           whole[4], meshes[4], int(copies));
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--times")) {
    times();
    return ut_test_end();
  }
  test_clicks();
  test_rectangles();
  test_wires();
  test_documents();
  return ut_test_end();
}
