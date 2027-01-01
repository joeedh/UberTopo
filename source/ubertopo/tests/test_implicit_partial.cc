/* What the op body.implicit shows of a model that it can't make (PD-059, docs/procedural-decisions/from-pd-050.md), and
 * the mesh that is drawn of it. With --write DIR it writes the partial results to OBJ files, and tests nothing. */

#include "support/implicit_node.h"

#include "ubertopo/shape/draw/partial_faces.h"
#include "ubertopo/shape/implicit/implicit_partial.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

using namespace ubertopo;
using namespace ubertopo::test;
using namespace ubertopo::proc;

namespace {

/* Waves that are far too fine for the cells, in mm. The mesher gives up on the repairs. */
const ImplicitNode kWaves{"def sdf(p):\n"
                          "    q = p / 0.7337\n"
                          "    w = np.sin(2.1*q[:, 0]) * np.sin(2.31*q[:, 1]) * np.sin(2.52*q[:, 2]) + 0.03\n"
                          "    return part(w, 'waves', 'steel')\n",
                          2,
                          {-1.5, -1.5, -1.5},
                          {1.5, 1.5, 1.5},
                          2.2011};
/* No number below z = -0.2, which cuts the ball. */
const ImplicitNode kHalf{"def sdf(p):\n"
                         "    d = part(sphere(p, 0.5), 'ball', 'oak')\n"
                         "    return d + 0.01*np.log(p[:, 2] + 0.2)\n"};
const ImplicitNode kFine{
    "def sdf(p):\n    return part(sphere(p, 0.5), 'ball', 'oak')\n", 0, {-1, -1, -1}, {1, 1, 1}, 0.03};

struct Want {
  const char *name;
  ImplicitNode node;
  const char *error;
  std::vector<const char *> says;
  bool faulty;
  int64_t max_ids = 0;
};

const std::vector<Want> &wanted()
{
  static const std::vector<Want> all = {
      {"waves",
       kWaves,
       "",
       {"Triangles that cross each other, and those around them, have the material \"fault\"."},
       true},
      {"half",
       kHalf,
       "gives no number at a point",
       {"Places where the program gives no number count as empty", "the material \"fault\"."},
       true},
      {"fine",
       kFine,
       "too many triangles",
       {"It has a detail of 0.", " m, so smaller things are missing."},
       false,
       40000},
  };
  return all;
}

void set_limits(NodeBench &b, const Want &w)
{
  if (w.max_ids) {
    b.options.limits.max_ids = w.max_ids;
  }
}

std::map<std::string, size_t> materials_of(const PartialMesh &mesh)
{
  std::map<std::string, size_t> out;
  for (size_t t = 0; t < mesh.triangle_count(); t++) {
    out[mesh.parts[mesh.part[t]].material.c_str()]++;
  }
  return out;
}

/* One group of triangles for each material. */
void write_all(const std::string &folder)
{
  for (const Want &w : wanted()) {
    NodeBench b(w.node);
    set_limits(b, w);
    b.options.partial_results = true;
    UT_CHECK(!b.attempt() && b.r.error.partial);
    shape::PlacedMesh mesh;
    string why;
    UT_CHECK(b.r.error.partial && shape::build_partial_mesh(*b.r.error.partial, {}, mesh, why));
    FILE *file = fopen((folder + "/" + w.name + ".obj").c_str(), "wb");
    UT_CHECK(file != nullptr);
    if (!file) {
      return;
    }
    for (size_t i = 0; i < size_t(mesh.positions.size()); i += 3) {
      fprintf(file, "v %.9g %.9g %.9g\n", mesh.positions[i], mesh.positions[i + 1], mesh.positions[i + 2]);
    }
    for (size_t p = 0; p < size_t(mesh.parts.size()); p++) {
      const size_t end = p + 1 < size_t(mesh.parts.size()) ? mesh.parts[p + 1].first_index : mesh.indices.size();
      fprintf(file, "usemtl %s\n", mesh.materials[mesh.parts[p].material].c_str());
      for (size_t i = mesh.parts[p].first_index; i < end; i += 3) {
        fprintf(file, "f %u %u %u\n", mesh.indices[i] + 1, mesh.indices[i + 1] + 1, mesh.indices[i + 2] + 1);
      }
    }
    fclose(file);
  }
}

void test_shown()
{
  for (const Want &w : wanted()) {
    NodeBench off(w.node), on(w.node);
    set_limits(off, w);
    set_limits(on, w);
    on.options.partial_results = true;
    UT_CHECK(off.refuses(w.error) && on.refuses(w.error));
    const Error &plain = off.r.error, &error = on.r.error;
    /* Without the option, the error only says that there would be something. Its text is the same. */
    UT_CHECK(plain.partial_available && !plain.partial && error.partial_available && error.partial);
    UT_CHECK(std::string(plain.describe().c_str()) == error.describe().c_str());
    if (!error.partial) {
      fprintf(stderr, "%s: nothing is shown\n", w.name);
      continue;
    }
    const PartialMesh &mesh = *error.partial;
    const size_t faulty = size_t(std::count(mesh.faulty.begin(), mesh.faulty.end(), 1));
    const std::string says = mesh.shows.c_str();
    printf("%s: %s\n  %zu triangles, %zu of them faulty. %s\n", w.name, error.describe().c_str(), mesh.triangle_count(),
           faulty, says.c_str());
    UT_CHECK(mesh.sound() && mesh.triangle_count() > 100 && (faulty > 0) == w.faulty && faulty < mesh.triangle_count());
    UT_CHECK(says.starts_with("what is shown is only a partial result.") && 
             says.ends_with("without what later nodes do."));
    for (const char *part : w.says) {
      UT_CHECK(says.find(part) != std::string::npos);
    }
    UT_CHECK(materials_of(mesh).begin()->first == (w.node.unit == 2 ? "steel" : "oak"));
    double most = 0;
    for (const PartialMesh::Point &v : mesh.vertices) {
      most = std::max(most, std::fabs(v.at[0]));
    }
    UT_CHECK(w.node.unit == 2 ? most > 0.0007 && most < 0.0016 : std::fabs(most - 0.5) < 0.05);

    /* The cache has nothing of it: the op runs again, and gives the same. */
    const Hash128 first = mesh.hash;
    UT_CHECK(on.refuses(w.error) && on.r.stats.op_runs == 1 && on.r.error.partial && on.r.error.partial->hash == first);
    on.options.partial_results = false;
    UT_CHECK(on.refuses(w.error) && on.r.stats.op_runs == 1 && !on.r.error.partial);
  }
}

/* The places without a number lie at the cut, and only there. */
void test_missing()
{
  NodeBench b(kHalf);
  b.options.partial_results = true;
  UT_CHECK(b.refuses("gives no number") && b.r.error.partial);
  const PartialMesh &mesh = *b.r.error.partial;
  double lowest = 1, highest = -1;
  for (size_t t = 0; t < mesh.triangle_count(); t++) {
    for (int i = 0; i < 3; i++) {
      const double z = mesh.vertices[mesh.corners[3 * t + i]].at[2];
      lowest = std::min(lowest, z);
      highest = mesh.faulty[t] ? std::max(highest, z) : highest;
    }
  }
  UT_CHECK(std::fabs(lowest + 0.2) < 0.01 && highest < -0.1);
}

/* Errors that leave nothing to look at. */
void test_nothing()
{
  ImplicitNode empty{"def sdf(p):\n    return sphere(p, 0.5) + 3\n"}, flat = kFine;
  flat.high[0] = -2;
  for (const ImplicitNode &s : {ImplicitNode{"def sdf(p):\n    return spere(p, 1)\n"}, empty, flat}) {
    NodeBench b(s);
    b.options.partial_results = true;
    UT_CHECK(b.refuses("") && !b.r.error.partial_available && !b.r.error.partial);
  }
}

/* A tetrahedron with edges of a metre. The last triangle has no part. */
implicit::TriangleMesh corner()
{
  implicit::TriangleMesh m;
  for (const auto &v : {std::array<int64_t, 3>{0, 0, 0}, {8192, 0, 0}, {0, 8192, 0}, {0, 0, 8192}}) {
    implicit::GridPoint p;
    for (int a = 0; a < 3; a++) {
      p[a].raw = v[a];
    }
    m.vertices.append(p);
  }
  for (const uint32_t c : {0, 2, 1, 0, 1, 3, 0, 3, 2, 1, 2, 3}) {
    m.corners.append(c);
  }
  for (const int32_t owner : {0, 1, 1, -1}) {
    m.owner.append(owner);
  }
  return m;
}

/* Faults that no known program causes, so they are made here. test_implicit_repair checks which triangles the mesher
 * marks. */
void test_made_faults()
{
  using Kind = implicit::MeshFault::Kind;
  const Vector<shape::PartNames> parts = {{"a", "steel"}, {"b", "oak"}};
  const auto good = [](const PartialMesh &m, int marked, const char *says) {
    const std::string all = m.shows.c_str();
    const bool right = m.sound() && m.triangle_count() == 4 &&
                       std::count(m.faulty.begin(), m.faulty.end(), 1) == marked &&
                       m.parts.size() == 3 && m.part[0] == 0 && m.part[2] == 1 && m.part[3] == 2 &&
                       view(m.parts[1].material) == "oak" && m.parts[2].name.size() == 0 && m.vertices[1].at[0] == 1 &&
                       all.find(says) != std::string::npos;
    if (!right) {
      fprintf(stderr, "wrong: %s\n", all.c_str());
    }
    return right;
  };
  const std::pair<Kind, const char *> nested[] = {
      {Kind::solid_in_solid, "The solid that lies inside another one has the material \"fault\". Only a cut"},
      {Kind::hollow_in_hollow, "The hollow that lies inside another one has the material \"fault\". Only a cut"},
      {Kind::hollow_in_nothing, "The hollow that lies outside of all solids has the material \"fault\"."}};
  for (const auto &[kind, says] : nested) {
    implicit::MeshFault fault;
    fault.kind = kind;
    Vector<uint8_t> faulty = {0, 1, 1, 0};
    PartialMesh out;
    UT_CHECK(shape::has_partial(fault));
    UT_CHECK(shape::show_mesh_fault(
        implicit::Model(), {}, fault, corner(), faulty, {parts.data(), parts.size()}, "m", out));
    UT_CHECK(good(out, 2, says));
  }
  shape::ImplicitBodyFault refused;
  refused.triangles = {3, 7}; /* there is no triangle 7 */
  PartialMesh out;
  shape::show_refused_mesh(corner(), refused, {parts.data(), parts.size()}, out);
  UT_CHECK(good(out, 1, "The triangles that the error is about have the material \"fault\"."));
}

/* A model without an error is the same with the option. */
void test_sound_model()
{
  ImplicitNode s = kFine;
  s.detail = 0.15;
  NodeBench off(s), on(s);
  on.options.partial_results = true;
  off.run_ok();
  on.run_ok();
  UT_CHECK(off.r.outputs[0].hash() == on.r.outputs[0].hash() && off.report() == on.report());
  UT_CHECK(!on.r.error.partial_available && !on.r.error.partial);
  /* and it is found in the cache when the option changes */
  on.options.partial_results = false;
  on.run_ok();
  UT_CHECK(on.r.stats.op_runs == 0);
}

/* ---- the drawn mesh ---- */

/* Two triangles of two parts, and a faulty one. */
PartialMesh three_triangles()
{
  PartialMesh m;
  for (const auto &v : {std::array<double, 3>{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}}) {
    m.vertices.append({{v[0], v[1], v[2]}});
  }
  for (const uint32_t c : {0, 2, 1, 0, 1, 3, 0, 3, 2}) {
    m.corners.append(c);
  }
  for (const int32_t p : {0, 1, 1}) {
    m.part.append(p);
  }
  for (const uint8_t f : {0, 0, 1}) {
    m.faulty.append(f);
  }
  m.parts.append({"a", "steel"});
  m.parts.append({"b", "oak"});
  m.shows = "three triangles.";
  return m;
}

void test_drawn()
{
  const PartialMesh m = three_triangles();
  UT_CHECK(m.sound());
  shape::PlacedMesh out;
  string why;
  UT_CHECK(shape::build_partial_mesh(m, {}, out, why) && out.partial() && out.faces == 0);
  UT_CHECK(out.materials.size() == 3 && view(out.materials[0]) == "fault" && view(out.materials[1]) == "oak" &&
           view(out.materials[2]) == "steel");
  UT_CHECK(out.positions.size() == 27 && out.indices.size() == 9 && out.parts.size() == 3);
  for (int i = 0; i < 3; i++) {
    UT_CHECK(out.parts[i].first_index == uint32_t(3 * i) && out.parts[i].face == shape::PlacedMesh::kNoFace);
  }
  /* The faulty one lies in x = 0 and faces to -x; the one of steel faces down. */
  UT_CHECK(out.normals[0] == -1 && out.normals[1] == 0 && out.normals[18 + 2] == -1);
  UT_CHECK(out.lo[0] == 0 && out.hi[0] == 1 && out.hi[2] == 1);

  for (const shape::MeshLimits &limits :
       {shape::MeshLimits{.vertices = 8}, shape::MeshLimits{.indices = 8}, shape::MeshLimits{.materials = 2}}) {
    shape::PlacedMesh none;
    UT_CHECK(!shape::build_partial_mesh(m, limits, none, why));
    UT_CHECK(view(why) == "the partial result is too large to be drawn");
  }
  shape::PlacedMesh empty;
  UT_CHECK(!empty.partial());
}

void test_unsound()
{
  const auto breaks = [](auto change) {
    PartialMesh m = three_triangles();
    change(m);
    return !m.sound();
  };
  UT_CHECK(breaks([](PartialMesh &m) { m.corners[4] = 4; }));
  UT_CHECK(breaks([](PartialMesh &m) { m.corners.resize(8); }));
  UT_CHECK(breaks([](PartialMesh &m) { m.part[1] = 2; }));
  UT_CHECK(breaks([](PartialMesh &m) { m.part[1] = -1; }));
  UT_CHECK(breaks([](PartialMesh &m) { m.faulty.resize(2); }));
  UT_CHECK(breaks([](PartialMesh &m) { m.vertices[2].at[1] = NAN; }));
  UT_CHECK(breaks([](PartialMesh &m) { m = PartialMesh(); }));

  const Hash128 whole = three_triangles().content_hash();
  const auto differs = [&](auto change) {
    PartialMesh m = three_triangles();
    change(m);
    return !(m.content_hash() == whole);
  };
  UT_CHECK(!differs([](PartialMesh &) {}));
  UT_CHECK(differs([](PartialMesh &m) { m.faulty[0] = 1; }));
  UT_CHECK(differs([](PartialMesh &m) { m.part[0] = 1; }));
  UT_CHECK(differs([](PartialMesh &m) { m.vertices[0].at[0] = 0.5; }));
  UT_CHECK(differs([](PartialMesh &m) { m.parts[0].material = "tin"; }));
  UT_CHECK(differs([](PartialMesh &m) { m.shows = "others."; }));
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 3 && std::string(argv[1]) == "--write") {
    write_all(argv[2]);
    return ut_test_end();
  }
  test_shown();
  test_missing();
  test_nothing();
  test_made_faults();
  test_sound_model();
  test_drawn();
  test_unsound();
  return ut_test_end();
}
