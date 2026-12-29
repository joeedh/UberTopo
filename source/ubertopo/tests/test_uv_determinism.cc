/* Determinism of the unwrap (plan 2026-12-03-uv-phase3 W18; P1;
 * docs/plans/2026-12-08-uv-w18-probes.md), measure only: the owner's
 * narrowed scope (2026-12-06) is that no difference fails the test.
 *
 * Thread counts. Each case point (the short list, or with --all the whole
 * default sweep) is unwrapped (uv::unwrap, the bulk path) on three complexes
 * built alike, in double, float and Lattice, with pack mode None (plain
 * packing on the Pack cases too, C4 in Auto mode too), under:
 *  - 1: the whole unwrap as one pool task with ScopedBandCount(1): chunked
 *    loops run serially and parallel_worker_count is 1, so the ordering and
 *    the factorization are serial too;
 *  - 2: the calling thread with ScopedBandCount(2): the chunked loops in two
 *    bands; the ordering and the factorization use the pool's workers (their
 *    count isn't the band count), as under N;
 *  - N: the calling thread with ScopedBandCount(LITESTL_WORKERS_COUNT).
 * Compared, byte for byte, with the run at 1: every value of the layout's
 * columns (coord, seam, chart, page) over live rows, and topo::content_hash.
 * A difference is printed and counted (rows, and the largest coord
 * difference relative to the layout's UV extent), not gated.
 *
 * Platforms. Each run's layout hash (FNV-1a 64 over the column values of
 * live rows, in row order) is compared with the recorded files in
 * tests/data/uv/determinism/<platform>.txt: for this platform, the runs whose
 * hash changed since the recording; for the others, the runs that differ.
 * Neither is gated (no hash shared across platforms is a CI gate). --record
 * rewrites this platform's file from the run (use it with --all).
 *
 * Usage: test_uv_determinism [--all] [--record] [-v] [--case ID] */

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>

#include "litestl/util/map.h"
#include "litestl/util/task.h"
#include "support/uv_family_test.h"
#include "support/uv_mesh.h"
#include "ubertopo/topo/io.h"
#include "ubertopo/topo/schema.h"
#include "ubertopo/uv/api.h"
#include "ubertopo/uv/layout.h"

using namespace ubertopo;
using litestl::math::float2;
namespace uvcases = test::uvcases;
namespace ue = test::uvexpect;
namespace util = litestl::util;
namespace task = litestl::task;

namespace {

/* as test_uv_api */
const char *const kShortCases[] = {"T1", "G2", "C2", "C5", "C6", "P1", "P7", "P8", "F4", "N1", "N2", "F3"};
const char *const kPackCases[] = {"K1", "K2", "K3", "K4", "K5", "K6", "K7", "P8", "T5", "N4"};

bool listed(std::string_view id, std::span<const char *const> l)
{
  for (const char *c : l) {
    if (id == c) {
      return true;
    }
  }
  return false;
}

const char *platform_name()
{
#if defined(_MSC_VER) && defined(__clang__)
  const char *base = "win-clang-cl";
#elif defined(_MSC_VER)
  const char *base = "win-msvc";
#elif defined(__APPLE__)
  const char *base = "mac-clang";
#elif defined(__clang__)
  const char *base = "linux-clang";
#elif defined(__GNUC__)
  const char *base = "linux-gcc";
#else
  const char *base = "unknown";
#endif
#if defined(__aarch64__) || defined(_M_ARM64)
  static std::string s = std::string(base) + "-arm64";
  return s.c_str();
#elif defined(__AVX2__) && defined(__FMA__)
  static std::string s = std::string(base) + "-v3";
  return s.c_str();
#else
  return base;
#endif
}
const char *const kPlatforms[] = {"win-clang-cl", "win-msvc",       "linux-clang", "linux-gcc",
                                  "linux-clang-v3", "linux-gcc-v3", "mac-clang",   "mac-clang-arm64"};

/* ---- the layout's values ---- */

struct Fnv {
  uint64_t h = 0xcbf29ce484222325ull;
  void add(const void *p, size_t n)
  {
    const uint8_t *b = static_cast<const uint8_t *>(p);
    for (size_t i = 0; i < n; i++) {
      h = (h ^ b[i]) * 0x100000001b3ull;
    }
  }
};

/** The layout's column values over live rows, in row order. */
struct LayoutValues {
  util::Vector<float2> coord;
  util::Vector<uint8_t> seam;
  util::Vector<uint32_t> chart, page;
  bool has_seam = false, has_chart = false, has_page = false;
  ident::PersistentId content{};

  uint64_t hash() const
  {
    Fnv f;
    f.add(coord.data(), size_t(coord.size()) * sizeof(float2));
    const uint8_t flags[3] = {uint8_t(has_seam), uint8_t(has_chart), uint8_t(has_page)};
    f.add(flags, 3);
    f.add(seam.data(), size_t(seam.size()));
    f.add(chart.data(), size_t(chart.size()) * sizeof(uint32_t));
    f.add(page.data(), size_t(page.size()) * sizeof(uint32_t));
    return f.h;
  }
};

template <geom::CoordType C> void read_values(const topo::Complex<C> &k, std::string_view layout, LayoutValues &out)
{
  out = LayoutValues();
  const auto *coord = uv::find<"coord">(k, layout);
  const auto *seam = uv::find<"seam">(k, layout);
  const auto *chart = uv::find<"chart">(k, layout);
  const auto *page = uv::find<"page">(k, layout);
  out.has_seam = seam;
  out.has_chart = chart;
  out.has_page = page;
  k.coedges.for_each_live([&](uint32_t c) { out.coord.append(coord ? (*coord)[c] : float2(0.0f, 0.0f)); });
  if (seam) {
    k.edges.for_each_live([&](uint32_t e) { out.seam.append(uint8_t((*seam)[e])); });
  }
  k.faces.for_each_live([&](uint32_t f) {
    if (chart) {
      out.chart.append((*chart)[f]);
    }
    if (page) {
      out.page.append((*page)[f]);
    }
  });
  out.content = topo::content_hash(k);
}

/** Rows that differ, and the largest coord difference relative to the UV extent. */
struct Diff {
  uint32_t rows = 0;
  double coord_rel = 0.0;
  bool content = false;
};

void diff(const LayoutValues &a, const LayoutValues &b, Diff &d)
{
  d = Diff();
  d.content = !(a.content == b.content);
  double lo[2] = {HUGE_VAL, HUGE_VAL}, hi[2] = {-HUGE_VAL, -HUGE_VAL};
  for (const float2 &u : a.coord) {
    for (int i = 0; i < 2; i++) {
      if (std::isfinite(u[i])) {
        lo[i] = std::min(lo[i], double(u[i]));
        hi[i] = std::max(hi[i], double(u[i]));
      }
    }
  }
  const double ext = std::max({hi[0] - lo[0], hi[1] - lo[1], 0x1p-60});
  if (a.coord.size() != b.coord.size() || a.seam.size() != b.seam.size() || a.chart.size() != b.chart.size() ||
      a.page.size() != b.page.size())
  {
    d.rows = 0xFFFFFFFFu;
    return;
  }
  for (int i = 0; i < a.coord.size(); i++) {
    if (memcmp(&a.coord[i], &b.coord[i], sizeof(float2)) != 0) {
      d.rows++;
      const double dx = double(a.coord[i][0]) - double(b.coord[i][0]);
      const double dy = double(a.coord[i][1]) - double(b.coord[i][1]);
      d.coord_rel = std::max(d.coord_rel, std::sqrt(dx * dx + dy * dy) / ext);
    }
  }
  for (int i = 0; i < a.seam.size(); i++) {
    d.rows += a.seam[i] != b.seam[i];
  }
  for (int i = 0; i < a.chart.size(); i++) {
    d.rows += a.chart[i] != b.chart[i];
  }
  for (int i = 0; i < a.page.size(); i++) {
    d.rows += a.page[i] != b.page[i];
  }
}

/* ---- one run ---- */

enum class Threads : uint8_t { One, Two, N };
const char *threads_name(Threads t)
{
  return t == Threads::One ? "1" : t == Threads::Two ? "2" : "N";
}

template <typename Fn> void with_threads(Threads t, Fn &&fn)
{
  if (t == Threads::One) {
    /* ScopedBandCount is thread-local: set it inside the task */
    std::atomic<int> done{0};
    task::run([&]() {
      task::ScopedBandCount one(1);
      fn();
      done.store(1);
      done.notify_one();
    });
    done.wait(0);
    return;
  }
  task::ScopedBandCount bands(t == Threads::Two ? 2 : LITESTL_WORKERS_COUNT);
  fn();
}

struct Mode {
  const char *name;
  bool packed, automatic;
};

/** Unwraps @p o in @p C under @p t into @p out; false if it doesn't apply or
 * the unwrap refuses. The checks run on the calling thread, from the values. */
template <geom::CoordType C>
bool run_once(const uvcases::CaseOut &o, uvcases::Coord coord, const Mode &mode, Threads t, LayoutValues &out,
              uv::UnwrapCode &code)
{
  topo::Complex<C> k;
  test::UvBuildReport br;
  if (!test::build_complex(o.mesh, k, br, o.frame(coord))) {
    return false;
  }
  const std::string_view layout = o.mesh.layouts.size() ? std::string_view(o.mesh.layouts[0].name.c_str()) : "main";
  if (!uv::has_layout(k, layout)) {
    return false;
  }
  uv::UnwrapOptions opt;
  opt.layout = layout;
  if (mode.automatic) {
    opt.charting.mode = uv::ChartingMode::Auto;
  }
  if (mode.packed) {
    opt.pack.pages = uv::PageKind::Plain;
  }
  else {
    opt.pack.mode = uv::PackMode::None;
  }
  uv::UnwrapReport rep;
  with_threads(t, [&]() {
    code = uv::unwrap(k, opt, rep);
    read_values(k, layout, out);
  });
  return true;
}

bool run_once(const uvcases::CaseOut &o, uvcases::Coord coord, const Mode &mode, Threads t, LayoutValues &out,
              uv::UnwrapCode &code)
{
  switch (coord) {
    case uvcases::Coord::Double: return run_once<double>(o, coord, mode, t, out, code);
    case uvcases::Coord::Float: return run_once<float>(o, coord, mode, t, out, code);
    case uvcases::Coord::Lattice: return run_once<geom::Lattice>(o, coord, mode, t, out, code);
  }
  return false;
}

/* ---- the platform files ---- */

util::string platform_path(const char *platform)
{
  util::string p(UT_UV_DATA_DIR "/determinism/");
  p += platform;
  p += ".txt";
  return p;
}

/** key -> hash from a platform file; false if there is none. */
bool read_platform(const char *platform, util::Map<util::string, uint64_t> &out)
{
  FILE *f = fopen(platform_path(platform).c_str(), "rb");
  if (!f) {
    return false;
  }
  char line[512];
  while (fgets(line, sizeof(line), f)) {
    if (line[0] == '#') {
      continue;
    }
    char key[400];
    unsigned long long h = 0;
    if (sscanf(line, "%399s %llx", key, &h) == 2) {
      out.add_overwrite(util::string(key), uint64_t(h));
    }
  }
  fclose(f);
  return true;
}

} // namespace

int main(int argc, char **argv)
{
  topo::register_column_types();
  const ue::FamilyArgs args(argc, argv);
  bool all = args.heavy, record = false;
  for (int i = 1; i < argc; i++) {
    all |= std::string_view(argv[i]) == "--all";
    record |= std::string_view(argv[i]) == "--record";
  }
  const char *me = platform_name();
  printf("platform %s; pool workers %d; N = %d bands\n", me, task::pool_worker_count(), LITESTL_WORKERS_COUNT);

  struct Other {
    const char *name;
    util::Map<util::string, uint64_t> hashes;
    uint32_t compared = 0, differ = 0, missing = 0;
  };
  util::Vector<Other> others;
  for (const char *p : kPlatforms) {
    Other o;
    o.name = p;
    if (read_platform(p, o.hashes)) {
      others.append(std::move(o));
    }
  }

  uvcases::Sample sample = args.sample;
  const uvcases::Coord coords[] = {uvcases::Coord::Double, uvcases::Coord::Float, uvcases::Coord::Lattice};
  const Mode kNone{"none", false, false}, kPacked{"packed", true, false}, kAuto{"auto", false, true};
  uint32_t runs = 0, differ_2 = 0, differ_n = 0, refused = 0;
  double worst_rel = 0.0;
  util::Vector<util::string> lines;
  const auto t0 = std::chrono::steady_clock::now();
  for (const uvcases::CaseRun &run : uvcases::enumerate(uvcases::Sweep::Default)) {
    const std::string_view id(run.def->id);
    if (args.only ? std::string_view(args.only) != id : !all && !listed(id, kShortCases)) {
      continue;
    }
    uvcases::CaseOut o;
    if (!uvcases::generate(run, o)) {
      continue;
    }
    util::Vector<Mode> modes;
    modes.append(kNone);
    if (listed(id, kPackCases)) {
      modes.append(kPacked);
    }
    if (id == "C4") {
      modes.append(kAuto);
    }
    const util::string lab = uvcases::label(run);
    for (const uvcases::Coord coord : coords) {
      if (!(o.coords & uvcases::coord_bit(coord))) {
        continue;
      }
      for (const Mode &mode : modes) {
        if (!sample.take(run)) {
          continue;
        }
        LayoutValues v[3];
        uv::UnwrapCode code[3] = {};
        const Threads ts[3] = {Threads::One, Threads::Two, Threads::N};
        bool ok = true;
        const auto r0 = std::chrono::steady_clock::now();
        for (int i = 0; i < 3 && ok; i++) {
          ok = run_once(o, coord, mode, ts[i], v[i], code[i]);
        }
        if (!ok) {
          continue;
        }
        runs++;
        if (code[0] != uv::UnwrapCode::Ok) {
          refused++;
          printf("REFUSED %s [%s] %s: %s\n", lab.c_str(), uvcases::coord_name(coord), mode.name,
                 uv::unwrap_code_name(code[0]));
        }
        Diff d2, dn;
        diff(v[0], v[1], d2);
        diff(v[0], v[2], dn);
        const bool same2 = d2.rows == 0 && !d2.content && code[1] == code[0];
        const bool samen = dn.rows == 0 && !dn.content && code[2] == code[0];
        differ_2 += !same2;
        differ_n += !samen;
        worst_rel = std::max({worst_rel, d2.coord_rel, dn.coord_rel});
        char key[400];
        snprintf(key, sizeof(key), "%s|%s|%s", lab.c_str(), uvcases::coord_name(coord), mode.name);
        for (char *c = key; *c; c++) {
          if (*c == ' ') {
            *c = '_';
          }
        }
        const uint64_t h = v[2].hash();
        char line[512];
        snprintf(line, sizeof(line), "%s %016llx\n", key, (unsigned long long)h);
        lines.append(util::string(line));
        for (Other &x : others) {
          const uint64_t *hp = x.hashes.lookup_ptr(util::string(key));
          if (!hp) {
            x.missing++;
            continue;
          }
          x.compared++;
          if (*hp != h) {
            x.differ++;
            if (args.verbose || std::string_view(x.name) == me) {
              printf("%s %s: hash %016llx, recorded %016llx\n",
                     std::string_view(x.name) == me ? "CHANGED since the recording" : x.name, key,
                     (unsigned long long)h, (unsigned long long)*hp);
            }
          }
        }
        const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - r0).count();
        if (!same2 || !samen) {
          printf("THREADS DIFFER %s [%s] %s: 1 vs 2: %u rows (coord %.3g)%s; 1 vs N: %u rows (coord %.3g)%s\n",
                 lab.c_str(), uvcases::coord_name(coord), mode.name, d2.rows, d2.coord_rel,
                 d2.content ? ", content hash differs" : "", dn.rows, dn.coord_rel,
                 dn.content ? ", content hash differs" : "");
        }
        else if (args.verbose) {
          printf("%s [%s] %s: identical at 1, 2, N; %016llx; %.2fs\n", lab.c_str(), uvcases::coord_name(coord),
                 mode.name, (unsigned long long)h, secs);
        }
      }
    }
  }
  const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  printf("determinism: %u runs; differ from 1 thread: %u at 2, %u at N (worst coord difference %.3g of the UV "
         "extent); %u refused; %.1f s\n",
         runs, differ_2, differ_n, worst_rel, refused, secs);
  for (const Other &x : others) {
    printf("platform file %s: %u compared, %u differ, %u not in the file%s\n", x.name, x.compared, x.differ,
           x.missing, std::string_view(x.name) == me ? " (this platform: a difference is a change since the recording)" : "");
  }
  if (others.size() == 0) {
    printf("no platform files recorded\n");
  }
  if (record) {
    FILE *f = fopen(platform_path(me).c_str(), "wb");
    UT_CHECK(f != nullptr);
    if (f) {
      fprintf(f, "# UV layout hashes (test_uv_determinism --all --record), platform %s.\n"
                 "# Generated cases only. Informational: never a CI gate (W18).\n", me);
      for (const util::string &l : lines) {
        fputs(l.c_str(), f);
      }
      fclose(f);
      printf("recorded %d runs to %s\n", int(lines.size()), platform_path(me).c_str());
    }
  }
  return ut_test_end();
}
