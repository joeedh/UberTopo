/* The UV API and its write paths (plan 2026-12-03-uv-phase3 W17;
 * docs/plans/2026-12-08-uv-w17-api.md). For each case point (the short list,
 * or with --all the whole default sweep), in double, float and Lattice, and
 * with pack mode None, and with plain-page packing (on three of the short
 * cases, kShortPacked; with --all or --case on the short list and the table's
 * Pack cases) (C4 in Auto mode, C6 in Seams and Auto mode, the rest in Seams
 * mode):
 *  - the bulk path and the editor path, on two complexes built alike (equal
 *    hashes before), give equal content hashes and equal layout bytes;
 *  - every corner the unwrap wrote is finite, and all corners of a UV
 *    vertex hold one value;
 *  - the client's cache is untouched (same entries, same generation) and
 *    still current; the editor's cache isn't rebuilt and stays consistent;
 *  - the chart set rebuilt from the written layout (Seams mode, every face)
 *    is the result's: the seam rule (W15's note on Auto mode);
 *  - packing: each charted face's uv.L.page is its chart's page;
 *  - undo of the unwrap (its undo_steps) restores the hash, redo the
 *    unwrapped one;
 *  - pack None: the table's kUnwrap entries (Seams mode) (the pipeline's Exact entries
 *    among them) on the UVs read back from the layout.
 * Then the refusals (NoLayout, BadFace, an open transaction with columns
 * missing, a frozen complex: nothing written) and a UDIM run's tiles.
 *
 * Usage: test_uv_api [--all] [-v] [--case ID] */

#include <chrono>
#include <cstdio>
#include <cstring>
#include <string_view>

#include "support/uv_family_test.h"
#include "support/uv_mesh.h"
#include "support/uv_seam_report.h"
#include "ubertopo/topo/edit/editor.h"
#include "ubertopo/topo/freeze.h"
#include "ubertopo/topo/io.h"
#include "ubertopo/topo/regions.h"
#include "ubertopo/topo/schema.h"
#include "ubertopo/uv/api.h"
#include "ubertopo/uv/layout.h"

using namespace ubertopo;
using litestl::math::float2;
namespace uvcases = test::uvcases;
namespace expect = test::uvcases::expect;
namespace ue = test::uvexpect;
namespace util = litestl::util;

namespace {

using Q = expect::Quantity;
using K = expect::Kind;
/* as test_uv_expect_unwrap (built log, W14; accepted by the owner) */
const ue::KnownFailure kKnown[] = {
    {"T2", 1, uvcases::kFloat, K::Cut, Q::Metric, "W14's accepted known failure (8 pieces in float)"},
};

/* small meshes: about 10 s in Release (T4, C1, C3 and C4 take 15-45 s each, so they run in the long test) */
const char *const kShortCases[] = {"T1", "G2", "C2", "C5", "C6", "P1", "P7", "P8", "F4"};

/* the short list's packed runs: packing was about 90 % of the short test's
 * time with all nine (W20, P4). G2 is a plain chart, C6 a layout with a seam
 * (Seams and Auto mode), P8 a pinned chart. --all packs the whole short list. */
const char *const kShortPacked[] = {"G2", "C6", "P8"};

/* the packed run's cases besides the short list: the table's Pack cases.
 * Packing the other long cases costs minutes (D5's strips and G5 take
 * 25-100 s a pack(); built log, W17), and packing isn't what this test is
 * about. */
const char *const kPackCases[] = {"K1", "K2", "K3", "K4", "K5", "K6", "K7", "P8", "T5", "N4"};

bool pack_case(std::string_view id)
{
  for (const char *c : kPackCases) {
    if (id == c) {
      return true;
    }
  }
  return false;
}

bool short_packed(std::string_view id)
{
  for (const char *c : kShortPacked) {
    if (id == c) {
      return true;
    }
  }
  return false;
}

bool short_case(std::string_view id)
{
  for (const char *c : kShortCases) {
    if (id == c) {
      return true;
    }
  }
  return false;
}

struct Tally {
  uint32_t runs = 0, pass = 0, fail = 0, known = 0, not_measured = 0, differ = 0;
};

bool same_bits(const float2 &a, const float2 &b)
{
  return memcmp(&a, &b, sizeof(float2)) == 0;
}

/** Every layout column of @p a and @p b, byte for byte over all rows. */
bool same_layout(const topo::ComplexBase &a, const topo::ComplexBase &b, std::string_view layout)
{
  bool ok = true;
  const auto *ca = uv::find<"coord">(a, layout), *cb = uv::find<"coord">(b, layout);
  ok = ok && ca && cb && a.coedges.capacity() == b.coedges.capacity();
  for (uint32_t i = 0; ok && i < a.coedges.capacity(); i++) {
    ok = same_bits((*ca)[i], (*cb)[i]);
  }
  const auto *sa = uv::find<"seam">(a, layout), *sb = uv::find<"seam">(b, layout);
  ok = ok && !sa == !sb;
  for (uint32_t i = 0; ok && sa && i < a.edges.capacity(); i++) {
    ok = (*sa)[i] == (*sb)[i];
  }
  const auto *ha = uv::find<"chart">(a, layout), *hb = uv::find<"chart">(b, layout);
  const auto *pa = uv::find<"page">(a, layout), *pb = uv::find<"page">(b, layout);
  ok = ok && !ha == !hb && !pa == !pb;
  for (uint32_t i = 0; ok && i < a.faces.capacity(); i++) {
    ok = (!ha || (*ha)[i] == (*hb)[i]) && (!pa || (*pa)[i] == (*pb)[i]);
  }
  return ok;
}

/** The written UVs per UV vertex of @p cs, read back from the layout;
 * false if a written corner isn't finite or a UV vertex's corners differ. */
bool read_back(const topo::ComplexBase &k, std::string_view layout, const uv::ChartSet &cs, util::Vector<float2> &out)
{
  const auto *coord = uv::find<"coord">(k, layout);
  out.resize(int(cs.uv_count()));
  bool ok = coord != nullptr;
  for (uint32_t u = 0; ok && u < cs.uv_count(); u++) {
    const auto co = cs.coedges_of_uv(u);
    out[int(u)] = (*coord)[co[0]];
    for (const uint32_t c : co) {
      ok = ok && uv::finite_uv((*coord)[c]) && same_bits((*coord)[c], out[int(u)]);
    }
  }
  return ok;
}

template <geom::CoordType C>
bool build(const uvcases::CaseOut &o, uvcases::Coord coord, topo::Complex<C> &k, test::UvBuildReport &br)
{
  return test::build_complex(o.mesh, k, br, o.frame(coord));
}

template <geom::CoordType C>
bool run_point(const uvcases::CaseRun &run, uvcases::Coord coord, bool packed, bool automatic, Tally &t,
               bool verbose)
{
  const auto t_start = std::chrono::steady_clock::now();
  uvcases::CaseOut o;
  if (!uvcases::generate(run, o) || !(o.coords & uvcases::coord_bit(coord))) {
    return false;
  }
  topo::Complex<C> k1, k2;
  test::UvBuildReport br, br2;
  if (!build(o, coord, k1, br) || !build(o, coord, k2, br2)) {
    return false;
  }
  const std::string_view layout = o.mesh.layouts.size() ? std::string_view(o.mesh.layouts[0].name.c_str()) : "main";
  if (!uv::has_layout(k1, layout)) {
    return false;
  }
  const util::string lab = uvcases::label(run);
  const char *cn = uvcases::coord_name(coord);
  uv::UnwrapOptions opt;
  opt.layout = layout;
  if (automatic) {
    opt.charting.mode = uv::ChartingMode::Auto;
  }
  if (packed) {
    opt.pack.pages = uv::PageKind::Plain;
  }
  else {
    opt.pack.mode = uv::PackMode::None;
  }
  topo::Journal<C> j;
  topo::Editor<C> ed(k2, &j);
  (void)ed.tess();
  const uint32_t builds = ed.tess_builds();
  const ident::PersistentId h0 = topo::content_hash(k1);
  UT_CHECK(h0 == topo::content_hash(k2));

  topo::TessCache<C> tc;
  tc.build(k1);
  const topo::TessCache<C> tc_before = tc;
  const uint64_t gen = tc.generation();
  uv::UnwrapReport r1, r2;
  uv::UnwrapResult res1, res2;
  const uv::UnwrapCode c1 = uv::unwrap(k1, opt, r1, {}, &tc, &res1);
  const uv::UnwrapCode c2 = uv::unwrap(ed, opt, r2, {}, &res2);
  t.runs++;
  UT_CHECK(c1 == uv::UnwrapCode::Ok && c2 == uv::UnwrapCode::Ok);
  if (c1 != uv::UnwrapCode::Ok || c2 != uv::UnwrapCode::Ok) {
    printf("FAIL %s [%s] codes %s / %s (%s)\n", lab.c_str(), cn, uv::unwrap_code_name(c1), uv::unwrap_code_name(c2),
           topo::edit_code_name(r2.edit.code));
    return true;
  }
  UT_CHECK(!r1.private_cache && tc.current(k1) && tc.generation() == gen && tc.same_entries(tc_before));
  UT_CHECK(r1.nonfinite_charts == 0 && r2.nonfinite_charts == 0);
  const ident::PersistentId h1 = topo::content_hash(k1);
  const bool same = h1 == topo::content_hash(k2) && same_layout(k1, k2, layout);
  if (!same) {
    t.differ++;
    printf("DIFFER %s [%s] %s: the bulk and editor paths wrote different complexes\n", lab.c_str(), cn,
           packed ? "packed" : "pack None");
  }
  UT_CHECK(same);
  (void)ed.tess();
  UT_CHECK(ed.tess_builds() == builds);
  UT_CHECK(ed.tess_consistent());

  /* written corners finite, one value per UV vertex */
  util::Vector<float2> back;
  const uv::ChartSet &fs = res1.seam.charts;
  const bool finite = read_back(k1, layout, fs, back);
  if (!finite) {
    printf("FAIL %s [%s]: a written corner isn't finite, or a UV vertex's corners differ\n", lab.c_str(), cn);
  }
  UT_CHECK(finite);

  /* the chart set rebuilt from the layout is the result's */
  {
    uv::ChartOptions co;
    co.exclude_near_degenerate = true;
    uv::ChartSet rb;
    UT_CHECK(uv::build_chart_set(k1, layout, co, rb, {}, &tc) == uv::ChartBuildCode::Ok);
    bool eq = rb.chart_count() == fs.chart_count() && rb.chart_of_face.size() == fs.chart_of_face.size();
    for (int f = 0; eq && f < rb.chart_of_face.size(); f++) {
      eq = rb.chart_of_face[f] == fs.chart_of_face[f];
    }
    if (!eq) {
      printf("FAIL %s [%s]: rebuilding from the layout gives %u charts, the result %u\n", lab.c_str(), cn,
             rb.chart_count(), fs.chart_count());
    }
    UT_CHECK(eq);
  }

  /* pages */
  if (packed) {
    const auto *page = uv::find<"page">(k1, layout);
    UT_CHECK(page != nullptr);
    for (uint32_t c = 0; page && c < fs.chart_count(); c++) {
      const uint32_t pi = res1.pack.chart_page[int(c)];
      const uint32_t want = pi == topo::NONE ? topo::NONE : res1.pack.report.page[int(pi)].number;
      for (const uint32_t f : fs.chart_faces(c)) {
        UT_CHECK((*page)[f] == want);
      }
    }
  }

  /* undo and redo */
  {
    UT_CHECK(r2.undo_steps >= 1);
    UT_CHECK(uint32_t(r2.txns.size()) == r2.undo_steps && r1.txns.size() == 0);
    for (uint32_t i = 0; i < uint32_t(r2.txns.size()); i++) {
      UT_CHECK(i < j.undo_count() && j.txn(j.undo_count() - r2.undo_steps + i).id == r2.txns[int(i)]);
    }
    for (uint32_t i = 0; i < r2.undo_steps; i++) {
      UT_CHECK(ed.undo() == topo::EditCode::Ok);
    }
    UT_CHECK(topo::content_hash(k2) == h0);
    for (uint32_t i = 0; i < r2.undo_steps; i++) {
      UT_CHECK(ed.redo() == topo::EditCode::Ok);
    }
    UT_CHECK(topo::content_hash(k2) == h1);
  }

  /* the table's kUnwrap entries, through pack None, on the written layout */
  if (!packed && finite && !automatic) {
    util::Vector<const expect::Expect *> entries;
    ue::entries_for(run, expect::kUnwrap, entries, uvcases::coord_bit(coord));
    ue::RunReport rep;
    ue::seam_run_report(res1.seam, rep);
    ue::EvalInput in;
    in.k = &k1;
    in.cs = &fs;
    in.uv = std::span<const float2>(back.data(), back.size());
    in.report = &rep;
    in.case_out = &o;
    in.face_of = std::span<const uint32_t>(br.face_of.data(), br.face_of.size());
    ue::EvalResult er;
    ue::evaluate(in, std::span<const expect::Expect *const>(entries.data(), entries.size()), er);
    UT_CHECK(er.survive);
    for (const ue::EntryResult &x : er.entries) {
      bool known = false;
      for (const ue::KnownFailure &kf : kKnown) {
        known = known || ue::known_matches(kf, run, coord, *x.e);
      }
      switch (x.verdict) {
        case ue::Verdict::Pass: t.pass++; break;
        case ue::Verdict::NotMeasured: t.not_measured++; break;
        case ue::Verdict::Fail:
          if (known) {
            t.known++;
          }
          else {
            t.fail++;
            printf("FAIL %s [%s] %s: %s\n", lab.c_str(), cn, expect::describe(*x.e).c_str(), x.msg.c_str());
            UT_CHECK(false);
          }
          break;
      }
    }
  }
  if (verbose) {
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t_start).count();
    printf("%s [%s] %s%s %.2fs: %u charts, %u corners, seams +%u -%u, %u undo steps\n", lab.c_str(), cn,
           packed ? "packed" : "pack None", automatic ? ", auto" : "", secs, r1.charts, r1.corners_written, r1.seams_set, r1.seams_cleared,
           r2.undo_steps);
  }
  return true;
}

bool run_point(const uvcases::CaseRun &run, uvcases::Coord coord, bool packed, bool automatic, Tally &t,
               bool verbose)
{
  switch (coord) {
    case uvcases::Coord::Double: return run_point<double>(run, coord, packed, automatic, t, verbose);
    case uvcases::Coord::Float: return run_point<float>(run, coord, packed, automatic, t, verbose);
    case uvcases::Coord::Lattice: return run_point<geom::Lattice>(run, coord, packed, automatic, t, verbose);
  }
  return false;
}

/** C6's grid in double, for the refusal and UDIM tests. */
bool c6_complex(topo::Complex<double> &k)
{
  for (const uvcases::CaseRun &run : uvcases::enumerate(uvcases::Sweep::Default)) {
    if (std::string_view(run.def->id) == "C6") {
      uvcases::CaseOut o;
      test::UvBuildReport br;
      return uvcases::generate(run, o) && test::build_complex(o.mesh, k, br, o.frame(uvcases::Coord::Double));
    }
  }
  return false;
}

void test_refusals()
{
  topo::Complex<double> k;
  UT_CHECK(c6_complex(k));
  const ident::PersistentId h0 = topo::content_hash(k);
  uv::UnwrapOptions opt;
  uv::UnwrapReport rep;
  opt.layout = "nope";
  UT_CHECK(uv::unwrap(k, opt, rep) == uv::UnwrapCode::NoLayout);
  opt.layout = "main";
  const uint32_t bad[] = {0, k.faces.capacity() + 3};
  UT_CHECK(uv::unwrap(k, opt, rep, bad) == uv::UnwrapCode::BadFace && rep.bad_face == k.faces.capacity() + 3);
  UT_CHECK(topo::content_hash(k) == h0);
  {
    topo::Journal<double> j;
    topo::Editor<double> ed(k, &j);
    UT_CHECK(uv::unwrap(ed, opt, rep, bad) == uv::UnwrapCode::BadFace);
    /* chart and page are missing: inside a transaction they can't be added */
    UT_CHECK(ed.begin("outer") == topo::EditCode::Ok);
    UT_CHECK(uv::unwrap(ed, opt, rep) == uv::UnwrapCode::EditRefused &&
             rep.edit.code == topo::EditCode::OpenTransaction);
    UT_CHECK(rep.txns.size() == 0);
    UT_CHECK(ed.rollback() == topo::EditCode::Ok);
    UT_CHECK(topo::content_hash(k) == h0 && j.undo_count() == 0);
  }
  /* frozen: the editor refuses before writing; the bulk path writes and unfreezes */
  {
    topo::Complex<double> kf;
    UT_CHECK(c6_complex(kf));
    topo::RegionReport rr;
    UT_CHECK(topo::build_regions(kf, rr));
    UT_CHECK(topo::freeze(kf) == topo::FreezeResult::Ok);
    const ident::PersistentId hf = topo::content_hash(kf);
    {
      topo::Journal<double> j;
      topo::Editor<double> ed(kf, &j);
      UT_CHECK(uv::unwrap(ed, opt, rep) == uv::UnwrapCode::EditRefused && rep.edit.code == topo::EditCode::Frozen);
      UT_CHECK(topo::content_hash(kf) == hf && j.undo_count() == 0);
    }
    UT_CHECK(uv::unwrap(kf, opt, rep) == uv::UnwrapCode::Ok && !kf.frozen());
  }
  /* a stale client cache: a private one is built, the client's left alone */
  {
    topo::TessCache<double> tc; /* never built */
    UT_CHECK(uv::unwrap(k, opt, rep, {}, &tc) == uv::UnwrapCode::Ok && rep.private_cache);
    UT_CHECK(!tc.current(k));
  }
}

/** clear_unplaced: a face excluded since the last unwrap, and charts packing
 * can't place, lose their UVs; pinned corners keep theirs. */
void test_clear_unplaced()
{
  topo::Complex<double> k;
  UT_CHECK(c6_complex(k));
  uv::UnwrapOptions opt;
  opt.layout = "main";
  uv::UnwrapReport rep;
  UT_CHECK(uv::unwrap(k, opt, rep) == uv::UnwrapCode::Ok && rep.corners_cleared == 0);
  uint32_t f0 = topo::NONE;
  k.faces.for_each_live([&](uint32_t f) { f0 = f0 == topo::NONE ? f : f0; });
  auto &flags = k.faces.get<".f.flags">();
  flags.set(f0, uint8_t(flags[f0] | topo::face_flags::Aperture));
  util::Vector<uint32_t> cs;
  k.for_each_loop(topo::FaceRef(f0), [&](topo::LoopRef l) {
    k.for_each_coedge(l, [&](topo::CoedgeRef c) { cs.append(c.i); });
  });
  auto unset = [&] {
    uint32_t n = 0;
    for (const uint32_t c : cs) {
      n += uv::is_unset_uv((*uv::find<"coord">(k, "main"))[c]);
    }
    return n;
  };
  UT_CHECK(uv::unwrap(k, opt, rep) == uv::UnwrapCode::Ok && rep.corners_cleared == 0 && unset() == 0);
  opt.clear_unplaced = true;
  uv::ensure<"pin">(k, "main")->set(cs[0], 1);
  UT_CHECK(uv::unwrap(k, opt, rep) == uv::UnwrapCode::Ok);
  UT_CHECK(rep.corners_cleared == uint32_t(cs.size()) - 1 && unset() == uint32_t(cs.size()) - 1);
  uv::ensure<"pin">(k, "main")->set(cs[0], 0);
  /* no texel is left on a page: nothing can be placed */
  opt.pack.resolution = 4;
  UT_CHECK(uv::unwrap(k, opt, rep) == uv::UnwrapCode::Ok);
  UT_CHECK(rep.pack.placed == 0 && rep.charts > 0 && rep.corners_written == 0);
  k.coedges.for_each_live([&](uint32_t c) { UT_CHECK(uv::is_unset_uv((*uv::find<"coord">(k, "main"))[c])); });
}

void test_udim()
{
  topo::Complex<double> k;
  UT_CHECK(c6_complex(k));
  uv::UnwrapOptions opt;
  opt.layout = "main";
  opt.pack.first_page = 12; /* tile (2, 1): UDIM 1013 */
  uv::UnwrapReport rep;
  uv::UnwrapResult res;
  UT_CHECK(uv::unwrap(k, opt, rep, {}, nullptr, &res) == uv::UnwrapCode::Ok);
  const auto *coord = uv::find<"coord">(k, "main");
  const auto *page = uv::find<"page">(k, "main");
  UT_CHECK(coord && page);
  const uv::ChartSet &fs = res.seam.charts;
  for (uint32_t c = 0; c < fs.chart_count(); c++) {
    const uv::ChartView v = fs.chart(c);
    const uint32_t f0 = fs.chart_faces(c)[0];
    const uint32_t n = (*page)[f0];
    UT_CHECK(n != topo::NONE && n >= 12);
    for (uint32_t i = v.corner_begin; i < v.corner_end; i++) {
      const float2 p = (*coord)[fs.corner_coedge[int(i)]];
      UT_CHECK(p[0] >= float(n % 10) && p[0] <= float(n % 10 + 1) && p[1] >= float(n / 10) &&
               p[1] <= float(n / 10 + 1));
    }
  }
}

} // namespace

int main(int argc, char **argv)
{
  topo::register_column_types();
  const ue::FamilyArgs args(argc, argv);
  bool all = false;
  for (int i = 1; i < argc; i++) {
    all |= std::string_view(argv[i]) == "--all";
  }
  test_refusals();
  test_udim();
  test_clear_unplaced();
  Tally t;
  uvcases::Sample sample = args.sample;
  const uvcases::Coord coords[] = {uvcases::Coord::Double, uvcases::Coord::Float, uvcases::Coord::Lattice};
  const auto t0 = std::chrono::steady_clock::now();
  for (const uvcases::CaseRun &run : uvcases::enumerate(uvcases::Sweep::Default)) {
    if (args.only ? std::string_view(args.only) != run.def->id : !all && !short_case(run.def->id)) {
      continue;
    }
    for (const uvcases::Coord coord : coords) {
      /* C4 in Auto mode; C6 (a layout with a seam) in Seams and Auto, for the seam rule */
      const std::string_view id(run.def->id);
      for (const bool packed : {false, true}) {
        if (packed && (all || args.only ? !short_case(id) && !pack_case(id) : !short_packed(id))) {
          continue;
        }
        if (!sample.take(run)) {
          continue;
        }
        if (id != "C4") {
          run_point(run, coord, packed, false, t, args.verbose);
        }
        if (id == "C4" || id == "C6") {
          run_point(run, coord, packed, true, t, args.verbose);
        }
      }
    }
  }
  const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  printf("api: %u runs in %.1f s; bulk and editor differ on %u; kUnwrap entries %u pass, %u fail, %u known, %u not "
         "measured\n",
         t.runs, secs, t.differ, t.pass, t.fail, t.known, t.not_measured);
  return ut_test_end();
}
