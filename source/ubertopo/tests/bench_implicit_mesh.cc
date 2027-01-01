/* ut_bench_implicit_mesh: meshes the models of implicit surfaces (docs/plans/2026-12-30-implicit-mesher.md). Prints
 * times and memory, and can write the meshes to files. Not in ctest.
 *
 *   ut_bench_implicit_mesh [options]
 *     --models q1C,q3D   default: the 12 in tests/data/implicit
 *     --divide 2         cells of the experiment's size divided by this (1)
 *     --threads 1        (4)
 *     --repeats 5        runs for each model, of which the median is printed (1)
 *     --body 1           0: only the mesh before the rounding. 1: also the way to the body. 2: also the full check (0)
 *     --data <folder>    of the models' text files
 *     --programs <folder>  takes the formula from <model>.py there instead of the saved graph
 *     --out <folder>     writes <model>.mesh there
 *
 * A .mesh file has little-endian numbers without gaps:
 *   int64   count of vertices, count of triangles
 *   double  3 for each vertex, in cells from the corner of the grid
 *   uint64  a key for each vertex
 *   uint32  3 vertices for each triangle
 *   uint64  a key for each triangle */

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

#include "support/implicit_model.h"
#include "support/implicit_program.h"
#include "ubertopo/implicit/lang/read.h"
#include "ubertopo/implicit/mesh/clean.h"
#include "ubertopo/implicit/mesh/small_places.h"
#include "ubertopo/shape/implicit/implicit_body.h"

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
/* after windows.h */
#include <psapi.h>
#else
#include <sys/resource.h>
#endif

using namespace implicit_test;
using namespace ubertopo::implicit;
namespace shape = ubertopo::shape;

namespace {

/** The most memory that this process has had, in MB. */
double peak_memory()
{
#ifdef _WIN32
  PROCESS_MEMORY_COUNTERS counters;
  return K32GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)) ?
             double(counters.PeakWorkingSetSize) / 1e6 :
             0;
#else
  rusage usage;
  return getrusage(RUSAGE_SELF, &usage) ? 0 : double(usage.ru_maxrss) / 1e3;
#endif
}

struct Options {
  std::vector<std::string> models{std::begin(kModelNames), std::end(kModelNames)};
  std::string data = UT_IMPLICIT_DATA_DIR, programs, out;
  int divide = 1, threads = 4, repeats = 1, body = 0;
};

bool read_options(int argc, char **argv, Options &options)
{
  for (int i = 1; i + 1 < argc; i += 2) {
    const std::string_view name = argv[i];
    const char *value = argv[i + 1];
    if (name == "--models") {
      options.models.clear();
      for (std::string_view rest = value; !rest.empty();) {
        const size_t end = std::min(rest.find(','), rest.size());
        options.models.emplace_back(rest.substr(0, end));
        rest.remove_prefix(std::min(end + 1, rest.size()));
      }
    }
    else if (name == "--data" || name == "--programs" || name == "--out") {
      (name == "--data" ? options.data : name == "--programs" ? options.programs : options.out) = value;
    }
    else {
      int *to = name == "--divide"    ? &options.divide
                : name == "--threads" ? &options.threads
                : name == "--repeats" ? &options.repeats
                : name == "--body"    ? &options.body
                                      : nullptr;
      if (!to || (*to = atoi(value)) < (to == &options.body ? 0 : 1)) {
        return false;
      }
    }
  }
  return argc % 2 == 1;
}

/** Replaces the formula by that of the program's text. */
bool read_program_formula(const std::string &folder, const std::string &name, Formula &formula)
{
  SavedProgram saved;
  ModelText text;
  ReadFault fault;
  if (!read_program(folder, name, saved)) {
    return false;
  }
  if (!read_model(saved.program.text, {.overlap = saved.program.overlap}, text, fault)) {
    fprintf(stderr, "%s: line %d: %s\n", name.c_str(), fault.line, fault.text.c_str());
    return false;
  }
  formula = text.formula;
  return true;
}

template <typename T> bool write(FILE *file, const T *data, size_t count)
{
  return fwrite(data, sizeof(T), count, file) == count;
}

bool write_mesh(const std::string &path, const ContourMesh &mesh)
{
  static_assert(sizeof(CellPoint) == 3 * sizeof(double));
  FILE *file = fopen(path.c_str(), "wb");
  if (!file) {
    return false;
  }
  const int64_t counts[2] = {int64_t(mesh.vertices.size()), int64_t(mesh.triangle_count())};
  bool ok = write(file, counts, 2);
  ok &= write(file, mesh.vertices.data(), mesh.vertices.size());
  ok &= write(file, mesh.vertex_keys.data(), mesh.vertex_keys.size());
  ok &= write(file, mesh.corners.data(), mesh.corners.size());
  ok &= write(file, mesh.face_keys.data(), mesh.face_keys.size());
  return fclose(file) == 0 && ok;
}

/** Times of the steps, each the median of several runs. */
class Steps {
public:
  explicit Steps(int repeats) : repeats_(repeats) {}

  /** Calls run(). @p prepare gives it a fresh start, and isn't measured. */
  template <typename Prepare, typename Run> void add(const char *name, Prepare prepare, Run run)
  {
    std::vector<double> times;
    for (int i = 0; i < repeats_; i++) {
      prepare();
      const auto begin = std::chrono::steady_clock::now();
      run();
      times.push_back(std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count());
    }
    std::sort(times.begin(), times.end());
    printf("  %-28s %7.3f s, at most %.0f MB so far\n", name, times[times.size() / 2], peak_memory());
  }

private:
  int repeats_;
};

/** The steps that make_implicit_body() goes through, and then all of it at once. */
bool measure_steps(const Model &model, const MeshOptions &options, const ContourMesh &contour,
                   const ContourMesh &safe, int repeats, bool check)
{
  const double steps = options.meters_per_unit * 8192, cell = options.cell * steps;
  Steps out(repeats);
  const auto nothing = [] {};
  MeshReport report;
  MeshFault fault;
  {
    MeshInput input{model};
    std::copy_n(options.lo, 3, input.space.lo);
    std::copy_n(options.hi, 3, input.space.hi);
    input.threads = options.threads;
    Crossings crossings;
    if (!make_grid(options.lo, options.hi, options.cell, input.grid) ||
        !find_crossings(input, options.most_triangles, crossings, fault))
    {
      return false;
    }
    out.add("places of small things", [&] { report.small_places = {}; },
            [&] { find_small_places(input, crossings, most_small_cells(crossings), report.small_places); });
  }
  CellGrid grid{{}, cell};
  for (int a = 0; a < 3; a++) {
    grid.corner[a] = grid_origin(options.lo[a], options.cell) * steps;
  }
  TriangleMesh rounded, rounded_safe, mesh, safe_mesh;
  Pieces found, pieces;
  out.add("rounding, pieces", nothing, [&] {
    round_to_grid(contour, grid, rounded);
    round_to_grid(safe, grid, rounded_safe);
    find_pieces(safe, found);
  });
  CleanReport cleaned;
  CleanFault left;
  bool ok = true;
  out.add(
      "repair, check of the pieces",
      [&] {
        mesh = rounded;
        safe_mesh = rounded_safe;
        pieces = found;
        cleaned = {};
      },
      [&] { ok = clean_mesh(mesh, safe_mesh, cell, pieces, cleaned, left); });
  if (!ok) {
    return false;
  }
  printf("  %u bad pairs, %u collapsed, %u moved, %u joined, %u dropped; %d pieces; %lld small places%s\n",
         cleaned.repair.bad_pairs, cleaned.repair.collapsed, cleaned.repair.moved, cleaned.repair.joined,
         cleaned.flat_or_inverted + cleaned.nested_wrongly, int(pieces.list.size()), (long long)report.small_places.count,
         report.small_places.searched_all ? "" : ", not all searched");
  shape::ImplicitBodyNames names;
  names.whole = {"model", "stone"};
  shape::Body body;
  shape::ImplicitBodyFault refused;
  const auto fresh = [&] { body = {}; };
  out.add("body", fresh, [&] { ok = ok && body_of_mesh(mesh, pieces, names, false, 1, body, refused); });
  out.add("everything", fresh, [&] { ok = ok && make_implicit_body(model, options, names, false, body, report, refused); });
  if (check) {
    out.add("everything with full check", fresh,
            [&] { ok = ok && make_implicit_body(model, options, names, true, body, report, refused); });
  }
  if (!ok) {
    printf("  no body: %s%s\n", refused.mesh.message(), refused.text.c_str());
  }
  return ok;
}

} // namespace

int main(int argc, char **argv)
{
  Options options;
  if (!read_options(argc, argv, options)) {
    fprintf(stderr, "wrong options, see the top of bench_implicit_mesh.cc\n");
    return 2;
  }
  setvbuf(stdout, nullptr, _IONBF, 0);
  bool ok = true;
  for (const std::string &name : options.models) {
    ModelFile file;
    Model model;
    if (!read_model(options.data.c_str(), name.c_str(), file) ||
        (!options.programs.empty() && !read_program_formula(options.programs, name, file.formula)) ||
        model.build(file.formula))
    {
      fprintf(stderr, "%s: can't be read from %s\n", name.c_str(), options.data.c_str());
      return 2;
    }
    MeshOptions mesh_options;
    std::copy(file.lo, file.lo + 3, mesh_options.lo);
    std::copy(file.hi, file.hi + 3, mesh_options.hi);
    mesh_options.cell = file.cell / options.divide;
    mesh_options.meters_per_unit = meters_per_unit(name);
    mesh_options.threads = options.threads;
    mesh_options.most_triangles = 100'000'000;
    ContourMesh mesh, safe;
    MeshReport report;
    MeshFault fault;
    std::vector<double> times;
    for (int i = 0; i < options.repeats; i++) {
      const auto begin = std::chrono::steady_clock::now();
      make_contour(model, mesh_options, mesh, safe, report, fault);
      times.push_back(std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count());
    }
    std::sort(times.begin(), times.end());
    if (fault) {
      printf("%s: %s, at %g %g %g\n", name.c_str(), fault.message(), fault.at[0], fault.at[1], fault.at[2]);
      ok = false;
      continue;
    }
    printf("%s: %zu nodes, %zu vertices, %zu triangles, median %.3f s, best %.3f s, at most %.0f MB so far%s\n", name.c_str(),
           file.formula.nodes.size(), mesh.vertices.size(), mesh.triangle_count(), times[times.size() / 2], times[0], peak_memory(),
           report.cut_off_at_box ? ", cut off at its box" : "");
    ok = (!options.body || measure_steps(model, mesh_options, mesh, safe, options.repeats, options.body > 1)) && ok;
    if (!options.out.empty() && !write_mesh(options.out + "/" + name + ".mesh", mesh)) {
      fprintf(stderr, "%s: can't be written to %s\n", name.c_str(), options.out.c_str());
      ok = false;
    }
  }
  return ok ? 0 : 1;
}
