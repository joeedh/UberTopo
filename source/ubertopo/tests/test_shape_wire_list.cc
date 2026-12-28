/* shape/: the list of wires that a host shows as copies of tubes (shape/wire/wire_list.h), against the parts of the
 * bodies.
 *
 *   test_shape_wire_list            all tests
 *   test_shape_wire_list --times    measures 4,200 wires; nothing is compared with a limit */

#include "support/placed_mesh_check.h"
#include "support/proc_barriers_proof.h"
#include "support/shape_wires.h"

#include "ubertopo/proc/nodes/place/assembly.h"
#include "ubertopo/shape/wire/wire_list.h"

#include <cstring>
#include <set>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using shape::BodyParts;
using shape::WireList;

namespace {

using Bodies = Vector<PlacedBody, 1>;
using Point = std::array<double, 3>;

PlacedMesh mesh_of(const Bodies &bodies)
{
  PlacedMesh m;
  string why;
  UT_CHECK(build_placed_mesh({bodies.data(), bodies.size()}, shape::MeshLimits(), m, why));
  return m;
}

double distance(const Point &a, const Point &b)
{
  return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}
double determinant(const float *m)
{
  return double(m[0]) * (double(m[5]) * m[10] - double(m[6]) * m[9]) -
         double(m[1]) * (double(m[4]) * m[10] - double(m[6]) * m[8]) +
         double(m[2]) * (double(m[4]) * m[9] - double(m[5]) * m[8]);
}

/** A copy as a host draws it. */
struct Drawn {
  std::vector<Point> corners;
  /** The middles of the first and of the last ring. */
  Point ends[2] = {};
  double radius = 0, volume = 0;

  Drawn(const WireList &list, size_t copy)
  {
    shape::TubeMesh m;
    const WireList::Tube &tube = list.tubes[list.tube[copy]];
    UT_CHECK(make_tube(tube.shape, m) && tube.key == tube_key(tube.shape));
    const float *t = list.transforms.data() + 12 * copy;
    for (uint32_t v = 0; v < m.vertex_count(); v++) {
      const float *p = m.positions.data() + 3 * size_t(v);
      Point at;
      for (int row = 0; row < 3; row++) {
        const float *r = t + 4 * row;
        at[size_t(row)] = list.origin[row] + (double(r[0]) * p[0] + double(r[1]) * p[1] + double(r[2]) * p[2] + r[3]);
      }
      corners.push_back(at);
    }
    const size_t last = corners.size() - 18;
    for (size_t side = 0; side < 6; side++) {
      for (size_t c = 0; c < 3; c++) {
        ends[0][c] += corners[side][c] / 6;
        ends[1][c] += corners[last + side][c] / 6;
      }
    }
    radius = distance(corners[0], ends[0]);
    const bool turned = determinant(t) < 0;
    for (size_t i = 0; i < m.indices.size(); i += 3) {
      double n[3] = {0, 0, 0};
      Point p[3];
      for (size_t k = 0; k < 3; k++) {
        const Point &at = corners[m.indices[i + (turned ? 2 - k : k)]];
        p[k] = {at[0] - ends[0][0], at[1] - ends[0][1], at[2] - ends[0][2]};
      }
      for (int k = 0; k < 3; k++) {
        add_corner(p[k].data(), p[(k + 1) % 3].data(), n);
      }
      volume += (n[0] * p[0][0] + n[1] * p[0][1] + n[2] * p[0][2]) / 3;
    }
  }
};

/** Whether the copies are the wires that the parts of the bodies say, each in its place, and whether the list is as its
 * header says. @p within is how far a point may be from where it belongs, in metres. */
bool is_right(const WireList &list, const PlacedMesh &m, double within = 1e-5)
{
  const size_t count = list.count();
  bool good = count == m.wires && list.transforms.size() == 12 * count && list.keys.size() == count &&
              list.material.size() == count && list.bytes() >= int64_t(sizeof(list) + 72 * count);
  std::set<PersistentId> keys(list.keys.begin(), list.keys.end()), tubes;
  good = good && keys.size() == count && !keys.count(PersistentId());
  std::set<uint32_t> used(list.tube.begin(), list.tube.end());
  std::set<int32_t> named(list.material.begin(), list.material.end());
  named.erase(-1);
  std::set<std::string> names;
  for (const string &name : list.materials) {
    names.insert(name.c_str());
  }
  for (const WireList::Tube &t : list.tubes) {
    tubes.insert(t.key);
  }
  good = good && used.size() == list.tubes.size() && tubes.size() == used.size() && !names.count("") &&
         named.size() == names.size() && names.size() == list.materials.size();
  spatial::Box all;
  size_t copy = 0;
  for (const PlacedMesh::Placement &p : m.placements) {
    BodyParts parts;
    good = good && parts_of(static_cast<const Body &>(*p.body), parts);
    /* the copies of a placement follow each other, in any order */
    std::vector<bool> met(parts.wires.size());
    for (size_t n = 0; good && n < parts.wires.size(); n++, copy++) {
      const Drawn drawn(list, copy);
      for (const Point &corner : drawn.corners) {
        all.add(corner.data());
      }
      const std::string material =
          list.material[copy] < 0 ? "" : list.materials[size_t(list.material[copy])].c_str();
      bool found = false;
      for (size_t i = 0; i < parts.wires.size() && !found; i++) {
        const BodyParts::Wire &wire = parts.wires[i];
        Point ends[2];
        for (int end = 0; end < 2; end++) {
          const auto at = geom::to_double3<geom::Lattice>(parts.vertices[end ? wire.to : wire.from].at);
          const double own[3] = {at[0] / 8192, at[1] / 8192, at[2] / 8192};
          p.matrix.point(own, ends[end].data());
        }
        const std::string own = parts.materials[wire.material].c_str();
        found = !met[i] && material == (own.empty() ? p.material.c_str() : own) &&
                std::fabs(drawn.radius - p.scale * wire.radius) <= within && distance(drawn.ends[0], ends[0]) <= within &&
                distance(drawn.ends[1], ends[1]) <= within;
        met[i] = met[i] || found;
      }
      if (!found || !(drawn.volume > 0)) {
        fprintf(stderr, "copy %zu: %s, volume %g, radius %g, from %g %g %g to %g %g %g, material \"%s\"\n", copy,
                found ? "found" : "no such wire", drawn.volume, drawn.radius, drawn.ends[0][0], drawn.ends[0][1],
                drawn.ends[0][2], drawn.ends[1][0], drawn.ends[1][1], drawn.ends[1][2], material.c_str());
        good = false;
      }
    }
  }
  for (int c = 0; c < 3 && count > 0; c++) {
    good = good && list.box.lo[c] <= all.lo[c] + 1e-9 && list.box.hi[c] >= all.hi[c] - 1e-9;
  }
  return good && copy == count && (count > 0 || list.box.empty());
}

WireList list_of(const PlacedMesh &m, double within = 1e-5)
{
  WireList list;
  string why;
  if (!build_wire_list({m.placements.data(), m.placements.size()}, shape::kMostWires, list, why)) {
    fprintf(stderr, "%s\n", why.c_str());
    UT_CHECK(false);
  }
  UT_CHECK(is_right(list, m, within));
  return list;
}

/** The wires of a bench as a host gets them. */
Bodies bodies_of(const WireBench &b)
{
  Bodies out;
  string why;
  UT_CHECK(add_bodies(*b.table, b.r.outputs[1].type(), b.r.outputs[1], "wires", out, why) == shape::BodyList::Added);
  return out;
}
WireList list_of(const PairTable &pairs, const Hung &w)
{
  WireBench b;
  b.of(pairs, w);
  return list_of(mesh_of(bodies_of(b)));
}

PlacedBody placed(const ObjectPtr &body, const char *id, const FrameMatrix &matrix, const char *material = "")
{
  PlacedBody b;
  b.body = body;
  b.id = ident::derive(ident::tag::TestOnly, id);
  b.matrix = matrix;
  b.material = material;
  return b;
}
FrameMatrix turned_by_90(double x, double y, double z)
{
  return {{{0, -1, 0, x}, {1, 0, 0, y}, {0, 0, 1, z}}};
}

/* ---- Placements ---- */

/* A body with five wires that start at one point, in several places. */
void test_placements()
{
  std::string why;
  BodyParts parts = fan_of_wires(5);
  parts.materials[0] = ""; /* so three of the wires have no material of their own */
  const ObjectPtr fan = built_body(parts, why);
  UT_CHECK(fan);
  Bodies all;
  all.append(placed(fan, "plain", FrameMatrix{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}}}));
  all.append(placed(fan, "turned", turned_by_90(100, 20, 3), "copper"));
  all.append(placed(fan, "mirrored", FrameMatrix{{{1, 0, 0, -50}, {0, -1, 0, 7}, {0, 0, 1, 0}}}, "steel"));
  const PlacedMesh m = mesh_of(all);
  const WireList list = list_of(m);
  UT_CHECK(list.count() == 15 && list.tubes.size() == 5 && list.materials.size() == 2);
  UT_CHECK(std::count(list.material.begin(), list.material.end(), -1) == 3);
  for (size_t i = 0; i < 15; i++) {
    UT_CHECK((determinant(list.transforms.data() + 12 * i) < 0) == (i >= 10));
  }

  /* the same instance again is drawn once, and one with its id in another place is another wire */
  Bodies twice = all;
  twice.append(all[1]);
  UT_CHECK(list_of(mesh_of(twice)).content == list.content);
  twice.append(placed(fan, "turned", turned_by_90(100, 20, 4), "copper"));
  const WireList more = list_of(mesh_of(twice));
  UT_CHECK(more.count() == 20 && std::equal(list.keys.begin(), list.keys.end(), more.keys.begin()));

  /* a flat placement gives flat copies, in the right place */
  Bodies flat;
  flat.append(placed(fan, "flat", FrameMatrix{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 0, 5}}}));
  const PlacedMesh flat_mesh = mesh_of(flat);
  WireList ground;
  string reason;
  UT_CHECK(build_wire_list({flat_mesh.placements.data(), 1}, 5, ground, reason) && ground.count() == 5);
  UT_CHECK(ground.box.lo[2] == 5 && ground.box.hi[2] == 5 && ground.box.hi[0] - ground.box.lo[0] > 20);

  /* 1,000 km from the origin. The positions are as good as near it */
  const Point far = {1e6, -2e6, 300};
  Bodies away;
  away.append(placed(fan, "turned", turned_by_90(far[0], far[1], far[2]), "copper"));
  const WireList distant = list_of(mesh_of(away));
  UT_CHECK(std::fabs(distant.origin[0] - far[0]) <= 50 && distant.origin[1] == std::floor(distant.origin[1]));
}

/* What the hash of a list has in it, beside tubes and keys. */
void test_content()
{
  std::string why;
  BodyParts parts = fan_of_wires(1);
  parts.materials[0] = "";
  const ObjectPtr one = built_body(parts, why);
  const auto content = [&](std::array<const char *, 3> materials, double last) {
    Bodies three;
    three.append(placed(one, "a", turned_by_90(0, 0, 0), materials[0]));
    three.append(placed(one, "b", turned_by_90(500, 0, 0), materials[1]));
    three.append(placed(one, "c", turned_by_90(last, 0, 0), materials[2]));
    return list_of(mesh_of(three)).content;
  };
  const PersistentId usual = content({"copper", "steel", "copper"}, 100);
  UT_CHECK(content({"copper", "steel", "copper"}, 100) == usual);
  UT_CHECK(!(content({"copper", "steel", "steel"}, 100) == usual) && !(content({"copper", "steel", ""}, 100) == usual));
  UT_CHECK(!(content({"copper", "steel", "copper"}, 100.5) == usual));
}

/* A wire of 40 m along x with a sag of 0.9 m has a box that is easy to say. */
void test_box()
{
  WireBench b;
  b.of({{pair_at({5, 6, 7}, {45, 6, 7})}}, {0.9, 0.02});
  const WireList list = list_of(mesh_of(bodies_of(b)));
  const double want[2][3] = {{5, 5.98, 6.08}, {45, 6.02, 7.0173}};
  for (int c = 0; c < 3; c++) {
    /* the ends lean by up to 0.09, so the first corners are up to 2 mm outside */
    UT_CHECK(std::fabs(list.box.lo[c] - want[0][c]) < (c == 1 ? 1e-5 : 3e-3));
    UT_CHECK(std::fabs(list.box.hi[c] - want[1][c]) < (c == 1 ? 1e-5 : 3e-3));
  }
  UT_CHECK(list.materials.size() == 0 && list.material[0] == -1);
}

/* In another size a wire is as many times as long, as thick, and sags as many times as much: it is the wire of a body
 * that was made in that size. Such a body's points were rounded to the grid once more, so the two differ by at most
 * e = sqrt(3) * (size + 1) / 2 steps at the ends, and by a few times that between them. */
void test_sizes()
{
  const auto fan = [](double size) {
    BodyParts parts = fan_of_wires(5);
    for (BodyParts::Vertex &v : parts.vertices) {
      const auto p = geom::to_double3<geom::Lattice>(v.at);
      const auto rounded = [size](double x) { return geom::Lattice(int64_t(std::floor(x * size + 0.5))); };
      v.at = geom::Point<geom::Lattice>(rounded(p[0]), rounded(p[1]), rounded(p[2]));
    }
    for (BodyParts::Wire &w : parts.wires) {
      w.catenary *= size;
      w.radius *= size;
    }
    std::string why;
    return built_body(std::move(parts), why);
  };
  const ObjectPtr one = fan(1);
  for (const double size : {0.5, 1.0, 2.0, 1.37}) {
    Bodies resized, made;
    const ObjectPtr own = fan(size);
    for (const bool mirrored : {false, true}) {
      Frame f = frame_at(12, -7, 3);
      f.turn[1] = 0.3;
      f.turn[3] = 0.45;
      const char *id = mirrored ? "mirrored" : "plain";
      resized.append(placed(one, id, placement_matrix(f, mirrored, size), "zinc"));
      resized[resized.size() - 1].scale = size;
      made.append(placed(own, id, placement_matrix(f, mirrored, 1), "zinc"));
    }
    const WireList a = list_of(mesh_of(resized)), b = list_of(mesh_of(made));
    UT_CHECK(a.count() == 10 && a.tubes.size() == 5 && b.count() == 10);
    UT_CHECK(size == 1 || !(a.content == b.content));
    const double most = 4 * std::sqrt(3.0) * (size + 1) / 2 / 8192 + 1e-5;
    int wrong = 0;
    for (size_t i = 0; i < a.count(); i++) {
      const size_t j = size_t(std::find(b.keys.begin(), b.keys.end(), a.keys[i]) - b.keys.begin());
      if (j == b.count()) {
        wrong++;
        continue;
      }
      const Drawn x(a, i), y(b, j);
      wrong += x.corners.size() != y.corners.size() || std::fabs(x.radius - y.radius) > 1e-5;
      wrong += std::fabs(x.volume / y.volume - 1) > 1e-3;
      for (size_t c = 0; c < std::min(x.corners.size(), y.corners.size()); c++) {
        wrong += distance(x.corners[c], y.corners[c]) > most;
      }
    }
    UT_CHECK(wrong == 0);
    for (int c = 0; c < 3; c++) {
      UT_CHECK(std::fabs(a.box.lo[c] - b.box.lo[c]) < most && std::fabs(a.box.hi[c] - b.box.hi[c]) < most);
    }
  }

  /* a row of wire.span that gets a size afterwards: the wire grows away from its start, and misses its other end */
  WireBench b;
  Collection wires = b.of({{pair_at({5, 6, 7}, {45, 6, 7})}}, {0.9, 0.02});
  CellsBuilder sizes(CellType::Float, 1);
  sizes.add_float(2);
  string why;
  wires.set(kScaleColumn, sizes.finish(why));
  const TypeId type = b.r.outputs[1].type();
  Bodies bodies;
  UT_CHECK(add_bodies(*b.table, type, Datum(*b.table, type, make_object(std::move(wires)), IdBook(), true), "wires",
                      bodies, why) == shape::BodyList::Added);
  const WireList list = list_of(mesh_of(bodies));
  const double want[2][3] = {{5, 5.96, 5.16}, {85, 6.04, 7.0346}};
  for (int c = 0; c < 3; c++) {
    /* the ends lean, as in test_box() */
    UT_CHECK(std::fabs(list.box.lo[c] - want[0][c]) < (c == 1 ? 1e-5 : 6e-3));
    UT_CHECK(std::fabs(list.box.hi[c] - want[1][c]) < (c == 1 ? 1e-5 : 6e-3));
  }
}

void test_refusals()
{
  std::string built;
  const ObjectPtr fan = built_body(fan_of_wires(5), built);
  Bodies two;
  two.append(placed(fan, "a", turned_by_90(0, 0, 0)));
  two.append(placed(fan, "b", turned_by_90(9, 0, 0)));
  const auto fails = [&](uint64_t most, const char *want) {
    const PlacedMesh m = mesh_of(two);
    WireList list;
    string why;
    const bool good = build_wire_list({m.placements.data(), m.placements.size()}, most, list, why);
    return want ? !good && is_text(why.c_str(), want) && list.count() == 0 && list.tubes.size() == 0 &&
                      list.transforms.size() == 0 && list.box.empty()
                : good && list.count() == 10;
  };
  const char *const far = "a wire is too far away or too thick: its coordinates don't fit into a float";
  UT_CHECK(fails(10, nullptr));
  UT_CHECK(fails(9, "there are too many wires: 10, and at most 9 can be drawn"));
  for (const double away : {1e39, 1e300}) {
    two[1].matrix.m[1][3] = away;
    UT_CHECK(fails(10, far));
  }
  BodyParts parts = fan_of_wires(1);
  parts.wires[0].radius = 1e39;
  two.clear();
  two.append(placed(built_body(std::move(parts), built), "thick", turned_by_90(0, 0, 0)));
  UT_CHECK(fails(10, far));

  WireList none;
  string why;
  UT_CHECK(build_wire_list({}, 0, none, why) && none.count() == 0 && none.box.empty() && none.origin[0] == 0);
  UT_CHECK(!(none.content == PersistentId()));
}

/* ---- Sharing ---- */

void test_shared()
{
  /* 40 m in four directions, from two heights */
  const PairTable flat = {{pair_at({0, 0, 0}, {40, 0, 0}), pair_at({0, 0, 0}, {24, 32, 0}),
                           pair_at({24, 32, 5}, {0, 0, 5}), pair_at({1, 2, 3}, {1, -38, 3})}};
  const Hung usual = {0.9, 0.01, 0, "copper"};
  const WireList list = list_of(flat, usual);
  UT_CHECK(list.tubes.size() == 1 && list.count() == 4);
  const auto differs = [&](const Hung &w) {
    const WireList other = list_of(flat, w);
    return other.tubes.size() == 1 && !(other.tubes[0].key == list.tubes[0].key) && !(other.content == list.content);
  };
  UT_CHECK(differs({0.9, 0.02, 0, "copper"}) && differs({0.8, 0.01, 0, "copper"}));
  const WireList steel = list_of(flat, {0.9, 0.01, 0, "steel"});
  UT_CHECK(steel.tubes[0].key == list.tubes[0].key && !(steel.content == list.content));
  UT_CHECK(list_of(flat, usual).content == list.content);
  const PairTable uneven = {{pair_at({0, 0, 0}, {40, 0, 0}), pair_at({0, 0, 0}, {40, 0, 1}), /* and downwards */
                             pair_at({0, 0, 1}, {40, 0, 0}), pair_at({0, 0, 0}, {41, 0, 0})}};
  UT_CHECK(list_of(uneven, usual).tubes.size() == 4);
}

/** The copy's transform with the origin in it. */
std::array<double, 12> place_of(const WireList &list, size_t copy)
{
  std::array<double, 12> out;
  for (size_t i = 0; i < 12; i++) {
    out[i] = double(list.transforms[12 * copy + i]) + (i % 4 == 3 ? list.origin[i / 4] : 0);
  }
  return out;
}

/* Moving one pole changes the wires at that pole and no others, and moving it back gives the first list again. */
void test_moved()
{
  const auto line = [](double y, double z) {
    const auto pole = [&](int i) {
      return std::array<double, 3>{40.0 * i, 3.0 * (i % 3) + (i == 4 ? y : 0), 9 + 0.5 * i * i + (i == 4 ? z : 0)};
    };
    PairTable pairs;
    for (int i = 0; i < 9; i++) {
      pairs.rows.push_back(pair_at(pole(i), pole(i + 1)));
    }
    return pairs;
  };
  const Hung usual = {0.9, 0.01, 0, "steel"};
  const WireList before = list_of(line(0, 0), usual);
  for (const auto &[y, z] : {std::pair(2.0, 0.0), std::pair(0.0, 0.5)}) {
    const WireList after = list_of(line(y, z), usual);
    UT_CHECK(after.count() == 9 && std::equal(before.keys.begin(), before.keys.end(), after.keys.begin()));
    UT_CHECK(!(after.content == before.content));
    for (size_t i = 0; i < 9; i++) {
      const bool at_pole = i == 3 || i == 4;
      const auto a = place_of(before, i), b = place_of(after, i);
      double moved = 0;
      for (size_t k = 0; k < 12; k++) {
        moved = std::max(moved, std::fabs(a[k] - b[k]));
      }
      UT_CHECK((before.tubes[before.tube[i]].key == after.tubes[after.tube[i]].key) == !at_pole);
      UT_CHECK(at_pole ? (moved > 0.01 || z > 0) : moved < 1e-5);
    }
  }
  UT_CHECK(list_of(line(0, 0), usual).content == before.content);
}

/* ---- The power line of plan 6 ---- */

struct PowerLine : Bench {
  PowerLine()
  {
    table = &product_table();
    const std::string text = read_file("power_line.graph.txt");
    use(text);
    Error error;
    UT_CHECK(read_values(read_file("power_line.values.txt"), program, *table, layout, hash_graph_text(text), Limits(),
                         values, error));
  }
  /** The bodies of these outputs. */
  Bodies bodies(const std::vector<int> &outputs)
  {
    run_ok();
    Bodies out;
    string why;
    for (const int output : outputs) {
      const TypeId type = program.defs[program.root].outs[output].type;
      UT_CHECK(add_bodies(*table, type, r.outputs[output], "line", out, why) == shape::BodyList::Added);
    }
    return out;
  }
};

void test_power_line()
{
  PowerLine line;
  const std::vector<int> all = {kPoleRows, kArmRows, kInsulatorRows, kConductorRows, kEarthRows};
  const Bodies bodies = line.bodies(all);
  const PlacedMesh m = mesh_of(bodies);
  const WireList list = list_of(m);
  UT_CHECK(list.count() > 20 && list.tubes.size() > 1 && list.tubes.size() <= list.count());
  UT_CHECK(list.materials.size() == 1);

  /* only the wires count: without the poles, and with poles of another material */
  UT_CHECK(list_of(mesh_of(line.bodies({kConductorRows, kEarthRows}))).content == list.content);
  UT_CHECK(list_of(mesh_of(line.bodies({kPoleRows}))).count() == 0);
  line.set("d8", kGroupNode, text_value("bamboo"), ValueSlot::Kind::Input, kPoleMaterial);
  const PlacedMesh other = mesh_of(line.bodies(all));
  bool named = false;
  for (const string &name : other.materials) {
    named = named || !strcmp(name.c_str(), "bamboo");
  }
  UT_CHECK(named && list_of(other).content == list.content);

  /* two outputs that show the same wires, and the same tables as an assembly */
  UT_CHECK(list_of(mesh_of(line.bodies({kConductorRows, kEarthRows, kConductorRows}))).content == list.content);
  Vector<AssemblyTables::Table, 1> tables;
  for (const int output : all) {
    tables.append(AssemblyTables::Table{std::to_string(output).c_str(), line.r.outputs[output].shared_object()});
  }
  const TypeId type = line.table->find_type(kAssemblyType);
  const Datum assembly(*line.table, type, make_object(AssemblyTables(tables)), IdBook(), true);
  Bodies same;
  string why;
  UT_CHECK(add_bodies(*line.table, type, assembly, "all", same, why) == shape::BodyList::Added);
  UT_CHECK(list_of(mesh_of(same)).content == list.content);
}

/* ---- Times ---- */

void print_times()
{
  PairTable pairs;
  for (int i = 0; i < 1050; i++) {
    for (int wire = 0; wire < 4; wire++) { /* two kinds at each span */
      pairs.rows.push_back(pair_at({40.0 * i, 1.0 * wire, 9.0 + wire % 2}, {40.0 * i + 40, 1.0 * wire, 9 + 0.001 * i}));
    }
  }
  WireBench b;
  b.of(pairs, {0.9});
  const PlacedMesh m = mesh_of(bodies_of(b));
  WireList list;
  string why;
  const double ms =
      median_ms(21, [&] { build_wire_list({m.placements.data(), m.placements.size()}, shape::kMostWires, list, why); });
  shape::TubeMesh tube;
  size_t triangles = 0;
  const double all = median_ms(21, [&] {
    triangles = 0;
    for (const WireList::Tube &t : list.tubes) {
      make_tube(t.shape, tube);
      triangles += tube.indices.size() / 3;
    }
  });
  printf("%zu wires, %zu tubes: the list %.2f ms and %lld bytes, all tubes %.2f ms and %zu triangles\n", list.count(),
         list.tubes.size(), ms, (long long)list.bytes(), all, triangles);
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--times")) {
    print_times();
    return ut_test_end();
  }
  test_placements();
  test_content();
  test_box();
  test_sizes();
  test_refusals();
  test_shared();
  test_moved();
  test_power_line();
  return ut_test_end();
}
