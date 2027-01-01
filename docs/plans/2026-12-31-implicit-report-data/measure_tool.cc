/* model_tool <program.py> <out.bin> lox loy loz hix hiy hiz cell meters_per_unit threads
 * model_tool eval <program.py> <points.bin> <values.bin> <overlap>: points and values are doubles; x y z for each point.
 * Reads a program and meshes it. Prints one line for each fact; out.bin: counts, vertices (double, units), triangles, owners. */
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "ubertopo/implicit/eval/evaluator.h"
#include "ubertopo/implicit/lang/read.h"
#include "ubertopo/implicit/mesh/mesher.h"
#include "ubertopo/shape/implicit/implicit_body.h"
#include "ubertopo/topo/query/thickness.h"
#include "ubertopo/topo/query/shape.h"
#include <chrono>

using namespace ubertopo;
using namespace ubertopo::implicit;

static bool read_file(const char *path, std::string &text)
{
  FILE *file = fopen(path, "rb");
  if (!file) {
    return false;
  }
  char part[4096];
  while (const size_t n = fread(part, 1, sizeof(part), file)) {
    text.append(part, n);
  }
  fclose(file);
  return true;
}

static int evaluate(char **argv)
{
  std::string text, points;
  if (!read_file(argv[2], text) || !read_file(argv[3], points)) {
    return 2;
  }
  ModelText made;
  ReadFault fault;
  Model model;
  if (!read_model(text, {.overlap = atof(argv[5])}, made, fault)) {
    printf("refused reader %d %d %s\n", fault.line, fault.column, fault.text.c_str());
    return 1;
  }
  if (model.build(made.formula)) {
    return 2;
  }
  const size_t n = points.size() / 24;
  const double *p = reinterpret_cast<const double *>(points.data());
  std::vector<double> x(n), y(n), z(n), v(n);
  for (size_t i = 0; i < n; i++) {
    x[i] = p[3 * i], y[i] = p[3 * i + 1], z[i] = p[3 * i + 2];
  }
  Evaluator evaluator(model);
  evaluator.values(model.graph(), x.data(), y.data(), z.data(), int(n), v.data());
  FILE *out = fopen(argv[4], "wb");
  return out && fwrite(v.data(), 8, n, out) == n && fclose(out) == 0 ? 0 : 2;
}

int main(int argc, char **argv)
{
  if (argc == 6 && std::string(argv[1]) == "eval") {
    return evaluate(argv);
  }
  if (argc != 12) {
    fprintf(stderr, "wrong arguments\n");
    return 2;
  }
  std::string text;
  if (!read_file(argv[1], text)) {
    return 2;
  }

  MeshOptions options;
  for (int i = 0; i < 3; i++) {
    options.lo[i] = atof(argv[3 + i]);
    options.hi[i] = atof(argv[6 + i]);
  }
  options.cell = atof(argv[9]);
  options.meters_per_unit = atof(argv[10]);
  options.threads = atoi(argv[11]);
  options.most_triangles = 20'000'000;

  ModelText model_text;
  ReadFault fault;
  if (!read_model(text, {.overlap = options.cell * 1e-6}, model_text, fault)) {
    printf("refused reader %d %d %s\n", fault.line, fault.column, fault.text.c_str());
    return 1;
  }
  Model model;
  if (const FormulaError error = model.build(model_text.formula)) {
    printf("refused evaluator 0 0 %s\n", error.message);
    return 1;
  }
  printf("nodes %zu\n", model_text.formula.nodes.size());
  TriangleMesh mesh;
  Pieces pieces;
  MeshReport report;
  MeshFault bad;
  const bool ok = make_mesh(model, options, mesh, pieces, report, bad);
  for (const SmallPlaces::Place &p : report.small_places.largest) {
    printf("small %.9g %.9g %.9g %.9g %.9g %.9g\n", p.lo[0], p.lo[1], p.lo[2], p.hi[0], p.hi[1], p.hi[2]);
  }
  printf("small_count %lld %d\n", (long long)report.small_places.count, int(report.small_places.searched_all));
  if (!ok) {
    const int line = bad.kind == MeshFault::Kind::not_a_number ? line_of_bad_value(model, model_text, bad.at) : 0;
    printf("refused mesher %d 0 %d %.9g %.9g %.9g %lld %.9g %s\n", line, int(bad.kind), bad.at[0], bad.at[1], bad.at[2],
           (long long)bad.count, bad.cell, bad.message());
    return 1;
  }
  printf("cut_off %d\nrepairs %u\ndropped %u %.9g %.9g %.9g %.9g %.9g %.9g\n", int(report.cut_off_at_box), report.repairs,
         report.dropped_pieces, report.widest_dropped.lo[0], report.widest_dropped.lo[1], report.widest_dropped.lo[2],
         report.widest_dropped.hi[0], report.widest_dropped.hi[1], report.widest_dropped.hi[2]);
  if (report.unclear_owner) {
    printf("unclear %.9g %.9g %.9g\n", report.unclear_at[0], report.unclear_at[1], report.unclear_at[2]);
  }
  int solid = 0;
  for (const Piece &piece : pieces.list) {
    solid += piece.solid;
  }
  printf("pieces %d %d\n", solid, int(pieces.list.size()) - solid);
  for (const PartText &p : model_text.parts) {
    printf("part %s %s\n", p.name.c_str(), p.material.c_str());
  }
  {
    using Clock = std::chrono::steady_clock;
    auto t0 = Clock::now();
    const auto lap = [&](const char *name) {
      const auto now = Clock::now();
      printf("time %s %.3f\n", name, std::chrono::duration<double>(now - t0).count());
      t0 = Clock::now();
    };
    shape::ImplicitBodyNames names;
    names.whole = {"model", "stone"};
    std::vector<shape::PartNames> parts;
    for (const PartText &p : model_text.parts) {
      parts.push_back({p.name, p.material});
    }
    names.parts = {parts.data(), parts.size()};
    shape::Body body;
    shape::ImplicitBodyFault refused;
    if (!shape::body_of_mesh(mesh, pieces, names, false, options.meters_per_unit, body, refused)) {
      printf("no body %s\n", refused.text.c_str());
      return 1;
    }
    lap("body");
    topo::TessCache<geom::Lattice> tess;
    tess.build(body.k);
    lap("tess");
    topo::FaceBvh<geom::Lattice> bvh;
    bvh.build(body.k, tess);
    lap("bvh");
    const auto solid_set = topo::surface_of_solid(topo::solid_of_occupancy(body.k, tess));
    lap("set");
    {
      topo::ThicknessOptions o;
      o.method = topo::ThicknessMethod::Ray;
      o.target_samples = 3000;
      o.max_rounds = 0;
      o.largest_ball = false;
      o.keep_samples = true;
      const topo::Thickness r = topo::thickness(solid_set, topo::Placement(), o, &bvh);
      lap("rays");
      const double u = 1 / options.meters_per_unit;
      FILE *f = fopen((std::string(argv[2]) + ".rays").c_str(), "wb");
      for (const auto &q : r.samples) {
        const double row[9] = {q.point[0] * u, q.point[1] * u, q.point[2] * u, q.low * u, q.opposite[0] * u, q.opposite[1] * u,
                               q.opposite[2] * u, double(q.side / 2), q.has_opposite ? double(q.opposite_side / 2) : -1};
        fwrite(row, 8, 9, f);
      }
      fclose(f);
    }
  }
  const double unit = 1 / (8192 * options.meters_per_unit);
  std::vector<double> vertices;
  for (const auto &v : mesh.vertices) {
    for (int i = 0; i < 3; i++) {
      vertices.push_back(double(v[i].raw) * unit);
    }
  }
  FILE *out = fopen(argv[2], "wb");
  if (!out) {
    return 2;
  }
  const int64_t counts[2] = {int64_t(mesh.vertices.size()), int64_t(mesh.triangle_count())};
  const bool written = fwrite(counts, 8, 2, out) == 2 &&
                       fwrite(vertices.data(), 8, vertices.size(), out) == vertices.size() &&
                       fwrite(mesh.corners.data(), 4, mesh.corners.size(), out) == mesh.corners.size() &&
                       fwrite(mesh.owner.data(), 4, mesh.owner.size(), out) == mesh.owner.size();
  return fclose(out) == 0 && written ? 0 : 2;
}
