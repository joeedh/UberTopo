/* shape/: body.finish and the type `body`: its columns, every error, the saved form, renaming, sizes, and a building
 * as a prototype (docs/plans/2026-12-24-simple-building/). test_shape_extrude.cc has the regions of whole buildings.
 *
 *   test_shape_body            all tests
 *   test_shape_body --hashes   prints the hashes that every compiler has to give, after a change
 *   test_shape_body --measure  prints the estimates of memory beside what is allocated
 *   test_shape_body --times    measures; nothing is compared with a limit */

#include "support/proc_data.h"
#include "support/proc_op_times.h"
#include "support/proc_sizes.h"
#include "support/shape_build.h"
#include "support/shape_saved.h"

#include "ubertopo/topo/builder.h"
#include "ubertopo/topo/freeze.h"
#include "ubertopo/topo/regions.h"

#include <cmath>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using shape::FaceLoops, shape::FaceValues, shape::kStep, shape::ShapeMaker, shape::StepPoint;

namespace {

/* ---- Columns ---- */

void test_columns()
{
  DefMaker d(build_table(), "d1");
  const std::string shape = add_building(d, {kCourtyard, equal_storeys(2, 3), 0, 1});
  const std::string faces = d.add("shape.faces", {{"shape", shape}});
  std::string walls = add_filter(d, faces, "class", "wall");
  walls = set_column(d, walls, "material", d.add("column.text", {{"rows", walls}, {"text", text_value("brick")}}));
  walls = set_column(d, walls, "thickness", get_column(d, walls, "height"));
  walls = set_column(d, walls, "note", get_column(d, walls, "number"));
  const std::string changed = d.add("shape.set_faces", {{"shape", shape}, {"faces", walls}});
  Value inside[3];
  inside[1].i = 1;
  inside[2].i = 2;
  d.out("shape", changed);
  for (const Value &v : inside) {
    d.out("body", d.add("body.finish", {{"shape", changed}, {"inside", v}}));
  }
  BuildingBench b(d);
  b.run_ok();
  UT_CHECK(!(b.r.outputs[1].hash() == b.r.outputs[2].hash()) && !(b.r.outputs[1].hash() == b.r.outputs[3].hash()));
  const Shape &s = b.shape(0);
  const topo::Occupancy want[3] = {topo::Occupancy::Empty, topo::Occupancy::Solid, topo::Occupancy::Unknown};
  for (int i = 0; i < 3; i++) {
    const Body &body = b.body(1 + i);
    const auto &k = body.k;
    k.regions.for_each_live([&](uint32_t r) {
      UT_CHECK(topo::occupancy(k, topo::RegionRef(r)) == (r == 0 ? topo::Occupancy::Empty : want[i]));
    });
    std::string names;
    for (const Vector<string, 1> *list : {&body.classes, &body.materials}) {
      for (const string &name : *list) {
        names += "[" + std::string(name.c_str()) + "]";
      }
    }
    UT_CHECK(is_text(names, "[floor][parapet][roof][wall][][brick]"));
    const auto *name = topo::attr::find<shape::FaceClassName>(k.faces.group());
    const auto *material = topo::attr::find<shape::FaceMaterialName>(k.faces.group());
    const auto *thickness = topo::attr::find<shape::FaceThickness>(k.faces.group());
    const auto *draw_key = topo::attr::find<shape::FaceDrawKey>(k.faces.group());
    UT_CHECK(name && material && thickness && draw_key);
    k.faces.for_each_live([&](uint32_t f) {
      const int row = s.faces().ids()->all().index_of(k.face_id(topo::FaceRef(f)));
      UT_CHECK(row >= 0 && view(body.classes[(*name)[f]]) == s.face_class(row));
      UT_CHECK(view(body.materials[(*material)[f]]) == s.material(row) && (*thickness)[f] == s.thickness(row));
      UT_CHECK((*draw_key)[f] == (*s.faces().draw_keys())[row]);
      UT_CHECK(k.side_hint(topo::FaceRef(f), 0) == s.side(row, 0));
      UT_CHECK(k.side_hint(topo::FaceRef(f), 1) == s.side(row, 1));
    });
    k.verts.for_each_live([&](uint32_t v) {
      const int at = s.point_ids()->all().index_of(k.vert_id(topo::VertRef(v)));
      const auto p = k.pos(topo::VertRef(v));
      const StepPoint q = at >= 0 ? (*s.places())[at] : StepPoint();
      UT_CHECK(at >= 0 && p[0].raw == q.x && p[1].raw == q.y && p[2].raw == q.z);
    });
  }
}

/* ---- Faults ---- */

/* Two storeys, 10 by 6 m, that a test spoils before body.finish. */
struct Spoiled : BuildingBench {
  explicit Spoiled(bool full = false)
  {
    DefMaker d(*table, "d1");
    const std::string shape = d.add("test.change", {{"shape", add_building(d, {kRectangle, equal_storeys(2, 3)})}});
    const std::string body = add_finish(d, shape, full);
    d.out("body", body);
    d.out("int", other_output(body, "bent"));
    use_defs(*this, {&d});
  }
  bool refuses(ShapeChange change, const char *part)
  {
    change_with(4, std::move(change));
    return fails(ErrorCode::OpFailed, part);
  }
  /** The number of bent faces. */
  int64_t passes(ShapeChange change)
  {
    change_with(4, std::move(change));
    run_ok();
    return whole_number(1);
  }
};
PersistentId space_of(const Shape &s, int storey)
{
  return (*s.spaces().ids())[storey];
}
/* Another loop for a face. */
void add_loop(ShapeMaker &m, int face, std::initializer_list<StepPoint> points)
{
  FaceLoops loops = m.loops(face);
  loops.append(loop_of(m, points));
  m.set_loops(face, loops);
}
/* A box whose faces look out. */
void add_box(ShapeMaker &m, double x, double y, double z, double height, PersistentId front, PersistentId back)
{
  const double X = x + 1, Y = y + 1, Z = z + height;
  add_sheet(m, "box 0", {at(x, y, z), at(x, Y, z), at(X, Y, z), at(X, y, z)}, front, back);
  add_sheet(m, "box 1", {at(x, y, Z), at(X, y, Z), at(X, Y, Z), at(x, Y, Z)}, front, back);
  add_sheet(m, "box 2", {at(x, y, z), at(X, y, z), at(X, y, Z), at(x, y, Z)}, front, back);
  add_sheet(m, "box 3", {at(X, y, z), at(X, Y, z), at(X, Y, Z), at(X, y, Z)}, front, back);
  add_sheet(m, "box 4", {at(X, Y, z), at(x, Y, z), at(x, Y, Z), at(X, Y, Z)}, front, back);
  add_sheet(m, "box 5", {at(x, Y, z), at(x, y, z), at(x, y, Z), at(x, Y, Z)}, front, back);
}

/* What the builder refuses. */
void test_face_faults()
{
  Spoiled b;
  UT_CHECK(b.passes([](ShapeMaker &, const Shape &) {}) == 0);
  UT_CHECK(b.refuses(
      [](ShapeMaker &m, const Shape &) { add_sheet(m, "line", {at(20, 0, 0), at(21, 0, 0), at(23, 0, 0)}); },
      "body.finish: the face \"line\" (row 11) has a loop without area"));
  UT_CHECK(b.refuses(
      [](ShapeMaker &m, const Shape &) {
        add_sheet(m, "eight", {at(20, 0, 0), at(21, 0, 0), at(21, 1, 0), at(20, 0, 0), at(20, 1, 0), at(19, 1, 0)});
      },
      "body.finish: the face \"eight\" (row 11) goes through one point twice"));
  UT_CHECK(b.refuses(
      [](ShapeMaker &m, const Shape &) {
        add_sheet(m, "bow", {at(20, 0, 0), at(21, 1, 1), at(21, 0, 0.2), at(20, 1, 0.9)});
      },
      "body.finish: the face \"bow\" (row 11) isn't flat, and so bent that it can't be filled"));
  UT_CHECK(b.refuses(
      [](ShapeMaker &m, const Shape &) { add_loop(m, 1, {at(2, 0, 1), at(3, 0, 1), at(3, 0, 2), at(2, 0, 2)}); },
      "the face \"wall\" at the corner \"a\" of storey 0 (row 1) has a hole that runs the same way round "
      "as its outline"));
  UT_CHECK(b.refuses([](ShapeMaker &m, const Shape &) { add_loop(m, 1, {at(0, 0, 0), at(2, 0, 2), at(3, 0, 1)}); },
                     "(row 1) has two loops that meet in a point"));
  UT_CHECK(b.refuses(
      [](ShapeMaker &m, const Shape &) {
        add_sheet(m, "line", {at(20, 0, 0), at(21, 0, 0), at(23, 0, 0)});
        add_sheet(m, "other", {at(20, 0, 5), at(21, 0, 5), at(23, 0, 5)});
      },
      "has a loop without area; other faces with a fault: 1"));

  /* a bent face is no fault, but it is counted */
  UT_CHECK(b.passes([](ShapeMaker &m, const Shape &) {
    add_sheet(m, "sail", {at(20, 0, 0), at(21, 0, 0), at(21, 1, 0.5), at(20, 1, 0)});
  }) == 1);
}

/* Faces that touch, and rooms that don't fit the spaces. */
void test_room_faults()
{
  Spoiled b;
  UT_CHECK(b.refuses(
      [](ShapeMaker &m, const Shape &) { m.add_face(test_id("double"), {}, m.values(1), m.loops(1)); },
      "body.finish: of these faces, which meet at an edge, some lie on each other: the face \""));
  UT_CHECK(b.refuses(
      [](ShapeMaker &m, const Shape &s) {
        const PersistentId box = test_id("box");
        m.add_space(box, {}, {"box"});
        add_box(m, 2, 2, 0, 3, space_of(s, 0), box); /* all its corners are on the two floors */
      },
      " touches or crosses the face \""));
  /* a window without a pane */
  UT_CHECK(b.refuses(
      [](ShapeMaker &m, const Shape &) { add_loop(m, 1, {at(2, 0, 1), at(2, 0, 2), at(3, 0, 2), at(3, 0, 1)}); },
      "body.finish: the space of storey 0 isn't closed: it should be "));
  /* a room that nobody named, and a wall that says that both its sides are outside */
  UT_CHECK(b.refuses([](ShapeMaker &m, const Shape &s) { add_box(m, 2, 2, 1, 1, space_of(s, 0), {}); },
                     " should be the outside, but there is a closed room, which needs a space"));
  UT_CHECK(b.refuses(
      [](ShapeMaker &m, const Shape &) {
        FaceValues v = m.values(1);
        v.side[1] = {};
        m.set_values(1, v);
      },
      "body.finish: behind the face \"wall\" at the corner \"a\" of storey 0 (row 1) should be the outside, "
      "but there is the space of storey 0"));
  /* a hole in the floor between the storeys */
  UT_CHECK(b.refuses(
      [](ShapeMaker &m, const Shape &) { add_loop(m, 5, {at(2, 2, 3), at(2, 3, 3), at(3, 3, 3), at(3, 2, 3)}); },
      " are one room, with nothing between them: the one is "));
  /* both storeys have one space */
  UT_CHECK(b.refuses(
      [](ShapeMaker &m, const Shape &s) {
        for (int face = 0; face < m.faces(); face++) {
          FaceValues v = m.values(face);
          for (PersistentId &side : v.side) {
            side = side == space_of(s, 1) ? space_of(s, 0) : side;
          }
          m.set_values(face, v);
        }
        m.remove_space(space_of(s, 1));
      },
      "body.finish: the space of storey 0 is two rooms: one is "));
  UT_CHECK(b.refuses([](ShapeMaker &m, const Shape &) { m.add_space(test_id("attic"), {}, {"attic"}); },
                     "body.finish: no face borders on the space \"attic\""));

  /* with a space for it, a box in a room is right */
  Spoiled full(true);
  UT_CHECK(full.passes([](ShapeMaker &m, const Shape &s) {
    const PersistentId box = test_id("box");
    m.add_space(box, {}, {"box"});
    add_box(m, 2, 2, 1, 1, space_of(s, 0), box);
  }) == 0);
  UT_CHECK(full.body(0).k.regions.live_count() == 4);
}

/* What only the full check finds. */
void test_full_check()
{
  const ShapeChange fence = [](ShapeMaker &m, const Shape &) {
    add_sheet(m, "fence", {at(5, -1, 1), at(5, 1, 1), at(5, 1, 2), at(5, -1, 2)});
  };
  UT_CHECK(Spoiled().passes(fence) == 0);
  Spoiled full(true);
  UT_CHECK(full.refuses(fence, "the face \"wall\" at the corner \"a\" of storey 0 (row 1)"));
  UT_CHECK(full.refuses(fence, "the face \"fence\" (row 11)"));
  /* a box that stands on the floor without an edge there */
  const ShapeChange standing = [](ShapeMaker &m, const Shape &s) {
    const PersistentId box = test_id("box");
    m.add_space(box, {}, {"box"});
    add_box(m, 2, 2, 0, 1, space_of(s, 0), box);
  };
  UT_CHECK(full.refuses(standing, "the face \"box 0\" (row 11)"));
  UT_CHECK(full.refuses(standing, "the face \"floor\" of storey 0 (row 0)"));
  UT_CHECK(full.refuses(
      [](ShapeMaker &m, const Shape &) {
        add_sheet(m, "bow", {at(20, 0, 0), at(22, 2, 0), at(22, 0, 0), at(20, 1, 0)});
      },
      "body.finish: the face \"bow\" (row 11): "));
}

/* A shape without faces gives a body without faces. */
void test_empty()
{
  DefMaker d(build_table(), "d1");
  const std::string empty = add_finish(d, d.add("shape.empty", {}), true);
  const std::string full = add_finish(d, add_building(d, {kRectangle, {{0, 3}}}));
  d.out("body", empty);
  d.out("body", d.add("switch.body", {{"choice", flag_value(true)}, {"no", empty}, {"yes", full}}));
  BuildingBench b(d);
  b.run_ok();
  UT_CHECK(b.body(0).k.faces.live_count() == 0 && b.body(0).k.regions.live_count() == 1);
  UT_CHECK(b.body(0).classes.size() == 0 && b.body(1).k.faces.live_count() == 6);
  const SavedForm form(shape::kBodyType);
  form.check(b.body(0), 16);
  UT_CHECK(good_size("two bodies, one without faces", measure(b)));
}

/* ---- The saved form and renaming ---- */

void test_saved()
{
  const Built b({kEll, equal_storeys(2, 3), 0, 1});
  const Body &body = b.body(1);
  const SavedForm form(shape::kBodyType);
  UT_CHECK(form.fns.complete());
  form.check(body, 61);
  form.check_rename(body);
  form.check_rename(Built({kCourtyard, equal_storeys(3, 3)}).body(1));

  /* bodies that body.finish doesn't make, with a correct hash */
  const auto refuses = [&](const std::function<void(Body &)> &change, const char *part) {
    Body other = body;
    change(other);
    return form.refuses(other, part);
  };
  constexpr const char *kNames = "the names of a body aren't sorted, or nothing has one of them";
  constexpr const char *kWrong = "a face or a vertex of a body has a wrong id, thickness or name";
  constexpr const char *kOther = "a complex that body.finish doesn't make";
  UT_CHECK(refuses([](Body &o) { std::swap(o.classes[0], o.classes[1]); }, kNames));
  UT_CHECK(refuses([](Body &o) { o.materials.append("wood"); }, kNames));
  UT_CHECK(refuses([](Body &o) { o.materials.clear(); }, kWrong));
  const auto thickness = [](Body &o) { return topo::attr::ensure<shape::FaceThickness>(o.k.faces.group()); };
  UT_CHECK(refuses([&](Body &o) { thickness(o)->set(0, NAN); }, kWrong));
  UT_CHECK(refuses([](Body &o) { o.k = topo::thaw(o.k); }, kOther));
  UT_CHECK(refuses(
      [](Body &o) {
        using Note = topo::AttrDef<"note", litestl::attr::Column<uint32_t>>;
        topo::attr::ensure<Note>(o.k.faces.group())->set(0, 1);
      },
      kOther));
  UT_CHECK(refuses(
      [](Body &o) {
        /* a complex as another part of the program makes it */
        topo::Builder<geom::Lattice> builder;
        topo::BuildReport built;
        topo::RegionReport regions;
        o = Body();
        UT_CHECK(builder.build(o.k, built) && topo::build_regions(o.k, regions));
        UT_CHECK(topo::freeze(o.k) == topo::FreezeResult::Ok);
      },
      "a complex without the columns of a body"));

  /* no bytes, and bytes of a shape */
  string why;
  UT_CHECK(!form.read("", why) && !form.read(SavedForm(shape::kShapeType).bytes(b.made()), why));
}

/* A body keeps its value in a saved state. */
void test_state()
{
  DefMaker d(build_table(), "d1");
  const std::string shape = add_building(d, {kEll, equal_storeys(2, 3)}), body = add_finish(d, shape);
  for (const auto &[type, value] : {std::pair("shape", shape), std::pair("body", body)}) {
    const std::string read = d.add((std::string("feedback.read.") + type).c_str(), {{"initial", value}});
    d.add((std::string("feedback.write.") + type).c_str(), {{"pair", other_output(read, "pair")}, {"value", value}});
    d.out(type, read);
  }
  BuildingBench b(d);
  b.run_ok();
  const string saved = write_state(*b.table, b.state);
  State state;
  Error error;
  UT_CHECK(b.state.entries.size() == 2 && read_state(view(saved), *b.table, b.limits, state, error));
  UT_CHECK(hash_state(state) == hash_state(b.state) && write_state(*b.table, state) == saved);
  const Hash128 hashes[] = {b.r.outputs[0].hash(), b.r.outputs[1].hash()};
  b.state = state;
  b.cache.clear();
  b.run_ok();
  UT_CHECK(b.r.outputs[0].hash() == hashes[0] && b.r.outputs[1].hash() == hashes[1] && b.r.dropped.size() == 0);
}

/* ---- Prototypes ---- */

/* An outline somewhere in the world becomes a building at the origin, and its placement puts it back. */
void test_placed()
{
  const double angle = 0.7, east = 431250.678, north = -98765.432;
  Outline world = kEll;
  for (OutlineCorner &c : world) {
    const double x = c.x, y = c.y;
    c.x = std::cos(angle) * x - std::sin(angle) * y + east;
    c.y = std::sin(angle) * x + std::cos(angle) * y + north;
  }
  DefMaker d(build_table(), "d1");
  const std::string outline = d.add("profile.make", {{"corners", outline_list(world)}});
  const std::string fitted = d.add("frame.fit", {{"profile", outline}});
  const std::string storeys = d.add("storey.rows", {{"items", storey_list(equal_storeys(2, 3))}});
  const std::string body = add_finish(d, d.add("extrude", {{"profile", fitted}, {"storeys", storeys}}), true);
  const std::string part = d.add("proto.make.body", {{"content", body}});
  d.out("coll", d.add("place.set", {{"prototype", part}, {"frame", other_output(fitted, "frame")}}));
  BuildingBench b(d);
  b.run_ok();
  const Placements items = placements_of(b.coll(0));
  UT_CHECK(items.size() == 1);
  const Prototype &made = as_prototype(*b.coll(0).find("prototype")->prototypes()[0]);
  const Body &house = static_cast<const Body &>(*made.content().object());
  std::map<int, int> found; /* by corner and level */
  house.k.verts.for_each_live([&](uint32_t v) {
    const auto p = house.k.pos(topo::VertRef(v));
    const double local[3] = {double(p[0].raw) * kStep, double(p[1].raw) * kStep, double(p[2].raw) * kStep};
    double placed[3];
    items.matrix(0).point(local, placed);
    for (int i = 0; i < int(world.size()); i++) {
      for (int level = 0; level <= 2; level++) {
        const double want[3] = {world[i].x, world[i].y, level * 3.0};
        found[i * 3 + level] += is_near(placed, want, kStep);
      }
    }
  });
  UT_CHECK(found.size() == 18 && house.k.verts.live_count() == 18);
  for (const auto &[corner, count] : found) {
    UT_CHECK(count == 1);
  }
}

/* ---- Sizes and times ---- */

Size body_size(const Building &building)
{
  DefMaker d(build_table(), "d1");
  d.out("body", add_finish(d, add_building(d, building)));
  BuildingBench b(d);
  b.run_ok();
  return measure(b);
}
Size size_of_one(const Body &body)
{
  string why;
  const int64_t before = allocated_bytes();
  const ObjectPtr copy = SavedForm(shape::kBodyType).fns.rename(body, IdMap(), why);
  return {SavedForm(shape::kBodyType).fns.bytes(*copy), allocated_bytes() - before};
}
std::vector<std::pair<const char *, Building>> sizes()
{
  return {{"6 faces", {kRectangle, equal_storeys(1, 3)}},
          {"28 faces, a parapet", {kEll, equal_storeys(3, 3), 0, 1}},
          {"271 faces", {kCourtyard, equal_storeys(30, 3)}},
          {"1801 faces", {kCourtyard, equal_storeys(200, 3)}}};
}

void test_size()
{
  for (const auto &[name, building] : sizes()) {
    UT_CHECK(good_size(name, body_size(building)));
    UT_CHECK(good_size(name, size_of_one(Built(building).body(1))));
  }
}
void print_sizes()
{
  for (const auto &[name, building] : sizes()) {
    print((std::string(name) + ", the body alone").c_str(), size_of_one(Built(building).body(1)));
    print((std::string(name) + ", with outline and shape").c_str(), body_size(building));
  }
}

/* @p corners on a circle. */
Outline circle(int corners)
{
  Outline out;
  for (int i = 0; i < corners; i++) {
    const double angle = i * (6.283185307179586 / corners);
    out.push_back({"corner " + std::to_string(i), 20 * std::cos(angle), 20 * std::sin(angle)});
  }
  return out;
}

void print_times()
{
  for (const int storeys : {3, 30}) {
    const std::string what = std::to_string(storeys) + " storeys";
    OpTimer extrude("extrude", build_table());
    DefMaker d(extrude.table(), "d1");
    const std::string outline = d.add("profile.make", {{"corners", outline_list(kEll)}});
    const std::string rows = d.add("storey.rows", {{"items", storey_list(equal_storeys(storeys, 3))}});
    const std::string made = d.add("timed", {{"profile", outline}, {"storeys", rows}});
    d.out("shape", made);
    extrude.print(d, made, what.c_str());
    for (const bool full : {false, true}) {
      OpTimer finish("body.finish", build_table());
      DefMaker e(finish.table(), "d1");
      Value check;
      check.i = full;
      const std::string body =
          e.add("timed", {{"shape", add_building(e, {kEll, equal_storeys(storeys, 3)})}, {"check", check}});
      e.out("body", body);
      finish.print(e, body, (what + (full ? ", full" : "")).c_str());
    }
  }
  for (const int storeys : {30, 300}) {
    DefMaker d(build_table(), "d1");
    const std::string shape = add_building(d, {circle(26), equal_storeys(storeys, 3)});
    d.out("shape", shape);
    d.out("body", add_finish(d, shape));
    BuildingBench b(d);
    b.run_ok();
    for (const int output : {0, 1}) {
      const TypeFns &fns = SavedForm(output == 0 ? shape::kShapeType : shape::kBodyType).fns;
      const Object &v = *b.r.outputs[output].object();
      const IdList ids = listed_ids(fns, v);
      IdMap map;
      for (const PersistentId &id : ids.elements) {
        map.set(id, ident::derive(ident::tag::TestOnly, id));
      }
      string why;
      const double ms = median_ms(9, [&] { UT_CHECK(fns.rename(v, map, why)); });
      printf("  renaming a %-6s %5d faces %8.2f ms\n", output == 0 ? "shape," : "body,", b.shape(0).faces().size(), ms);
    }
  }
}

/* ---- Every compiler ---- */

const char *const kHashes[] = {
    "8d59ff44886a13c956a10e7e4cc6e4a1",
    "740b90a5cf89ae48f57e03ae6024badc",
};

/* A turned and moved building without a sine: its shape and its body, with ids that a group made. */
std::vector<std::string> all_hashes()
{
  Outline outline = kCourtyard;
  for (OutlineCorner &c : outline) {
    const double x = c.x + 0.1 * c.y, y = c.y / 3;
    c.x = 0.6 * x - 0.8 * y + 0.7;
    c.y = 0.8 * x + 0.6 * y - 1.3;
  }
  const Built b({outline, {{-1, 2.6}, {0, 3.3}, {1, 2.9}}, -2.6, 0.9});
  std::vector<std::string> out;
  for (const int output : {0, 1}) {
    string text;
    append_hash(text, b.r.outputs[output].hash());
    out.push_back(text.c_str());
  }
  return out;
}

void test_hashes()
{
  const std::vector<std::string> got = all_hashes();
  UT_CHECK(got.size() == std::size(kHashes));
  for (size_t i = 0; i < got.size() && i < std::size(kHashes); i++) {
    UT_CHECK(is_text(got[i], kHashes[i]));
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--hashes")) {
    for (const std::string &h : all_hashes()) {
      printf("    \"%s\",\n", h.c_str());
    }
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--measure")) {
    print_sizes();
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--times")) {
    print_times();
    return ut_test_end();
  }
  test_columns();
  test_face_faults();
  test_room_faults();
  test_full_check();
  test_empty();
  test_saved();
  test_state();
  test_placed();
  test_size();
  test_hashes();
  return ut_test_end();
}
