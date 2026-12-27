/* The wires of the block `ubertopo.Generated` as copies (dcc/proc/generated_wires.h): what a renderer gets, when the
 * list changes and when it doesn't, what stays with a wire, and clicks and rectangles on wires. The tubes themselves
 * are tested by test_shape_wire_tube.cc and test_shape_wire_list.cc.
 *
 *   test_dcc_proc_generated_wires          all tests
 *   test_dcc_proc_generated_wires --times  how long a line with 4,000 wires takes. By hand only */

#include "proc_barriers_proof.h"
#include "proc_generated_picks.h"
#include "proc_times.h"

#include "ubertopo/shape/wire/wire_list.h"

#include <cstring>

namespace {

namespace shape = ubertopo::shape;
using WiresPtr = std::shared_ptr<const dcc::GeneratedWires>;

/* ---- A line with a pole that can be moved ---- */

constexpr int kBumpInput = 3;

/* power_line_recipe(), with the input `bump` of the group `hills`: how much higher the ground is under the pole at
 * 150 m. @p wild gives every pole another height, so that hardly any two wires have one shape. */
Recipe line_with_bump(bool wild = false, const std::vector<Waypoint> &points = {})
{
  Recipe r = power_line_recipe();
  RecipeDef &hills = r.def("hills"), &site = r.def("site");
  hills.in(kBumpInput, "bump", "float");
  Steps s{hills};
  s.last = 300;
  const auto math = [&](const char *op, const Arg &a, const NamedArg &b) {
    return s.add("column.math", "values", {{"a", a}, b}, {Steps::text("op", op)});
  };
  const Arg distance = s.get(from_in(1), "distance");
  if (wild) {
    /* z -> 4 z (1 - z), again and again */
    Arg z = math("mul", distance, {"number", lit(1.0 / 45000)});
    for (int i = 0; i < 14; i++) {
      z = math("mul", math("mul", z, {"b", math("add", z, {"number", lit(-1.0)})}), {"number", lit(-4.0)});
    }
    hills.results[0].arg = math("mul", z, {"number", from_in(2)});
  }
  /* 1 - 100 (distance / 100 - 1.5)^2, which is above 0 for 20 m */
  const Arg off = math("sub", math("mul", distance, {"number", lit(0.01)}), {"number", lit(1.5)});
  Arg bump = math("mul", math("mul", off, {"b", off}), {"number", lit(-100.0)});
  bump = math("max", math("add", bump, {"number", lit(1.0)}), {"number", lit(0.0)});
  hills.results[0].arg = math("add", hills.results[0].arg, {"b", math("mul", bump, {"number", from_in(kBumpInput)})});
  for (size_t i = 0; i < site.nodes.size(); i++) {
    if (site.nodes[i].id == test::kHillsNode) {
      site.nodes[i].inputs.push_back({key(kBumpInput), lit(0.0)});
    }
  }
  if (!points.empty()) {
    for (size_t i = 0; i < site.nodes.size(); i++) {
      if (site.nodes[i].id == test::kPathNode) {
        site.nodes.erase(site.nodes.begin() + i);
        break;
      }
    }
    path(site, test::kPathNode, points, false);
  }
  return r;
}
bool bump(World &w, double metres)
{
  return w.edit(w.root, "Move", [=](cd::GraphEdit &g) {
    return g.setLiteral(cd::NodeId{test::kHillsNode}, key(kBumpInput), number(metres));
  });
}
bool spacing(World &w, double metres)
{
  return w.edit(w.root, "Closer", [=](cd::GraphEdit &g) {
    return g.setLiteral(cd::NodeId{test::kStationsNode}, "spacing", number(metres));
  });
}

/* ---- Lists ---- */

WiresPtr wires_of(World &w, const World::Shown &s)
{
  return w.data(s.block).shown->wires;
}
double list_version(World &w, const World::Shown &s)
{
  return w.data(s.block).instancesVersion();
}

using Key = std::pair<uint64_t, uint64_t>;
Key key_pair(const cd::Hash128 &h)
{
  return {h.hi, h.lo};
}
/* The tube of each wire, by the wire's key. */
std::map<Key, Key> tubes_by_wire(const cd::InstanceList &list)
{
  std::map<Key, Key> out;
  for (size_t i = 0; i < list.count(); i++) {
    out[key_pair(list.keys[i])] = key_pair(list.prototypes[list.prototype[i]].key);
  }
  return out;
}

/* A renderer's copy of the list, checked by coredcc, against the parts that are shown. */
void check_list(World &w, const World::Shown &s, cd::InstanceBuffers &copies)
{
  UT_CHECK(ok(copies.update(w.ctx, s.block)) && copies.valid());
  const cd::InstanceList &list = copies.list();
  const dcc::Generated &block = w.data(s.block);
  const MeshPtr mesh = w.mesh(s.block);
  UT_CHECK(list.count() == (mesh ? mesh->wires : 0) && w.member(s, "wires").asInt() == int64_t(list.count()));
  UT_CHECK((block.shown->wires != nullptr) == (list.count() > 0));
  shape::WireList want;
  proc::string why;
  if (mesh) {
    UT_CHECK(shape::build_wire_list({mesh->placements.data(), mesh->placements.size()}, shape::kMostWires, want, why));
  }
  UT_CHECK(want.count() == list.count() && want.tubes.size() == list.prototypes.size());
  UT_CHECK(std::equal(want.transforms.begin(), want.transforms.end(), list.transforms.begin(), list.transforms.end()));
  std::set<Key> keys;
  for (size_t i = 0; i < std::min(want.count(), list.count()); i++) {
    UT_CHECK(list.prototype[i] == want.tube[i] && block.instanceKey(int32_t(i)) == list.keys[i]);
    const int32_t material = cd::instanceMaterial(list, i, 0);
    UT_CHECK(material == want.material[i] && (material < 0 || list.materials[material] == want.materials[material]));
    keys.insert(key_pair(list.keys[i]));
  }
  UT_CHECK(keys.size() == list.count());
  UT_CHECK(block.instanceKey(-1) == cd::Hash128() && block.instanceKey(int32_t(list.count())) == cd::Hash128());

  /* the bounds are around both, and touch one of them on each side */
  const cd::Box3d box = block.localBounds();
  cd::Box3d both = cd::instanceBounds(list);
  if (mesh && mesh->vertex_count() > 0) {
    both.include(mesh->lo[0], mesh->lo[1], mesh->lo[2]);
    both.include(mesh->hi[0], mesh->hi[1], mesh->hi[2]);
  }
  UT_CHECK(box.empty() == both.empty());
  for (int c = 0; c < 3 && !both.empty(); c++) {
    UT_CHECK(box.min[c] <= both.min[c] && both.min[c] - box.min[c] < 1e-6);
    UT_CHECK(box.max[c] >= both.max[c] && box.max[c] - both.max[c] < 1e-6);
  }
}

/* The tubes, as a renderer gets them. */
void check_tubes(World &w, const World::Shown &s, const cd::InstanceBuffers &copies)
{
  const cd::GeometryAttribute attributes[] = {{"face", 1}, {"normal", 3}, {"uv", 2}, {"tangent", 4}};
  cd::GeometryBuffers buf;
  UT_CHECK(ok(buf.init(attributes)));
  const WiresPtr wires = wires_of(w, s);
  for (int32_t p = 0; p < int32_t(copies.list().prototypes.size()); p++) {
    UT_CHECK(ok(buf.update(w.ctx, copies, p)) && buf.valid() && ok(buf.validate()));
    shape::TubeMesh want;
    UT_CHECK(shape::make_tube(wires->list().tubes[p].shape, want) && want.vertex_count() == buf.vertexCount());
    const auto same = [](const auto &a, const auto &b) { return std::equal(a.begin(), a.end(), b.begin(), b.end()); };
    UT_CHECK(same(want.positions, buf.positions()) && same(want.indices, buf.indices()));
    UT_CHECK(buf.attributeGiven(1) && same(want.normals, buf.attribute(1)));
    const auto &faces = buf.attribute(0);
    UT_CHECK(buf.attributeGiven(0) && std::count(faces.begin(), faces.end(), 0.0f) == int64_t(faces.size()));
    /* one material for the whole tube, which its copies state */
    UT_CHECK(buf.materials().size() == 0 && copies.list().prototypes[p].materials.size() == 1);
    UT_CHECK(copies.list().prototypes[p].materials[0] == -1);
  }
}

void test_list()
{
  World w(power_line_recipe());
  const World::Shown s = w.show("Line", w.root);
  dcc::Generators gens(w.lib);
  cd::InstanceBuffers copies;
  /* before the first run */
  UT_CHECK(ok(copies.update(w.ctx, s.block)) && copies.valid() && copies.list().count() == 0);
  UT_CHECK(list_version(w, s) == 1);

  UT_CHECK(one_run(w, gens).wires == 32 && w.state(s.block) == State::Ready);
  check_list(w, s, copies);
  check_tubes(w, s, copies);
  UT_CHECK(copies.list().count() == 32 && list_version(w, s) > 1);
  UT_CHECK(w.list(s, "materials") == "concrete,porcelain,steel,wire,wood");
  UT_CHECK(str(copies.list().materials[0]) == "wire" && copies.list().materials.size() == 1);
  const uint32_t domains = w.data(s.block).domains();
  UT_CHECK(domains == (cd::domainBit(cd::ElementDomain::Face) | cd::domainBit(cd::ElementDomain::Instance)));

  /* a tube that isn't there */
  cd::GeometryBuffers buf;
  UT_CHECK(ok(buf.init({})));
  for (const int32_t bad : {-1, int32_t(copies.list().prototypes.size())}) {
    cd::GeometrySink sink(buf);
    UT_CHECK(w.data(s.block).fillPrototype(bad, sink).code() == cd::StatusCode::OutOfRange);
  }

  /* wires without a material of their own have that of the part they start at, or none */
  UT_CHECK(w.set(test::kWireMaterial, cd::PropValue::ofString("")));
  update(w, gens);
  check_list(w, s, copies);
  UT_CHECK(copies.list().materials.size() == 3 && w.list(s, "materials") == "concrete,porcelain,steel,wood");
  UT_CHECK(w.set(test::kPoleMaterial, cd::PropValue::ofString("")) && w.set(test::kOtherShare, number(0)));
  UT_CHECK(w.set_output(s, "earth_wires"));
  update(w, gens);
  check_list(w, s, copies);
  UT_CHECK(copies.list().count() == 8 && copies.list().materials.size() == 0);
  UT_CHECK(w.member(s, "materials").listSize() == 1 && w.list(s, "materials").empty());
  UT_CHECK(w.undo() && w.undo() && w.undo());
  UT_CHECK(w.set(test::kWireMaterial, cd::PropValue::ofString("steel")));
  update(w, gens);
  check_list(w, s, copies);
  UT_CHECK(w.list(s, "materials") == "concrete,porcelain,steel,wood");

  /* the list counts as memory of the block, and so does what the first pick makes */
  const cd::Box3d box = w.data(s.block).localBounds();
  const uint64_t before = w.lib.byteSize(s.block);
  UT_CHECK(before > uint64_t(w.mesh(s.block)->bytes() + wires_of(w, s)->list().bytes()));
  const int64_t unpicked = wires_of(w, s)->bytes();
  pick(w, view_from(double3(box.min[0] - 5, box.min[1] - 5, 30), double3(box.max[0], box.max[1], 0)), 400, 300);
  UT_CHECK(wires_of(w, s)->bytes() > unpicked && w.lib.byteSize(s.block) > before);
}

/* ---- What an edit changes ---- */

void test_changes()
{
  World w(line_with_bump());
  const World::Shown s = w.show("Line", w.root);
  dcc::Generators gens(w.lib);
  cd::InstanceBuffers copies;
  update(w, gens);
  check_list(w, s, copies);
  const std::map<Key, Key> first = tubes_by_wire(copies.list());
  const WiresPtr shown = wires_of(w, s);
  const double version = list_version(w, s), mesh_version = w.version(s.block);
  copies.clearChanged();

  /* a change that no wire sees: another mesh, and the list stays with all that was made for it */
  UT_CHECK(w.set(test::kPoleMaterial, cd::PropValue::ofString("larch")) && one_run(w, gens).changed);
  UT_CHECK(w.version(s.block) != mesh_version && list_version(w, s) == version && wires_of(w, s) == shown);
  check_list(w, s, copies);
  UT_CHECK(!copies.changed());

  /* a pole that moves takes the 8 wires at its two sides along; they and all others keep their keys */
  UT_CHECK(bump(w, 0.5) && w.state(s.block) == State::Stale && wires_of(w, s) == shown);
  update(w, gens);
  UT_CHECK(list_version(w, s) != version);
  check_list(w, s, copies);
  UT_CHECK(copies.changed());
  int same = 0;
  const std::map<Key, Key> moved = tubes_by_wire(copies.list());
  for (const auto &[wire, tube] : first) {
    const auto found = moved.find(wire);
    UT_CHECK(found != moved.end());
    same += found != moved.end() && found->second == tube;
  }
  UT_CHECK(moved.size() == 32 && same == 24);
  const double second = list_version(w, s);
  UT_CHECK(w.undo());
  update(w, gens);
  check_list(w, s, copies);
  UT_CHECK(tubes_by_wire(copies.list()) == first && list_version(w, s) != second && list_version(w, s) != version);

  /* a graph that fails shows no wires, and shows the same ones when it is repaired */
  const double before = list_version(w, s);
  UT_CHECK(w.set(test::kWireRadius, number(-1)) && one_run(w, gens).state == State::Failed);
  check_list(w, s, copies);
  const double failed = list_version(w, s);
  UT_CHECK(copies.list().count() == 0 && failed != before && w.data(s.block).localBounds().empty());
  UT_CHECK(w.set(test::kWireRadius, number(-2)) && one_run(w, gens).state == State::Failed);
  UT_CHECK(list_version(w, s) == failed);
  cd::GeometryBuffers buf;
  cd::GeometrySink sink(buf);
  UT_CHECK(ok(buf.init({})) && !w.data(s.block).fillPrototype(0, sink).ok());
  UT_CHECK(w.undo() && w.undo());
  update(w, gens);
  check_list(w, s, copies);
  UT_CHECK(tubes_by_wire(copies.list()) == first && list_version(w, s) != before && list_version(w, s) != failed);

  /* an output without wires, one with nothing else, and no graph */
  UT_CHECK(w.set_output(s, "poles"));
  update(w, gens);
  check_list(w, s, copies);
  const double none = list_version(w, s);
  UT_CHECK(copies.list().count() == 0 && w.triangles(s.block) > 0 && w.member(s, "wires").asInt() == 0);
  UT_CHECK(w.set_output(s, "arms"));
  update(w, gens);
  UT_CHECK(list_version(w, s) == none);
  UT_CHECK(w.set_output(s, "conductors"));
  update(w, gens);
  check_list(w, s, copies);
  UT_CHECK(copies.list().count() == 24 && w.triangles(s.block) == 0 && w.list(s, "materials") == "wire");
  UT_CHECK(ok(w.set_member(s, "graph", cd::PropValue())) && one_run(w, gens).state == State::NoGraph);
  check_list(w, s, copies);
  UT_CHECK(copies.list().count() == 0);
}

/* Random edits: the list is always the one that a new document with the same content has. */
void test_random_edits()
{
  auto w = std::make_unique<World>(line_with_bump());
  const World::Shown s = w->show("Line", w->root);
  w->history.clear(); /* so that no undo takes the graph away */
  dcc::Generators gens(w->lib);
  Random rng(5);
  std::map<double, Key> versions;
  int changed = 0;
  for (int i = 0; i < 40; i++) {
    const double value = 1 + rng.below(4);
    bool good = true;
    switch (rng.below(9)) {
    case 0:
      good = bump(*w, value / 8);
      break;
    case 1:
      good = spacing(*w, 30 + 10 * value);
      break;
    case 2:
      good = w->set(test::kPoleSeed, cd::PropValue::ofInt(int64_t(value)));
      break;
    case 3:
      good = w->set(test::kWireRadius, number(value < 2 ? -1 : value / 100));
      break;
    case 4:
      good = w->set(test::kSag, number(value / 2));
      break;
    case 5:
      good = w->set_output(s, value < 2 ? "" : value < 3 ? "conductors" : value < 4 ? "poles" : "earth_wires");
      break;
    case 6:
      good = w->set(test::kWireMaterial, cd::PropValue::ofString(value < 3 ? "copper" : "steel"));
      break;
    default:
      good = !w->history.canUndo() || w->undo();
    }
    UT_CHECK(good);
    update(*w, gens);
    World fresh(false);
    UT_CHECK(fresh.load(w->save()));
    dcc::Generators other(fresh.lib);
    update(fresh, other);
    const WiresPtr a = wires_of(*w, s), b = fresh.data(fresh.lib.find(s.id)).shown->wires;
    UT_CHECK((a != nullptr) == (b != nullptr) && (!a || a->list().content == b->list().content));
    const Key content = a ? Key(a->list().content.hi, a->list().content.lo) : Key();
    const auto [at, added] = versions.emplace(list_version(*w, s), content);
    UT_CHECK(at->second == content);
    changed += added;
  }
  UT_CHECK(changed > 8);
}

/* Blocks of one graph have a list each, with the same keys, so that a renderer needs the tubes only once. */
void test_two_blocks()
{
  World w(power_line_recipe());
  const World::Shown a = w.show("A", w.root), b = w.show("B", w.root);
  dcc::Generators gens(w.lib);
  update(w, gens);
  UT_CHECK(w.mesh(a.block) == w.mesh(b.block) && list_version(w, a) != list_version(w, b));
  cd::InstanceBuffers of_a, of_b;
  check_list(w, a, of_a);
  check_list(w, b, of_b);
  UT_CHECK(tubes_by_wire(of_a.list()) == tubes_by_wire(of_b.list()));
  cd::GeometryBuffers buf;
  UT_CHECK(ok(buf.init({})) && ok(buf.update(w.ctx, of_a, 0)));
  buf.clearChanged();
  UT_CHECK(ok(buf.update(w.ctx, of_b, 0)) && !buf.changed());
}

/* A wire that doesn't fit into floats is an error, also if a renderer could draw the rest. */
void test_too_large()
{
  World w(power_line_recipe());
  const World::Shown s = w.show("Line", w.root);
  dcc::Generators gens(w.lib);
  update(w, gens);
  UT_CHECK(w.set(test::kWireRadius, number(1e39)));
  const dcc::GeneratedRun run = one_run(w, gens);
  UT_CHECK(run.state == State::Failed && run.error.code == dcc::ProcError::Code::Output);
  UT_CHECK(w.error(s.block).find("a wire is too far away or too thick") != std::string::npos);
  UT_CHECK(!w.mesh(s.block) && !w.data(s.block).shown->picking && !wires_of(w, s) && w.member(s, "wires").asInt() == 0);
  UT_CHECK(w.data(s.block).localBounds().empty());
  UT_CHECK(update(w, gens).size() == 0); /* it says so once */
  UT_CHECK(w.undo() && one_run(w, gens).state == State::Ready && wires_of(w, s));
}

/* ---- Picking ---- */

/* Only wires, no face: the bounds, clicks and rectangles are those of the tubes. */
void test_only_wires()
{
  World w(power_line_recipe());
  const World::Shown s = w.show("Line", w.root);
  dcc::Generators gens(w.lib);
  UT_CHECK(w.set_output(s, "conductors") && w.set(test::kWireRadius, number(0.05)));
  update(w, gens);
  UT_CHECK(w.state(s.block) == State::Ready && w.mesh(s.block)->vertex_count() == 0);
  check("Only wires", w, s, 300, 21);
  put(w, s, double3(0, 2, 0), double3(1, 0, 0), double3(0, 0, 0.5), double3(100, -7, 3));
  check("Only wires, stretched and mirrored", w, s, 300, 22);
}

/* The middle of a wire, in the world of an object that wasn't moved, and of the straight line between its ends. */
struct Middle {
  double3 wire, chord, along;
};
Middle middle_of(const dcc::GeneratedWires &wires, size_t place)
{
  const shape::WireList &list = wires.list();
  shape::TubeMesh tube;
  UT_CHECK(shape::make_tube(list.tubes[list.tube[place]].shape, tube));
  const float *m = &list.transforms[12 * place];
  const auto ring = [&](uint32_t first) {
    double3 sum(0, 0, 0);
    for (uint32_t i = 0; i < shape::kTubeSides; i++) {
      const float *p = &tube.positions[3 * size_t(first + i)];
      for (int r = 0; r < 3; r++) {
        const double at = m[4 * r] * double(p[0]) + m[4 * r + 1] * double(p[1]) + m[4 * r + 2] * double(p[2]);
        sum[r] += (at + m[4 * r + 3] + list.origin[r]) / shape::kTubeSides;
      }
    }
    return sum;
  };
  const uint32_t rings = tube.vertex_count() / shape::kTubeSides;
  Middle out;
  const double3 a = ring(0), b = ring((rings - 1) * shape::kTubeSides);
  out.chord = along(along(double3(0, 0, 0), 0.5, a), 0.5, b);
  out.along = unit(minus(b, a));
  /* between the two rings next to the middle, or at the one in the middle */
  out.wire = along(along(double3(0, 0, 0), 0.5, ring((rings - 1) / 2 * shape::kTubeSides)), 0.5,
                   ring(rings / 2 * shape::kTubeSides));
  return out;
}

/* A rectangle takes a wire that it touches, and not one that only has it in its box. */
void test_rectangles()
{
  World w(power_line_recipe());
  const World::Shown s = w.show("Line", w.root);
  dcc::Generators gens(w.lib);
  UT_CHECK(w.set_output(s, "earth_wires")); /* one above the other in no view from the side */
  update(w, gens);
  const WiresPtr wires = wires_of(w, s);
  UT_CHECK(wires && wires->list().count() == 8);
  for (size_t i = 0; wires && i < wires->list().count(); i++) {
    const Middle m = middle_of(*wires, i);
    const double3 across = unit(cross(m.along, double3(0, 0, 1)));
    const cd::ViewMath view = view_from(along(m.wire, 12, across), m.wire);
    const auto around = [&](const double3 &at, double half) {
      const cd::ViewPoint p = view.project(at);
      return view.regionFromRect(p.x - half, p.y - half, p.x + half, p.y + half);
    };
    /* in the air between the wire and the straight line, which is in the box of the wire */
    const double3 air = along(m.wire, 0.5, minus(m.chord, m.wire));
    UT_CHECK(m.chord[2] - m.wire[2] > 0.3);
    UT_CHECK(wires_in(w, s, around(air, 5)).empty() && !object_in(w, around(air, 5)));
    UT_CHECK(wires_in(w, s, around(m.wire, 5)) == std::set<uint32_t>{uint32_t(i)} && object_in(w, around(m.wire, 5)));
    UT_CHECK(faces_in(w, s, around(m.wire, 5)).empty());
    /* narrower than the wire, whose corners are all outside */
    const double pixels = view.project(along(m.wire, 0.006, double3(0, 0, 1))).y - view.project(m.wire).y;
    UT_CHECK(wires_in(w, s, around(m.wire, std::fabs(pixels) / 4)).size() == 1);
  }
  const cd::Box3d box = w.data(s.block).localBounds();
  const double3 middle((box.min[0] + box.max[0]) / 2, (box.min[1] + box.max[1]) / 2, box.max[2]);
  const cd::ViewMath far = view_from(along(middle, 1, double3(-100, -400, 100)), middle);
  UT_CHECK(wires_in(w, s, far.regionFromRect(0, 0, 800, 600)).size() == 8);
  UT_CHECK(elements_in(w, s, far.regionFromRect(0, 0, 800, 600), cd::ElementDomain::Point).empty());
}

/* Clicks near a wire, with a part of the line behind it and with nothing behind it. */
void test_near_wires()
{
  World w(power_line_recipe());
  const World::Shown s = w.show("Line", w.root);
  dcc::Generators gens(w.lib);
  update(w, gens);
  const Drawn drawn(w, s);
  cd::PickOptions wide;
  wide.radius = 12;
  cd::PickOptions one = wide;
  one.maxHits = 1;
  Random rng(31);
  int walls = 0, skies = 0;
  for (int i = 0; i < 4000 && (walls < 20 || skies < 20); i++) {
    const auto corner = [&](size_t from, size_t to) {
      const Drawn::Triangle &t = drawn.triangles[from + size_t(rng.below(int(to - from)))];
      return along(along(double3(0, 0, 0), 0.5, t.p[0]), 0.5, t.p[1]);
    };
    const double3 wire = corner(drawn.of_faces, drawn.triangles.size()), behind = corner(0, drawn.of_faces);
    const double3 way = minus(behind, wire);
    if (dot(way, way) < 0.01 || way[0] * way[0] + way[1] * way[1] < 1e-4) {
      continue;
    }
    const cd::ViewMath view = view_from(along(wire, -3, unit(way)), behind);
    const auto met = [&](double x, double y) { return first_met(drawn, view.rayFromPixel(x, y)); };
    const Met there = met(400, 300), beside = met(400, 309);
    if (!there.clear || !beside.clear || !drawn.is_wire(there.face) || drawn.is_wire(beside.face)) {
      continue;
    }
    const uint32_t place = there.face - drawn.mesh->faces;
    for (const cd::PickOptions &options : {cd::PickOptions(), wide, one}) {
      const Hits on = pick(w, view, 400, 300, options);
      UT_CHECK(on.size() > 0 && on[0].instance == int32_t(place) && on[0].element == 0);
      const Hits off = pick(w, view, 400, 309, options);
      if (beside.face != PlacedMesh::kNoFace) {
        /* what is under the cursor comes before a wire beside it */
        UT_CHECK(off.size() > 0 && dcc::picture_face(*drawn.mesh, off[0]) == beside.face);
      }
      else {
        UT_CHECK(options.radius > 0 ? off.size() > 0 && !off[0].covers() : off.size() == 0);
      }
    }
    (beside.face != PlacedMesh::kNoFace ? walls : skies)++;
  }
  printf("clicks beside wires: %d with a face behind, %d with nothing behind\n", walls, skies);
  UT_CHECK(walls >= 20 && skies >= 20);
}

/* ---- Times ---- */

void times()
{
  World w(line_with_bump(true, {{"a", 0, 0, 0}, {"b", 10000, 3000, 0}, {"c", 20000, 0, 0}, {"d", 30000, 3000, 0},
                                {"e", 40000, 0, 0}}));
  const World::Shown s = w.show("Line", w.root);
  dcc::Generators gens(w.lib);
  update(w, gens);
  UT_CHECK(w.state(s.block) == State::Ready);
  const WiresPtr wires = wires_of(w, s);
  if (!wires) {
    fprintf(stderr, "%s\n", w.error(s.block).c_str());
    return;
  }
  printf("%d wires, %d tubes, %.1f KB\n", int(wires->list().count()), int(wires->list().tubes.size()),
         wires->bytes() / 1024.0);
  const MeshPtr mesh = w.mesh(s.block);
  const std::span<const PlacedMesh::Placement> placements(mesh->placements.data(), mesh->placements.size());
  line("the list", median_ms(9, [&] {
         shape::WireList list;
         proc::string why;
         UT_CHECK(shape::build_wire_list(placements, shape::kMostWires, list, why));
       }));
  cd::InstanceBuffers copies;
  line("coredcc's copy of the list", median_ms(9, [&] {
         cd::InstanceBuffers fresh;
         UT_CHECK(ok(fresh.update(w.ctx, s.block)));
       }));
  UT_CHECK(ok(copies.update(w.ctx, s.block)));
  line("all tubes, through coredcc", median_ms(5, [&] {
         cd::GeometryBuffers buf;
         const cd::GeometryAttribute normal[] = {{"normal", 3}};
         UT_CHECK(ok(buf.init(normal)));
         for (int32_t p = 0; p < int32_t(copies.list().prototypes.size()); p++) {
           UT_CHECK(ok(buf.update(w.ctx, copies, p)));
         }
       }));

  UT_CHECK(ok(cd::evaluateScene(w.ctx)));
  const cd::Box3d box = w.data(s.block).localBounds();
  const double3 middle((box.min[0] + box.max[0]) / 2, (box.min[1] + box.max[1]) / 2, 0);
  const auto region_time = [&](const char *what, const cd::ViewRegion &region) {
    using Domain = cd::ElementDomain;
    const std::pair<const char *, Domain> domains[] = {
        {"faces", Domain::Face}, {"wires", Domain::Instance}, {"objects", Domain::None}};
    for (const auto &[name, domain] : domains) {
      litestl::util::Vector<cd::RegionHit> hits;
      const double ms = median_ms(9, [&] {
        UT_CHECK(ok(cd::pickRegion(w.ctx, w.scene, region, domain, {}, hits)));
      });
      const int found = hits.size() > 0 ? int(hits[0].elements.size()) : 0;
      line((std::string(what) + ", " + name + " (" + std::to_string(found) + ")").c_str(), ms);
    }
  };
  /* farther than view_from() sees */
  const auto look = [&](const double3 &eye, const double3 &target) {
    cd::View view;
    view.viewport[2] = 800, view.viewport[3] = 600;
    view.depthRange = cd::DepthRange::ZeroToOne;
    view.view = litestl::math::lookAt(eye, target, double3(0, 0, 1));
    view.proj = litestl::math::perspective(0.8, 800.0 / 600.0, 1.0, 200000.0, view.depthRange, false);
    cd::ViewMath math;
    UT_CHECK(ok(math.set(view)));
    return math;
  };
  const cd::ViewMath high = look(along(middle, 1, double3(0, -20000, 40000)), middle);
  line("the first pick", median_ms(1, [&] { pick(w, high, 400, 300); }));
  region_time("a rectangle around all", high.regionFromRect(0, 0, 800, 600));
  region_time("half of it", high.regionFromRect(0, 0, 400, 600));
  const cd::ViewMath end = look(double3(-200, -60, 60), double3(10000, 3000, 0));
  region_time("along the line, narrow", end.regionFromRect(380, 0, 420, 600));
  region_time("along the line, flat", end.regionFromRect(0, 295, 800, 305));
  region_time("in the air", end.regionFromRect(0, 0, 300, 100));
  const Middle m = middle_of(*wires, wires->list().count() / 2);
  const cd::ViewMath near = view_from(along(m.wire, 1, double3(3, -9, 2)), m.wire);
  line("a click on a wire, from 10 m", median_ms(21, [&] { UT_CHECK(pick(w, near, 400, 300).size() > 0); }));
  line("a click along the line", median_ms(21, [&] { pick(w, end, 400, 300); }));

  double by = 0;
  line("a moved pole: the whole update", median_ms(7, [&](int) { UT_CHECK(bump(w, by += 0.125)); },
                                                   [&] { update(w, gens); }));
  UT_CHECK(bump(w, by += 0.125));
  const dcc::GeneratedRun run = one_run(w, gens);
  printf("  of which: run %.1f ms, mesh and list %.1f ms\n", run.run_ms, run.mesh_ms);
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--times")) {
    times();
    return ut_test_end();
  }
  test_list();
  test_changes();
  test_random_edits();
  test_two_blocks();
  test_too_large();
  test_only_wires();
  test_rectangles();
  test_near_wires();
  return ut_test_end();
}
