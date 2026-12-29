/* The mesh that a host draws of a run's results (shape/draw/placed_mesh.h), against the faces of the bodies.
 *
 *   test_shape_placed_mesh              all tests
 *   test_shape_placed_mesh --dump FILE  writes the mesh of the building of plan 5 as JSON, for a picture
 *   test_shape_placed_mesh --times      measures that mesh with 3 and 30 storeys; nothing is compared with a limit */

#include "support/placed_mesh_check.h"
#include "support/proc_barriers_proof.h"
#include "support/shape_build.h"

#include "ubertopo/proc/nodes/place/assembly.h"
#include "ubertopo/shape/draw/body_search.h"
#include "ubertopo/shape/draw/placed_faces.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using shape::add_bodies;
using shape::BodyList;
using shape::MeshLimits;

namespace {

using Bodies = Vector<PlacedBody, 1>;

PlacedMesh mesh_of(const Bodies &bodies)
{
  PlacedMesh m;
  string why;
  if (!build_placed_mesh({bodies.data(), bodies.size()}, MeshLimits(), m, why)) {
    fprintf(stderr, "%s\n", why.c_str());
    UT_CHECK(false);
  }
  UT_CHECK(is_sound(m) && m.skipped == 0);
  UT_CHECK(same_sums(sums_of_mesh(m), sums_of_bodies({bodies.data(), bodies.size()})));
  return m;
}
bool has_box(const PlacedMesh &m, std::array<double, 3> lo, std::array<double, 3> hi, double within = 0)
{
  bool same = true;
  for (int c = 0; c < 3; c++) {
    same = same && std::fabs(m.lo[c] - lo[c]) <= within && std::fabs(m.hi[c] - hi[c]) <= within;
  }
  return same;
}
SurfaceSums all_of(const SumsByMaterial &sums)
{
  SurfaceSums out;
  for (const auto &[name, sum] : sums) {
    out.area += sum.area;
    out.volume += sum.volume;
    out.triangles += sum.triangles;
  }
  return out;
}

PersistentId id_of(const char *name)
{
  return ident::derive(ident::tag::TestOnly, name);
}
Frame frame_at(double x, double y, double z, double degrees = 0)
{
  Frame f;
  f.at[0] = x;
  f.at[1] = y;
  f.at[2] = z;
  const double half = degrees * 3.14159265358979323846 / 360;
  f.turn[0] = std::cos(half);
  f.turn[3] = std::sin(half);
  return f;
}
PlacedBody placed(const ObjectPtr &body, const char *id, const Frame &f, bool mirrored = false,
                  const char *material = "")
{
  PlacedBody b;
  b.body = body;
  b.id = id_of(id);
  b.matrix = placement_matrix(f, mirrored, 1);
  b.mirrored = mirrored;
  b.material = material;
  return b;
}

/* Every face is found by its ids, and what is known of the faces adds up to the bodies' surfaces. */
void check_facts(const PlacedMesh &m, const Bodies &bodies)
{
  const shape::PlacedFaces faces(m);
  std::map<std::string, double> areas;
  int wrong = 0;
  for (uint32_t n = 0; n < m.faces; n++) {
    const PlacedMesh::Face f = m.face(n);
    const shape::PlacedFaces::Found found = faces.find(f.placement_id, f.face_id);
    const shape::FaceFacts facts = shape::face_facts(m, n);
    const BodyFaces of_body = faces_of(static_cast<const Body &>(*m.placements[f.placement].body).k,
                                       static_cast<const Body &>(*m.placements[f.placement].body));
    wrong += found.count != 1 || found.number != n || faces.nth(n) != 0 || facts.name != of_body.at(f.face_id).name;
    wrong += faces.find(f.face_id, f.placement_id).count != 0;
    areas[std::string(facts.material)] += facts.area;
  }
  const SumsByMaterial sums = sums_of_bodies({bodies.data(), bodies.size()});
  UT_CHECK(wrong == 0 && areas.size() == sums.size() && faces.bytes() > 0);
  for (const auto &[material, sum] : sums) {
    UT_CHECK(std::fabs(areas[material] - sum.area) < 1e-9 * sum.area);
  }
  const shape::FaceFacts none = shape::face_facts(m, m.faces);
  UT_CHECK(none.area == 0 && none.name.empty() && none.material.empty() && faces.nth(m.faces) == 0);
}

/* A body of one storey, as the output 1 of its bench. */
struct Block {
  Built built;
  ObjectPtr body;
  explicit Block(const Outline &outline) : built(Building{outline, equal_storeys(1, 3)})
  {
    body = built.r.outputs[1].shared_object();
  }
};

/* Two bodies whose numbers are easy to say. */
void test_by_hand()
{
  const Block box(kRectangle), court(kCourtyard);
  {
    Bodies one;
    UT_CHECK(add_bodies(*box.built.table, box.built.r.outputs[1].type(), box.built.r.outputs[1], "body", one,
                        *std::make_unique<string>()) == BodyList::Added);
    UT_CHECK(one.size() == 1 && one[0].id == PersistentId() && one[0].body.get() == box.body.get());
    UT_CHECK(is_text(one[0].table.c_str(), "body"));
    const PlacedMesh m = mesh_of(one);
    UT_CHECK(m.faces == 6 && m.parts.size() == 6 && m.vertex_count() == 24 && m.indices.size() == 36 && m.wires == 0);
    UT_CHECK(has_box(m, {0, 0, 0}, {10, 6, 3}));
    const SurfaceSums sum = all_of(sums_of_mesh(m));
    UT_CHECK(sum.area == 2 * (60 + 30 + 18) && std::fabs(sum.volume - 180) < 1e-9);
    UT_CHECK(m.materials.size() == 1 && m.materials[0].size() == 0);
  }
  {
    /* the floor and the roof have a hole of 6 by 4 m each */
    Bodies one;
    one.append(placed(court.body, "court", Frame()));
    const PlacedMesh m = mesh_of(one);
    UT_CHECK(m.faces == 10 && m.indices.size() == 3 * (8 * 2 + 2 * 8) && m.vertex_count() == 8 * 4 + 2 * 8);
    const SurfaceSums sum = all_of(sums_of_mesh(m));
    UT_CHECK(sum.area == 2 * (192 - 24) + 3 * (56 + 20) && std::fabs(sum.volume - 168 * 3) < 1e-9);
  }
  UT_CHECK(mesh_of({}).faces == 0 && has_box(mesh_of({}), {0, 0, 0}, {0, 0, 0}));
}

/* What finds the triangles of a body has those of its mesh, and gives few of them for a small box. */
void test_search()
{
  using litestl::math::double3;
  const Block court(kCourtyard);
  Bodies one;
  one.append(placed(court.body, "court", Frame()));
  const PlacedMesh m = mesh_of(one);
  shape::BodySearch search;
  UT_CHECK(search.bounds().lo[0] > search.bounds().hi[0]);
  search.build(one[0].content());
  const auto all = [](const spatial::Box &) { return true; };
  /* a number that comes from the sum of the normals of a face, by row: other corners or another order change it */
  std::vector<double> sums(m.faces), want(m.faces);
  int triangles = 0;
  const auto normal = [](const double3 &a, const double3 &b, const double3 &c) {
    double n[3] = {0, 0, 0};
    const double3 *corners[] = {&a, &b, &c};
    for (int i = 0; i < 3; i++) {
      const double3 &p = *corners[i], &q = *corners[(i + 1) % 3];
      const double from[3] = {p[0], p[1], p[2]}, to[3] = {q[0], q[1], q[2]};
      add_corner(from, to, n);
    }
    return n[0] + 10 * n[1] + 100 * n[2];
  };
  search.for_each_triangle(all, [&](uint32_t row, const double3(&p)[3]) {
    double3 at[3];
    for (int i = 0; i < 3; i++) {
      at[i] = double3(p[i][0] * shape::kStep, p[i][1] * shape::kStep, p[i][2] * shape::kStep);
    }
    sums[row] += normal(at[0], at[1], at[2]);
    triangles++;
  });
  for (size_t i = 0; i < m.parts.size(); i++) {
    for (uint32_t t = m.parts[i].first_index; t < m.index_end(i); t += 3) {
      const auto at = [&](uint32_t k) {
        const float *v = &m.positions[3 * size_t(m.indices[t + k])];
        return double3(v[0], v[1], v[2]);
      };
      want[m.parts[i].face] += normal(at(0), at(1), at(2));
    }
  }
  UT_CHECK(triangles == int(m.indices.size() / 3));
  for (uint32_t f = 0; f < m.faces; f++) {
    UT_CHECK(std::fabs(sums[f] - want[f]) < 1e-6 && sums[f] != 0);
  }
  spatial::Box corner;
  const double lo[3] = {-10, -10, -10}, hi[3] = {10, 10, 10};
  corner.add(lo);
  corner.add(hi);
  std::vector<bool> met(m.faces);
  search.for_each_triangle([&](const spatial::Box &b) { return b.overlaps(corner); },
                           [&](uint32_t row, const double3(&)[3]) { met[row] = true; });
  UT_CHECK(std::count(met.begin(), met.end(), true) >= 3 && search.bytes() > 0);
}

/* Turned, moved and mirrored placements of two bodies. */
void test_placements()
{
  const Block box(kRectangle), ell(kEll);
  Bodies all;
  all.append(placed(ell.body, "a", frame_at(0, 0, 0)));
  all.append(placed(box.body, "b", frame_at(30, 0, 0, 90), false, "wood"));
  all.append(placed(ell.body, "c", frame_at(0, 40, 0), true, "brick"));
  all.append(placed(ell.body, "d", frame_at(-20, -7, 2.5, 33), true));
  all.append(placed(ell.body, "e", frame_at(50, 50, 0, -71), false, "brick"));
  const PlacedMesh m = mesh_of(all);
  UT_CHECK(m.placements.size() == 5 && m.faces == 4 * 8 + 6 && m.materials.size() == 3);
  check_facts(m, all);
  const SumsByMaterial sums = sums_of_mesh(m);
  /* The front of the lowest floor is inside. So this is the volume only of what stands at the height 0. */
  UT_CHECK(std::fabs(sums.at("wood").volume - 180) < 1e-3 && std::fabs(sums.at("brick").volume - 300) < 1e-2);
  /* the second one alone: x goes to y, and y to -x */
  Bodies one;
  one.append(all[1]);
  UT_CHECK(has_box(mesh_of(one), {24, 0, 0}, {30, 10, 3}, 1e-6));
  /* the third one alone: y goes to -y */
  one[0] = all[2];
  UT_CHECK(has_box(mesh_of(one), {0, 32, 0}, {10, 40, 3}));
  /* numbers */
  const PlacedMesh::Face f = m.face(8 + 6 + 3);
  UT_CHECK(f.placement == 2 && f.row == 3 && f.placement_id == id_of("c") &&
           f.face_id == all[2].content().k.face_id(topo::FaceRef(3)));

  /* the same instance again, as a second output of a graph would have it, and one with its id in another place */
  Bodies twice = all;
  twice.append(all[3]);
  PlacedMesh more;
  string why;
  UT_CHECK(build_placed_mesh({twice.data(), twice.size()}, MeshLimits(), more, why) && more.faces == m.faces);
  twice.append(placed(ell.body, "a", frame_at(0, 0, 10)));
  UT_CHECK(build_placed_mesh({twice.data(), twice.size()}, MeshLimits(), more, why) && more.faces == m.faces + 8);
}

void test_limits()
{
  const Block box(kRectangle);
  Bodies two;
  two.append(placed(box.body, "a", Frame(), false, "wood"));
  two.append(placed(box.body, "b", frame_at(20, 0, 0), false, "brick"));
  const auto fails = [&](const MeshLimits &most, const char *want) {
    PlacedMesh m;
    string why;
    const bool good = build_placed_mesh({two.data(), two.size()}, most, m, why);
    return want ? !good && std::string(why.c_str()).find(want) != std::string::npos && m.faces == 0 &&
                      m.positions.size() == 0 && m.placements.size() == 0
                : good;
  };
  UT_CHECK(fails({48, 72, 12, 2}, nullptr));
  UT_CHECK(fails({47, 72, 12, 2}, "48 vertices, and at most 47"));
  UT_CHECK(fails({48, 71, 12, 2}, "72 indices"));
  UT_CHECK(fails({48, 72, 11, 2}, "12 faces, and at most 11"));
  UT_CHECK(fails({48, 72, 12, 1}, "2 materials, and at most 1"));
  two.append(placed(box.body, "c", frame_at(1e39, 0, 0)));
  UT_CHECK(fails(MeshLimits(), "too far away"));
}

/* The graphs of plans 5 and 6 with the values of their files. */
struct Proof : Bench {
  explicit Proof(const std::string &name)
  {
    table = &product_table();
    const std::string text = read_file(name + ".graph.txt");
    use(text);
    Error error;
    UT_CHECK(read_values(read_file(name + ".values.txt"), program, *table, layout, hash_graph_text(text), Limits(),
                         values, error));
  }
  Proof &storeys(int count)
  {
    set("d2", kGroupNode, whole(count), ValueSlot::Kind::Input, kStoreys);
    return *this;
  }
  BodyList add(int output, Bodies &out)
  {
    const auto &socket = program.defs[program.root].outs[output];
    string why;
    const BodyList list = add_bodies(*table, socket.type, r.outputs[output], view(socket.name), out, why);
    UT_CHECK((list == BodyList::Wrong) == (why.size() > 0));
    return list;
  }
};

void test_building()
{
  for (const int storeys : {3, 30}) {
    Proof f("building");
    f.storeys(storeys).run_ok();
    Bodies bodies;
    UT_CHECK(f.add(kItems, bodies) == BodyList::Added && f.add(kBent, bodies) == BodyList::NotDrawable);
    UT_CHECK(bodies.size() == 1);
    const PlacedMesh m = mesh_of(bodies);
    UT_CHECK(m.materials.size() == 5 && m.placements[0].id == placed_building(f.r).id(0));
    /* the parapet is the top; the frame of the graph lifts the building by nothing */
    UT_CHECK(std::fabs(m.hi[2] - m.lo[2] - (kGround + kOther * (storeys - 1) + kParapetHeight)) < 1e-3);
    if (storeys == 3) {
      UT_CHECK(m.indices.size() == 3 * 688);
      UT_CHECK(is_text(areas_text(sums_of_mesh(m)),
                       "bitumen 90.00, brick 436.48, concrete 270.00, glass 72.24, wood 2.42"));
    }
  }
}

void test_tables()
{
  Proof line("power_line");
  line.run_ok();
  Bodies all;
  int rows[6] = {};
  UT_CHECK(line.add(kStationRows, all) == BodyList::NotDrawable && all.size() == 0);
  for (const int output : {kPoleRows, kArmRows, kInsulatorRows, kConductorRows, kEarthRows}) {
    const size_t before = all.size();
    UT_CHECK(line.add(output, all) == BodyList::Added);
    rows[output] = int(all.size() - before);
    UT_CHECK(rows[output] > 0);
    const std::string name = line.program.defs[line.program.root].outs[output].name.c_str();
    for (size_t i = before; i < all.size(); i++) {
      UT_CHECK(is_text(all[i].table.c_str(), name.c_str()));
    }
  }
  const PlacedMesh m = mesh_of(all);
  UT_CHECK(m.wires == uint64_t(rows[kConductorRows] + rows[kEarthRows]) && m.placements.size() == all.size());

  /* wires alone give an empty mesh */
  Bodies wires;
  UT_CHECK(line.add(kEarthRows, wires) == BodyList::Added);
  const PlacedMesh none = mesh_of(wires);
  UT_CHECK(none.wires == uint64_t(rows[kEarthRows]) && none.faces == 0 && none.materials.size() == 0);

  /* the same tables as one assembly, with one that has no prototypes */
  Vector<AssemblyTables::Table, 1> tables;
  for (const int output : {kPoleRows, kArmRows, kInsulatorRows, kConductorRows, kEarthRows}) {
    tables.append(AssemblyTables::Table{std::to_string(output).c_str(), line.r.outputs[output].shared_object()});
  }
  const TypeId type = line.table->find_type(kAssemblyType);
  const Datum assembly(*line.table, type, make_object(AssemblyTables(tables)), IdBook(), true);
  Bodies same;
  string why;
  UT_CHECK(add_bodies(*line.table, type, assembly, "all", same, why) == BodyList::Added && same.size() == all.size());
  size_t part = 0;
  for (const int output : {kPoleRows, kArmRows, kInsulatorRows, kConductorRows, kEarthRows}) {
    for (int i = 0; i < rows[output]; i++, part++) {
      UT_CHECK(is_text(same[part].table.c_str(), std::to_string(output).c_str()));
    }
  }
  const PlacedMesh again = mesh_of(same);
  UT_CHECK(std::equal(m.positions.begin(), m.positions.end(), again.positions.begin(), again.positions.end()) &&
           std::equal(m.indices.begin(), m.indices.end(), again.indices.begin(), again.indices.end()));
  UT_CHECK(add_bodies(*line.table, type, Datum(), "all", same, why) == BodyList::Added && same.size() == all.size());

  Proof site("barriers");
  site.run_ok();
  Bodies joined;
  UT_CHECK(site.add(kJoinedRows, joined) == BodyList::Added);
  mesh_of(joined);
}

/* The column `material` of a table, and tables that have something wrong with them. */
void test_columns()
{
  Proof line("power_line");
  line.run_ok();
  const Collection &poles = static_cast<const Collection &>(*line.r.outputs[kPoleRows].object());
  const TypeId type = line.table->find_type(kCollType);
  const auto list = [&](const Collection &items, Bodies &out, string &why) {
    const Datum table(*line.table, type, make_object(items), IdBook(), true);
    return add_bodies(*line.table, type, table, "poles", out, why);
  };
  const auto with = [&](const char *name, CellType cells, auto &&add) {
    Collection items = poles;
    CellsBuilder b(cells, poles.size());
    for (int i = 0; i < poles.size(); i++) {
      add(b, i);
    }
    string why;
    items.set(name, b.finish(why));
    return items;
  };
  Bodies out;
  string why;
  const Collection named =
      with("material", CellType::String, [](CellsBuilder &b, int i) { b.add_text(i == 1 ? "steel" : "oak"); });
  UT_CHECK(list(named, out, why) == BodyList::Added);
  UT_CHECK(is_text(out[0].material.c_str(), "oak") && is_text(out[1].material.c_str(), "steel"));
  mesh_of(out);
  Bodies numbers;
  UT_CHECK(list(with("material", CellType::Int, [](CellsBuilder &b, int i) { b.add_int(i); }), numbers, why) ==
           BodyList::Added);
  UT_CHECK(numbers.size() == out.size() && numbers[1].material.size() == 0);
  numbers.clear();
  UT_CHECK(list(with(kMirroredColumn, CellType::Int, [](CellsBuilder &b, int i) { b.add_int(i); }), numbers, why) ==
           BodyList::Wrong);
  UT_CHECK(numbers.size() == 0 && std::string(why.c_str()).find("poles") != std::string::npos);
  /* each in its size; test_shape_scale.cc has more */
  numbers.clear();
  UT_CHECK(list(with(kScaleColumn, CellType::Float, [](CellsBuilder &b, int i) { b.add_float(1 + i); }), numbers,
                why) == BodyList::Added);
  UT_CHECK(numbers.size() == out.size() && numbers[0].scale == 1 && numbers[1].scale == 2);
  const PlacedMesh sizes = mesh_of(numbers);
  UT_CHECK(sizes.placements[1].scale == 2);
  numbers.clear();
  UT_CHECK(list(with(kScaleColumn, CellType::Float, [](CellsBuilder &b, int i) { b.add_float(i); }), numbers, why) ==
           BodyList::Wrong);
  UT_CHECK(numbers.size() == 0 && std::string(why.c_str()).find("has to be from 0.01 to 100") != std::string::npos);
}

void times()
{
  for (const int storeys : {3, 30}) {
    Proof f("building");
    f.storeys(storeys).run_ok();
    Bodies bodies;
    f.add(kItems, bodies);
    PlacedMesh m;
    string why;
    const double ms = median_ms(15, [&] { build_placed_mesh({bodies.data(), bodies.size()}, MeshLimits(), m, why); });
    printf("%2d storeys: %u triangles, %.2f ms, %lld bytes\n", storeys, uint32_t(m.indices.size() / 3), ms,
           (long long)m.bytes());
  }
}

int dump(const char *path)
{
  Proof f("building");
  f.run_ok();
  Bodies bodies;
  f.add(kItems, bodies);
  const std::string text = mesh_json(mesh_of(bodies));
  FILE *file = fopen(path, "wb");
  const bool good = file && fwrite(text.data(), 1, text.size(), file) == text.size();
  return file && fclose(file) == 0 && good ? 0 : 1;
}

} // namespace

int main(int argc, char **argv)
{
  if (argc > 2 && strcmp(argv[1], "--dump") == 0) {
    return dump(argv[2]);
  }
  if (argc > 1 && strcmp(argv[1], "--times") == 0) {
    times();
    return 0;
  }
  test_by_hand();
  test_search();
  test_placements();
  test_limits();
  test_building();
  test_tables();
  test_columns();
  return ut_test_end();
}
