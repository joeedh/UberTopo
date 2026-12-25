/* ubertopo.complex.overlaps (plan 2026-12-24-overlap): a scene of boxes.
 *
 * One object against the scene, a whole scene, only each other, an object given twice, two objects of one complex,
 * the world's matrices, tolerances, notes (open meshes, rooms, sheets, faces without triangles, matrices that can't be
 * inverted), positions moved with regions out of date, statements lost by a move, refusals, every input and output
 * described, and that nothing changes.
 *
 * Usage: test_dcc_overlaps [--times] */

#include "dcc_rig.h"

#include "command_checks.h"

#include "coredcc/scene/builtins.h"
#include "coredcc/scene/object.h"
#include "coredcc/scene/scene.h"

#include <chrono>
#include <cmath>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace {

using d3 = litestl::math::double3;
using test::I3;
using Grid = test::GridBuilder<C>;

constexpr double kU = 1.0 / 256; /* a grid unit */

Complex<C> made(Grid &g, bool regions = true)
{
  Complex<C> k;
  BuildReport br;
  UT_CHECK(g.b.build(k, br));
  RegionReport rr;
  UT_CHECK(!regions || build_regions(k, rr));
  return k;
}
Complex<C> box(const I3 &lo, const I3 &hi, bool regions = true)
{
  Grid g;
  g.box(lo, hi);
  return made(g, regions);
}
/* walls 8 thick round a room */
Complex<C> hollow(int64_t w, bool stated)
{
  Grid g;
  g.box({0, 0, 0}, {w, w, w});
  g.box({8, 8, 8}, {w - 8, w - 8, w - 8});
  Complex<C> k = made(g);
  for (uint32_t f = 0; stated && f < k.faces.capacity(); f++) {
    /* the faces were built box by box, looking outwards: the sixth to twelfth have the room behind them */
    if (k.faces.live(f) && k.region(FaceRef(f), 0).i != 0) {
      UT_CHECK(topo::set_occupancy(k, k.region(FaceRef(f), 1), topo::Occupancy::Empty));
      UT_CHECK(topo::set_occupancy(k, k.region(FaceRef(f), 0), topo::Occupancy::Solid));
    }
  }
  return k;
}

struct Scene {
  Rig r;
  cd::BlockHandle scene;
  std::vector<cd::BlockHandle> data, ob;
  const cd::CommandDef *def = nullptr;

  Scene()
  {
    UT_CHECK(cd::registerSceneTypes(r.rt).ok());
    cd::Result<cd::BlockHandle> s = cd::newScene(r.lib, "Scene");
    UT_CHECK(s.ok());
    scene = *s;
    r.ctx.setScene(scene);
    def = r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexOverlapsCommand);
    UT_CHECK(def != nullptr);
  }
  int block(Complex<C> k)
  {
    cd::Result<cd::BlockHandle> h = dcc::create_complex_block<C>(r.lib, "K", std::move(k));
    UT_CHECK(h.ok());
    data.push_back(*h);
    return int(data.size()) - 1;
  }
  int show(int k, const char *name, const d3 &at, double scale = 1, bool in_scene = true)
  {
    cd::Result<cd::BlockHandle> o = cd::newObject(r.lib, name, cd::kTrsTransform);
    UT_CHECK(o.ok());
    ob.push_back(*o);
    const int i = int(ob.size()) - 1;
    if (k >= 0) {
      UT_CHECK(r.lib.writeRef(obj(i).data.cell(), r.lib.get(data[k])->id()).ok());
    }
    if (in_scene) {
      UT_CHECK(cd::Scene::of(r.lib, scene)->add(r.lib, scene, ob[i]).ok());
    }
    place(i, at, scale);
    return i;
  }
  int add(Complex<C> k, const char *name, const d3 &at, double scale = 1)
  {
    return show(block(std::move(k)), name, at, scale);
  }
  cd::Object &obj(int i)
  {
    r.rt.ext<cd::ChangeBus>().notify(cd::OwnerKey::ofBlock(r.lib.get(ob[i])->id()));
    return *static_cast<cd::Object *>(r.lib.get(ob[i])->clientData());
  }
  void place(int i, const d3 &at, double scale = 1)
  {
    for (int c = 0; c < 3; c++) {
      obj(i).channels.set(cd::trs::kLocation + c, at[c]);
      obj(i).channels.set(cd::trs::kScale + c, scale);
    }
  }

  struct Hit {
    std::string a, b;
    double ball = 0;
    d3 at, shared;
  };
  struct Note {
    std::string name, text;
    bool compared = false;
  };
  struct Out {
    cd::Status status;
    int64_t overlaps = -1, pairs = -1, objects = -1, undecided = -1;
    double tolerance = 0;
    std::vector<Hit> hits;
    std::vector<Note> notes;
  };
  static std::string text(const cd::PropValue &v, const char *field)
  {
    const auto f = v.field(field);
    UT_CHECK(f.has_value());
    return f ? std::string(f->asString()) : std::string();
  }
  static d3 vec(const cd::PropValue &v, const char *field)
  {
    const auto f = v.field(field);
    UT_CHECK(f.has_value());
    return f ? d3(f->component(0), f->component(1), f->component(2)) : d3();
  }
  cd::PropertyBag inputs(std::initializer_list<int> objects, bool only = false, double tol = 1e-6)
  {
    cd::PropertyBag b = def->newInputs();
    litestl::util::Vector<cd::PropValue> list;
    for (const int i : objects) {
      list.append(cd::detail::pointerTo(r.lib, ob[i]));
    }
    if (objects.size()) {
      UT_CHECK(b.set("objects", cd::PropValue::ofList(std::move(list))).ok());
    }
    UT_CHECK(b.set("onlyEachOther", cd::PropValue::ofBool(only)).ok());
    UT_CHECK(b.set("tolerance", cd::PropValue::ofFloat(tol)).ok());
    return b;
  }
  Out run(std::initializer_list<int> objects = {}, bool only = false, double tol = 1e-6)
  {
    return run(inputs(objects, only, tol));
  }
  Out run(cd::PropertyBag in)
  {
    std::vector<ident::PersistentId> before;
    std::vector<uint32_t> undo;
    std::vector<bool> dirty;
    for (const cd::BlockHandle h : data) {
      before.push_back(content_hash(r.data(h).complex()));
      undo.push_back(r.journal(h).undo_count());
      dirty.push_back(r.data(h).complex().regions_dirty);
    }
    const int size = r.history.size();
    Out o;
    cd::Result<cd::PropertyBag> out = r.ex.run(r.ctx, *def, std::move(in));
    o.status = out.status();
    UT_CHECK(r.history.size() == size);
    for (size_t i = 0; i < data.size(); i++) {
      UT_CHECK(content_hash(r.data(data[i]).complex()) == before[i] && r.journal(data[i]).undo_count() == undo[i] &&
               r.data(data[i]).complex().regions_dirty == dirty[i]);
    }
    if (!out.ok()) {
      return o;
    }
    o.overlaps = out->get("overlapCount")->asInt();
    o.pairs = out->get("pairCount")->asInt();
    o.objects = out->get("objectCount")->asInt();
    o.undecided = out->get("undecidedCount")->asInt();
    o.tolerance = out->get("tolerance")->asFloat();
    const cd::PropValue *l = out->get("overlaps"), *n = out->get("notes");
    for (size_t i = 0; i < l->listSize(); i++) {
      const cd::PropValue v = l->listItem(i);
      Hit h;
      h.a = text(v, "nameA");
      h.b = text(v, "nameB");
      h.ball = v.field("ballDiameter")->asFloat();
      h.at = vec(v, "point");
      h.shared = vec(v, "sharedBox");
      for (const char *side : {"objectA", "objectB"}) {
        const auto p = v.field(side);
        const cd::StableRef *ref = p ? p->tryPointer() : nullptr;
        const cd::Datablock *d = ref ? r.lib.get(r.lib.find(ref->owner.block)) : nullptr;
        UT_CHECK(d && std::string_view(d->name()) == (side[6] == 'A' ? h.a : h.b));
      }
      o.hits.push_back(h);
    }
    for (size_t i = 0; i < n->listSize(); i++) {
      const cd::PropValue v = n->listItem(i);
      o.notes.push_back({text(v, "name"), text(v, "note"), v.field("compared")->asBool()});
    }
    return o;
  }
};

bool near(double a, double b)
{
  return std::fabs(a - b) <= 1e-3 * std::fabs(b) + 1e-12;
}
bool pair(const Scene::Hit &h, const char *a, const char *b)
{
  return (h.a == a && h.b == b) || (h.a == b && h.b == a);
}

/* a floor of 2 m by 2 m, 0.1 thick, its top at z = 0; a chair on it, one sunk into it, and one in the air */
void test_scene()
{
  Scene s;
  const int floor = s.add(box({-256, -256, -26}, {256, 256, 0}), "Floor", d3(0, 0, 0));
  const int cube = s.block(box({0, 0, 0}, {32, 32, 32}));
  const int stands = s.show(cube, "Stands", d3(0, 0, 0));
  const int sunk = s.show(cube, "Sunk", d3(0.5, 0, -0.01));
  const int flies = s.show(cube, "Flies", d3(-0.5, 0, 0.5));
  s.show(-1, "Nothing", d3(0, 0, 0)); /* shows no data */
  Scene::Out o = s.run();
  UT_CHECK(o.status.ok() && o.objects == 4 && o.pairs == 6 && o.overlaps == 1 && o.undecided == 0 && o.notes.empty());
  UT_CHECK(o.hits.size() == 1 && pair(o.hits[0], "Floor", "Sunk") && near(o.hits[0].ball, 0.01));
  UT_CHECK(o.tolerance == 1e-6);
  if (o.hits.size() == 1) {
    const Scene::Hit &h = o.hits[0];
    UT_CHECK(near(h.at[2], -0.005) && h.at[0] > 0.5 && h.at[0] < 0.625);
    UT_CHECK(near(h.shared[0], 0.125) && near(h.shared[1], 0.125) && near(h.shared[2], 0.01));
  }
  /* one object against the scene, and only each other */
  o = s.run({stands});
  UT_CHECK(o.status.ok() && o.objects == 4 && o.pairs == 3 && o.overlaps == 0);
  o = s.run({sunk, sunk});
  UT_CHECK(o.status.ok() && o.pairs == 3 && o.overlaps == 1);
  o = s.run({sunk, stands});
  UT_CHECK(o.status.ok() && o.pairs == 5 && o.overlaps == 1);
  o = s.run({sunk, stands, flies}, true);
  UT_CHECK(o.status.ok() && o.objects == 3 && o.pairs == 3 && o.overlaps == 0);
  o = s.run({floor, sunk}, true);
  UT_CHECK(o.status.ok() && o.objects == 2 && o.pairs == 1 && o.overlaps == 1);
  /* the tolerance */
  UT_CHECK(s.run({}, false, 0.011).overlaps == 0 && s.run({}, false, 0.0095).overlaps == 1);
  UT_CHECK(s.run({}, false, 0).tolerance > 0);
  /* two objects of one complex, one scaled; the thicker overlap comes first */
  s.place(flies, d3(0.05, 0.05, 0.05), 0.5);
  o = s.run();
  UT_CHECK(o.overlaps == 2 && o.hits.size() == 2 && pair(o.hits[0], "Stands", "Flies") && near(o.hits[0].ball, 0.0625));
  /* an object that isn't in the scene, against it */
  const int loose = s.show(cube, "Loose", d3(0.06, 0, 0), 1, false);
  o = s.run({loose});
  UT_CHECK(o.pairs == 4 && o.overlaps == 2);
  UT_CHECK(s.run().overlaps == 2);
}

const Scene::Note *note(const Scene::Out &o, const char *name)
{
  for (const Scene::Note &n : o.notes) {
    if (n.name == name) {
      return &n;
    }
  }
  return nullptr;
}
bool says(const Scene::Out &o, const char *name, const char *what, bool compared)
{
  const Scene::Note *n = note(o, name);
  const bool ok = n && n->compared == compared && n->text.find(what) != std::string::npos;
  if (!ok) {
    fprintf(stderr, "  %s: wanted \"%s\", got \"%s\"\n", name, what, n ? n->text.c_str() : "no note");
  }
  return ok;
}

/* a room open at the top, closed by one face */
Complex<C> lidded()
{
  Grid g;
  const int64_t w = 64, a = 8, b = 56;
  g.face({{{0, 0, 0}, {0, w, 0}, {w, w, 0}, {w, 0, 0}}});
  g.face({{{0, 0, 0}, {w, 0, 0}, {w, 0, w}, {0, 0, w}}});
  g.face({{{0, w, 0}, {0, w, w}, {w, w, w}, {w, w, 0}}});
  g.face({{{0, 0, 0}, {0, 0, w}, {0, w, w}, {0, w, 0}}});
  g.face({{{w, 0, 0}, {w, w, 0}, {w, w, w}, {w, 0, w}}});
  g.face({{{0, 0, w}, {w, 0, w}, {w, w, w}, {0, w, w}}, {{a, b, w}, {b, b, w}, {b, a, w}, {a, a, w}}});
  g.face({{{a, a, a}, {b, a, a}, {b, b, a}, {a, b, a}}});
  g.face({{{a, a, w}, {b, a, w}, {b, a, a}, {a, a, a}}});
  g.face({{{b, b, a}, {b, b, w}, {a, b, w}, {a, b, a}}});
  g.face({{{a, b, a}, {a, b, w}, {a, a, w}, {a, a, a}}});
  g.face({{{b, a, w}, {b, b, w}, {b, b, a}, {b, a, a}}});
  g.face({{{a, a, w}, {b, a, w}, {b, b, w}, {a, b, w}}});
  return made(g);
}

/* what is said of a pane, and of objects so far out that small overlaps with them can't be found */
void test_uncertain()
{
  Scene s;
  s.add(lidded(), "Tank", d3(0, 0, 0));
  s.add(box({0, 0, 0}, {8, 8, 8}), "Buoy", d3(28 * kU, 28 * kU, 28 * kU));
  Scene::Out o = s.run();
  UT_CHECK(o.overlaps == 0 && o.pairs == 1 && o.notes.size() == 1);
  UT_CHECK(says(o, "Tank", "One of these is shut off from the outside only by faces without thickness", true));

  Scene t;
  const int cube = t.block(box({0, 0, 0}, {64, 64, 64}));
  t.show(cube, "Near", d3(0, 0, 0));
  t.show(cube, "Beside", d3(0.1, 0, 0));
  t.show(cube, "Far", d3(1e13, 0, 0));
  t.show(cube, "Further", d3(1e13 + 0.1, 0, 0));
  o = t.run();
  UT_CHECK(o.overlaps == 1 && o.tolerance > 1e-3 && o.notes.size() == 2);
  UT_CHECK(says(o, "Far", "too coarse for the tolerance", true) && says(o, "Further", "weren't found", true));
}

void test_notes()
{
  Scene s;
  const int house = s.add(hollow(128, false), "Block", d3(0, 0, 0)); /* two boxes that look outwards: solid */
  s.add(box({0, 0, 0}, {16, 16, 16}), "Table", d3(40 * kU, 40 * kU, 40 * kU));
  UT_CHECK(s.run().overlaps == 1 && s.run().notes.empty());
  s.place(house, d3(10, 0, 0));
  s.add(hollow(128, true), "House", d3(0, 0, 0)); /* the room is stated empty */
  Scene::Out o = s.run();
  UT_CHECK(o.overlaps == 0 && o.notes.empty());
  {
    Grid g; /* a sheet beside a box; an open mesh; a room nobody stated */
    g.box({0, 0, 0}, {8, 8, 8});
    g.face({{{20, 0, 0}, {28, 0, 0}, {28, 8, 0}, {20, 8, 0}}});
    s.add(made(g), "Sheet", d3(20, 0, 0));
    Grid h;
    h.face({{{0, 0, 0}, {8, 0, 0}, {8, 8, 0}, {0, 8, 0}}});
    s.add(made(h), "Open", d3(30, 0, 0));
    Grid star; /* its cap has no triangles */
    star.face({{{0, 100, 0}, {59, -81, 0}, {-95, 31, 0}, {95, 31, 0}, {-59, -81, 0}}});
    Complex<C> k;
    BuildReport br;
    BuildPolicy opt;
    opt.allow_projectable_faces = false;
    UT_CHECK(star.b.build(k, br, opt));
    s.add(std::move(k), "Star", d3(35, 0, 0));
  }
  {
    Grid g;
    g.box({0, 0, 0}, {64, 64, 64});
    const I3 p[8] = {{8, 8, 8}, {56, 8, 8}, {56, 56, 8}, {8, 56, 8}, {8, 8, 56}, {56, 8, 56}, {56, 56, 56}, {8, 56, 56}};
    for (const auto &q : {std::vector<int>{0, 1, 2, 3}, {7, 6, 5, 4}, {4, 5, 1, 0}, {2, 6, 7, 3}, {3, 7, 4, 0}, {5, 6, 2, 1}}) {
      g.face({{p[q[0]], p[q[1]], p[q[2]], p[q[3]]}});
    }
    s.add(made(g), "Room", d3(40, 0, 0));
    s.add(box({0, 0, 0}, {8, 8, 8}), "Lamp", d3(40 + 20 * kU, 20 * kU, 20 * kU));
  }
  const int flat = s.add(box({0, 0, 0}, {8, 8, 8}), "Flat", d3(50, 0, 0));
  s.obj(flat).channels.set(cd::trs::kScale + 1, 0);
  o = s.run();
  UT_CHECK(o.status.ok() && o.overlaps == 0 && o.objects == 6 && o.pairs == 15 && o.notes.size() == 5);
  UT_CHECK(says(o, "Sheet", "1 of its faces bound nothing closed", true));
  UT_CHECK(says(o, "Open", "no closed part", false));
  UT_CHECK(says(o, "Room", "1 closed room or cavity", true));
  UT_CHECK(says(o, "Flat", "can't be inverted", false));
  UT_CHECK(note(o, "Star") && !note(o, "Star")->compared);
}

void test_moved()
{
  Scene s;
  const int a = s.add(box({0, 0, 0}, {16, 16, 16}), "A", d3(0, 0, 0));
  s.add(box({0, 0, 0}, {16, 16, 16}), "B", d3(17 * kU, 0, 0));
  UT_CHECK(s.run().overlaps == 0);
  move_vertices(s.r, s.data[0], [](d3 p) { return p[0] > 0 ? d3(20 * kU, p[1], p[2]) : p; });
  Scene::Out o = s.run();
  UT_CHECK(o.status.ok() && o.overlaps == 1 && o.notes.empty() && o.hits.size() == 1 && near(o.hits[0].ball, 3 * kU));
  UT_CHECK(s.run({a}).overlaps == 1);
  /* regions that were never built */
  s.add(box({0, 0, 0}, {16, 16, 16}, false), "C", d3(0, 15 * kU, 0));
  o = s.run();
  UT_CHECK(o.overlaps == 2 && pair(o.hits[0], "A", "B") != pair(o.hits[1], "A", "B"));
}

/* a stated solid that a move puts into another: nothing says what it is now */
void test_lost()
{
  Scene s;
  Grid g;
  g.box({0, 0, 0}, {16, 16, 16});
  g.box({32, 32, 32}, {80, 80, 80});
  Complex<C> k = made(g);
  for (uint32_t r = 1; r < k.regions.capacity(); r++) {
    if (k.regions.live(r)) {
      UT_CHECK(topo::set_occupancy(k, RegionRef(r), topo::Occupancy::Solid));
    }
  }
  s.add(std::move(k), "Two", d3(0, 0, 0));
  UT_CHECK(s.run().notes.empty());
  move_vertices(s.r, s.data[0], [](d3 p) { return p[0] <= 16 * kU ? p + d3(48 * kU, 48 * kU, 48 * kU) : p; });
  const Scene::Out o = s.run();
  UT_CHECK(says(o, "Two", "was judged again", true));
}

bool refused(const Scene::Out &o, const char *what)
{
  const bool ok = !o.status.ok() && std::string(o.status.message()).find(what) != std::string::npos;
  if (!ok) {
    fprintf(stderr, "  wanted \"%s\", got \"%s\"\n", what, o.status.ok() ? "ok" : o.status.message());
  }
  return ok;
}

void test_refusals()
{
  Scene s;
  UT_CHECK(s.run().pairs == 0); /* an empty scene */
  const int a = s.add(box({0, 0, 0}, {16, 16, 16}), "A", d3(0, 0, 0));
  const int bare = s.show(-1, "Bare", d3(0, 0, 0));
  UT_CHECK(s.run().pairs == 0 && s.run({a}).pairs == 0);
  UT_CHECK(refused(s.run({a, bare}), "objects[1]: this isn't an object that shows a complex"));
  UT_CHECK(refused(s.run({a, a}, true), "two objects or more"));
  UT_CHECK(refused(s.run({}, true), "onlyEachOther: this needs objects"));
  UT_CHECK(refused(s.run({}, false, -1), "tolerance"));
  UT_CHECK(refused(s.run({}, false, INFINITY), "tolerance"));
  cd::PropertyBag b = s.inputs({});
  litestl::util::Vector<cd::PropValue> list;
  list.append(cd::detail::pointerTo(s.r.lib, s.data[0])); /* a complex, not an object */
  UT_CHECK(b.set("objects", cd::PropValue::ofList(std::move(list))).ok());
  UT_CHECK(refused(s.run(std::move(b)), "objects[0]: this isn't an object"));
  s.obj(a).channels.set(cd::trs::kScale, 0);
  UT_CHECK(refused(s.run({a}), "objects[0]: its matrix can't be inverted"));
  s.obj(a).channels.set(cd::trs::kScale, 1);
  s.r.ctx.setScene(cd::BlockHandle());
  UT_CHECK(refused(s.run(), "no scene"));
}

template <typename Fn> void timed(const char *what, Fn &&fn)
{
  const auto t = std::chrono::steady_clock::now();
  fn();
  const std::chrono::duration<double, std::milli> d = std::chrono::steady_clock::now() - t;
  printf("  %-58s %9.2f ms\n", what, d.count());
}

void show_times()
{
  Scene s;
  s.add(box({-5120, -5120, -26}, {5120, 5120, 0}), "Floor", d3(0, 0, 0));
  for (int i = 0; i < 685; i++) {
    s.add(box({0, 0, 0}, {128, 128, 128}), "Part", d3((i % 27) * 0.7 - 19, (i / 27) * 0.7 - 19, i % 200 == 0 ? -0.01 : 0));
  }
  timed("685 boxes on a floor, 4 pairs overlapping (with checks)", [&] { UT_CHECK(s.run().overlaps == 4); });
  timed("one of them", [&] { UT_CHECK(s.run({201}).overlaps == 1); });
  Scene t;
  const int cube = t.block(box({0, 0, 0}, {128, 128, 128}));
  for (int i = 0; i < 685; i++) {
    t.show(cube, "Part", d3(0, 0, 0));
  }
  timed("685 boxes in one place", [&] {
    const Scene::Out o = t.run();
    UT_CHECK(o.overlaps == 685 * 342 && o.hits.size() == 1000);
  });
}

} // namespace

int main(int argc, char **argv)
{
  if (argc > 1 && std::string_view(argv[1]) == "--times") {
    show_times();
    return ut_test_end();
  }
  test_scene();
  test_notes();
  test_uncertain();
  test_moved();
  test_lost();
  test_refusals();
  {
    Rig r;
    UT_CHECK(described(r.rt, dcc::kComplexOverlapsCommand, true));
  }
  return ut_test_end();
}
