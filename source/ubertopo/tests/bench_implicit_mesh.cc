/* ut_bench_implicit_mesh: meshes the models of implicit surfaces (docs/plans/2026-12-30-implicit-mesher.md). Prints
 * times and memory, and can write the meshes to files. Not in ctest.
 *
 *   ut_bench_implicit_mesh [options]
 *     --models q1C,q3D   default: the 12 in tests/data/implicit
 *     --divide 2         cells of the experiment's size divided by this (1)
 *     --threads 1        (4)
 *     --repeats 5        runs for each model, of which the median is printed (1)
 *     --data <folder>    of the models' text files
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
#include "ubertopo/implicit/mesh/mesher.h"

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
  std::string data = UT_IMPLICIT_DATA_DIR, out;
  int divide = 1, threads = 4, repeats = 1;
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
    else if (name == "--data" || name == "--out") {
      (name == "--data" ? options.data : options.out) = value;
    }
    else {
      int *to = name == "--divide"    ? &options.divide
                : name == "--threads" ? &options.threads
                : name == "--repeats" ? &options.repeats
                                      : nullptr;
      if (!to || (*to = atoi(value)) < 1) {
        return false;
      }
    }
  }
  return argc % 2 == 1;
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
    if (!read_model(options.data.c_str(), name.c_str(), file) || model.build(file.formula)) {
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
    ContourMesh mesh;
    MeshReport report;
    MeshFault fault;
    std::vector<double> times;
    for (int i = 0; i < options.repeats; i++) {
      const auto begin = std::chrono::steady_clock::now();
      make_contour(model, mesh_options, mesh, report, fault);
      times.push_back(std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count());
    }
    std::sort(times.begin(), times.end());
    if (fault) {
      printf("%s: %s, at %g %g %g\n", name.c_str(), fault.message(), fault.at[0], fault.at[1], fault.at[2]);
      ok = false;
      continue;
    }
    printf("%s: %zu vertices, %zu triangles, median %.3f s, best %.3f s, at most %.0f MB so far%s\n", name.c_str(),
           mesh.vertices.size(), mesh.triangle_count(), times[times.size() / 2], times[0], peak_memory(),
           report.cut_off_at_box ? ", cut off at its box" : "");
    if (!options.out.empty() && !write_mesh(options.out + "/" + name + ".mesh", mesh)) {
      fprintf(stderr, "%s: can't be written to %s\n", name.c_str(), options.out.c_str());
      ok = false;
    }
  }
  return ok ? 0 : 1;
}
