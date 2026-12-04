/* uvlab's Blender comparison (plan 2026-12-02-uv-generation W7;
 * tests/uvlab/blender.h). Blender isn't needed: the tests read the stored
 * results and fake Blender's side where they must.
 *  - The import round trip: a mesh's input UVs go through the export
 *    encoding, come back as a results file (as if Blender had returned them
 *    unchanged), are imported as a layout and measured by blender-abf; the
 *    UVs equal `reference`'s on the source layout bit for bit (-0 and a
 *    subnormal included), chart for chart. The export's other sections decode
 *    to the mesh.
 *  - The stored data (tests/data/uv/blender): every case point of the
 *    default sweep is listed once, and nothing else; an "ok" case's hash and
 *    counts match the regenerated mesh, its layouts are the mesh's, its
 *    input UVs survived Blender bit for bit ("roundtrip"), and the pinned
 *    corners that kept their input UV bit for bit, counted in our corner
 *    order, are the ones the script counted in Blender's loop order; with
 *    Angle Based and Conformal every pin is kept to within an ulp. Together
 *    these check that Blender's loops are our corners in order. "n/a" agrees
 *    with the registry (or the case has holes), and "skipped" points are
 *    above the size limit.
 *  - No data: a missing directory, case or layout gives Missing, a changed
 *    mesh Stale, an n/a case NotApplicable; blender-* then refuses every
 *    chart (n/a as no input) without crashing, and uvlab runs end to end.
 *  - Blender's failures (W8b): T1, where Blender warns that it failed to
 *    solve the island, is Failed under every method with the warning as the
 *    reason; P1 kind=2 is Failed as a "zero-area island" under Angle Based
 *    and Conformal (no warning) and with the warning under Minimum Stretch;
 *    solved runs stay Ok. */

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string_view>

#include "gen/uv_cases/registry.h"
#include "support/json.h"
#include "ubertopo/topo/tess_cache.h"
#include "ubertopo/uv/chart/chart_set.h"
#include "ubertopo/uv/param/baseline.h"
#include "ut_test.h"
#include "uvlab/blender.h"
#include "uvlab/lab.h"
#include "uvlab/text.h"

using namespace ubertopo;
using namespace ubertopo::test;
using namespace ubertopo::test::uvlab;
namespace util = litestl::util;
using litestl::math::float2;
using C = double;

namespace {

std::string_view sv(const util::string &s)
{
  return std::string_view(s);
}

bool same_bits(float2 a, float2 b)
{
  return memcmp(&a, &b, sizeof(float2)) == 0;
}

util::string case_slug(const uvcases::CaseRun &run)
{
  char buf[64];
  snprintf(buf, sizeof(buf), "%s-p%u", run.def->id, run.point);
  util::string s = to_string(buf);
  if (run.def->seeded) {
    snprintf(buf, sizeof(buf), "-s%llu", (unsigned long long)run.seed);
    s += buf;
  }
  return s;
}

bool generated(std::string_view id, uint32_t point, uint64_t seed, uvcases::CaseOut &out)
{
  const uvcases::CaseDef *d = uvcases::find_case(id);
  return d && uvcases::generate({d, point, seed}, out);
}

/* a 2-triangle square whose UVs hold -0 and a subnormal */
UvTestMesh small_mesh()
{
  UvTestMesh m;
  for (int i = 0; i < 4; i++) {
    m.vertex(double(i == 1 || i == 2), double(i >= 2), 0.0);
  }
  m.polygon({{0, 1, 2}});
  m.polygon({{0, 2, 3}});
  UvTestLayout &l = m.layout("main");
  const float2 per_vert[4] = {float2(-0.0f, 0.0f), float2(1.0f, std::numeric_limits<float>::denorm_min()),
                              float2(1.0f, 1.0f), float2(0.0f, 1.0f)};
  for (uint32_t c = 0; c < m.corner_count(); c++) {
    l.uv[int(c)] = per_vert[m.corner_vert[int(c)]];
  }
  l.pin.resize(int(m.corner_count()));
  for (int c = 0; c < l.pin.size(); c++) {
    l.pin[c] = c == 0;
  }
  l.seams.append({0, 2});
  return m;
}

template <typename T> T read_at(const util::Vector<uint8_t> &b, uint64_t off)
{
  T v;
  memcpy(&v, b.data() + off, sizeof(T));
  return v;
}

/* Writes a results directory @p dir for @p m (case @p key), as if Blender's
 * methods had all returned the input UVs of every layout as they read them
 * from the export. */
bool fake_results(const char *dir, std::string_view key, const UvTestMesh &m)
{
  if (!make_dirs(dir)) {
    return false;
  }
  ExportedMesh em;
  if (!encode_export(m, em)) {
    return false;
  }
  util::Vector<uint8_t> bin;
  util::Vector<char> text;
  json::Writer w(text);
  w.begin_object();
  w.field_str("format", "ubertopo-uv-blender-1");
  w.key("blender");
  w.begin_object();
  w.field_str("version", "fake");
  w.field_str("hash", "0");
  w.end_object();
  w.key("cases");
  w.begin_array();
  w.begin_object();
  w.field_str("key", key);
  w.field_str("status", "ok");
  util::string file = to_string(key);
  file += ".bin";
  w.field_str("file", sv(file));
  char hash[17];
  snprintf(hash, sizeof(hash), "%016llx", (unsigned long long)uvcases::mesh_hash(m));
  w.field_str("hash", hash);
  w.field_int("polygons", int64_t(m.polygons.size()));
  w.field_int("corners", int64_t(m.corner_count()));
  w.key("layouts");
  w.begin_array();
  const uint32_t n = m.corner_count();
  for (int li = 0; li < m.layouts.size(); li++) {
    w.begin_object();
    w.field_str("name", sv(m.layouts[li].name));
    w.field_str("roundtrip", "exact");
    w.key("methods");
    w.begin_object();
    for (int k = 0; k < kBlenderKinds; k++) {
      w.key(blender_kind_key(BlenderKind(k)));
      w.begin_object();
      w.field_str("status", "ok");
      w.field_int("offset", int64_t(bin.size()));
      w.end_object();
      const uint64_t at = uint64_t(bin.size());
      bin.resize(int(at + uint64_t(n) * 8));
      memcpy(bin.data() + at, em.bin.data() + em.layouts[li].uv, size_t(n) * 8);
    }
    w.end_object();
    w.end_object();
  }
  w.end_array();
  w.end_object();
  w.end_array();
  w.end_object();
  w.finish();
  const util::string mp = blend::join_path(dir, "manifest.json");
  const util::string bp = blend::join_path(dir, sv(file));
  return json::write_file(mp.c_str(), text.data(), size_t(text.size())) &&
         json::write_file(bp.c_str(), bin.data(), size_t(bin.size()));
}

/* the export's sections decode to the mesh */
void check_export_sections(const UvTestMesh &m)
{
  ExportedMesh em;
  UT_CHECK(encode_export(m, em));
  for (int i = 0; i < m.positions.size(); i++) {
    for (int a = 0; a < 3; a++) {
      UT_CHECK(read_at<double>(em.bin, em.positions + uint64_t(i * 3 + a) * 8) == m.positions[i][a]);
    }
  }
  for (int p = 0; p < m.polygons.size(); p++) {
    UT_CHECK(read_at<uint32_t>(em.bin, em.loop_start + uint64_t(p) * 4) ==
             m.loop_start[int(m.polygons[p].first_loop)]);
  }
  UT_CHECK(read_at<uint32_t>(em.bin, em.loop_start + uint64_t(m.polygons.size()) * 4) == m.corner_count());
  for (uint32_t c = 0; c < m.corner_count(); c++) {
    UT_CHECK(read_at<uint32_t>(em.bin, em.corner_vert + uint64_t(c) * 4) == m.corner_vert[int(c)]);
  }
  for (int li = 0; li < m.layouts.size(); li++) {
    const UvTestLayout &l = m.layouts[li];
    for (uint32_t c = 0; c < m.corner_count(); c++) {
      const float2 v = l.uv.size() ? l.uv[int(c)] : uv::unset_uv();
      UT_CHECK(same_bits(read_at<float2>(em.bin, em.layouts[li].uv + uint64_t(c) * 8), v));
      const bool pinned = l.pin.size() && l.pin[int(c)] && uv::finite_uv(v);
      UT_CHECK(em.bin[int(em.layouts[li].pin + c)] == (pinned ? 1 : 0));
    }
    UT_CHECK(em.layouts[li].seams == uint32_t(l.seams.size()));
    for (int s = 0; s < l.seams.size(); s++) {
      UT_CHECK(read_at<uint32_t>(em.bin, em.layouts[li].seam + uint64_t(s) * 8) == l.seams[s][0]);
      UT_CHECK(read_at<uint32_t>(em.bin, em.layouts[li].seam + uint64_t(s) * 8 + 4) == l.seams[s][1]);
    }
  }
}

/* The round trip on @p m, layout 0: import the faked results and compare
 * blender-abf with reference. */
void round_trip(const char *name, const UvTestMesh &m)
{
  check_export_sections(m);
  util::string dir = "uvlab_blender_rt_";
  dir += name;
  UT_CHECK(fake_results(dir.c_str(), name, m));
  BlenderStore store;
  UT_CHECK(read_store(sv(dir), store));
  UvTestMesh mesh = m;
  const BlenderKind kinds[] = {BlenderKind::Abf};
  util::Vector<ImportCode> codes;
  util::string note;
  add_imported_layouts(mesh, uint32_t(m.layouts.size()), &store, name, kinds, codes, note);
  UT_CHECK(codes.size() == m.layouts.size());
  UT_CHECK(codes.size() > 0 && codes[0] == ImportCode::Ok);
  UT_CHECK(mesh.layouts.size() == 2 * m.layouts.size());

  topo::Complex<C> k;
  UvBuildReport rep;
  if (!build_complex<C>(mesh, k, rep)) {
    UT_CHECK(!"build_complex");
    return;
  }
  topo::TessCache<C> tc;
  tc.build(k);
  const std::string_view src(m.layouts[0].name);
  const util::string imp = imported_layout_name(src, BlenderKind::Abf);
  uv::ChartOptions opt;
  opt.mode = uv::ChartMode::Islands;
  uv::ChartSet cs_ref, cs_imp;
  UT_CHECK(uv::build_chart_set(k, src, opt, cs_ref, {}, &tc) == uv::ChartBuildCode::Ok);
  UT_CHECK(uv::build_chart_set(k, sv(imp), opt, cs_imp, {}, &tc) == uv::ChartBuildCode::Ok);
  UT_CHECK(cs_ref.chart_count() == cs_imp.chart_count());
  UT_CHECK(cs_ref.uv_count() == cs_imp.uv_count());

  uv::MethodOutput ref, got;
  uv::MethodInput in;
  in.k = &k;
  in.layout = src;
  in.cs = &cs_ref;
  uv::run_method(*uv::find_baseline("reference"), in, ref);
  const BlenderMethod abf(BlenderKind::Abf, ImportCode::Ok);
  in.layout = sv(imp);
  in.cs = &cs_imp;
  uv::run_method(abf, in, got);
  UT_CHECK(got.status == ref.status);
  UT_CHECK(got.uv.size() == ref.uv.size());
  uint32_t differ = 0;
  for (int u = 0; u < got.uv.size() && u < ref.uv.size(); u++) {
    differ += !same_bits(got.uv[u], ref.uv[u]);
  }
  UT_CHECK(differ == 0);
  /* the imported layout carries the source's pins and seams */
  uint32_t pins_ref = 0, pins_imp = 0;
  for (uint32_t c = 0; c < cs_ref.chart_count(); c++) {
    pins_ref += cs_ref.info[int(c)].pins_hard;
  }
  for (uint32_t c = 0; c < cs_imp.chart_count(); c++) {
    pins_imp += cs_imp.info[int(c)].pins_hard;
  }
  UT_CHECK(pins_ref == pins_imp);
  printf("round trip %s: %u charts, %u UV vertices, %u differ\n", name, cs_imp.chart_count(), cs_imp.uv_count(),
         differ);
}

void test_round_trip()
{
  round_trip("small", small_mesh());
  const struct {
    const char *name, *id;
    uint32_t point;
  } cases[] = {{"P1", "P1", 0}, {"P2", "P2", 0}, {"P4", "P4", 0}, {"S5", "S5", 1}, {"P6", "P6", 1}};
  for (const auto &c : cases) {
    uvcases::CaseOut o;
    UT_CHECK(generated(c.id, c.point, 0, o));
    round_trip(c.name, o.mesh);
  }
}

/* ---- the stored data ---- */

void test_stored()
{
  BlenderStore store;
  if (!read_store(UT_UV_BLENDER_DATA_DIR, store)) {
    fprintf(stderr, "%s\n", store.error.c_str());
    UT_CHECK(!"read_store");
    return;
  }
  UT_CHECK(store.version.size() > 0);
  const auto runs = uvcases::enumerate(uvcases::Sweep::Default);
  UT_CHECK(store.cases.size() == runs.size());
  util::Vector<uint8_t> seen;
  seen.resize(store.cases.size());
  for (int i = 0; i < seen.size(); i++) {
    seen[i] = 0;
  }
  uint32_t ok = 0, na = 0, skipped = 0, pinned_checked = 0;
  for (const uvcases::CaseRun &run : runs) {
    const util::string key = case_slug(run);
    const StoredCase *sc = store.find(sv(key));
    UT_CHECK(sc);
    if (!sc) {
      continue;
    }
    seen[int(sc - store.cases.data())]++;
    uvcases::CaseOut o;
    UT_CHECK(uvcases::generate(run, o));
    UT_CHECK(sc->hash == uvcases::mesh_hash(o.mesh));
    UT_CHECK(sc->corners == o.mesh.corner_count());
    UT_CHECK(sc->polygons == uint32_t(o.mesh.polygons.size()));
    const std::string_view st(sc->status);
    if (st == "n/a") {
      bool holes = false;
      for (const UvTestPolygon &p : o.mesh.polygons) {
        holes = holes || p.loop_count != 1;
      }
      UT_CHECK(o.blender == uvcases::Blender::NotApplicable || holes || o.mesh.layouts.size() == 0);
      na++;
      continue;
    }
    if (st == "skipped") {
      UT_CHECK(uint64_t(o.mesh.corner_count()) * o.mesh.layouts.size() > kStoredCornerLimit);
      skipped++;
      continue;
    }
    UT_CHECK(st == "ok");
    UT_CHECK(o.blender == uvcases::Blender::Applies);
    ok++;
    UT_CHECK(sc->layouts.size() == o.mesh.layouts.size());
    for (int li = 0; li < sc->layouts.size() && li < o.mesh.layouts.size(); li++) {
      const StoredLayout &sl = sc->layouts[li];
      const UvTestLayout &ml = o.mesh.layouts[li];
      UT_CHECK(sv(sl.name) == sv(ml.name));
      UT_CHECK(sv(sl.roundtrip) == "exact");
      for (int k = 0; k < kBlenderKinds; k++) {
        util::Vector<float2> uv;
        util::string detail;
        const ImportCode c = load_imported(&store, sv(key), o.mesh, uint32_t(li), BlenderKind(k), uv, detail);
        UT_CHECK(c == ImportCode::Ok);
        if (c != ImportCode::Ok) {
          fprintf(stderr, "%s L%d %s: %s\n", key.c_str(), li, blender_kind_key(BlenderKind(k)), detail.c_str());
          continue;
        }
        /* The pinned corners (with a target), counted in our corner order:
         * how many kept their input UV bit for bit must be what the script
         * counted in Blender's loop order. Angle Based and Conformal keep
         * every pin to within an ulp (Blender translates an island with a
         * single pin, which can round); Minimum Stretch may move pins
         * (docs/debugging.md), so only the count is compared for it. */
        uint32_t pins = 0, kept = 0, near = 0;
        for (uint32_t cn = 0; cn < o.mesh.corner_count(); cn++) {
          if (ml.pin.size() && ml.pin[int(cn)] && ml.uv.size() && uv::finite_uv(ml.uv[int(cn)])) {
            const float2 a = uv[int(cn)], t = ml.uv[int(cn)];
            pins++;
            kept += same_bits(a, t);
            near += std::fabs(a[0] - t[0]) <= 1e-6f && std::fabs(a[1] - t[1]) <= 1e-6f;
          }
        }
        UT_CHECK(pins == sl.run[k].pins);
        UT_CHECK(kept == sl.run[k].pins_kept);
        if (BlenderKind(k) != BlenderKind::MinStretch) {
          UT_CHECK(near == pins);
          if (near != pins) {
            fprintf(stderr, "%s L%d %s: %u of %u pins kept\n", key.c_str(), li, blender_kind_key(BlenderKind(k)),
                    near, pins);
          }
        }
        pinned_checked += pins;
      }
    }
  }
  for (int i = 0; i < seen.size(); i++) {
    UT_CHECK(seen[i] == 1);
  }
  UT_CHECK(ok > 100);
  UT_CHECK(pinned_checked > 0);
  printf("stored (Blender %s): %u ok, %u n/a, %u skipped; %u pinned corners checked\n", store.version.c_str(), ok,
         na, skipped, pinned_checked);
}

/* ---- no data ---- */

void test_no_data()
{
  uvcases::CaseOut o;
  UT_CHECK(generated("S1", 0, 1, o));
  util::Vector<float2> uv;
  util::string detail;
  UT_CHECK(load_imported(nullptr, "S1-p0-s1", o.mesh, 0, BlenderKind::Abf, uv, detail) == ImportCode::Missing);
  BlenderStore none;
  UT_CHECK(!read_store("uvlab_blender_no_such_dir", none));
  UT_CHECK(load_imported(&none, "S1-p0-s1", o.mesh, 0, BlenderKind::Abf, uv, detail) == ImportCode::Missing);

  BlenderStore store;
  UT_CHECK(read_store(UT_UV_BLENDER_DATA_DIR, store));
  UT_CHECK(load_imported(&store, "S1-no-such-key", o.mesh, 0, BlenderKind::Abf, uv, detail) == ImportCode::Missing);
  UT_CHECK(load_imported(&store, "S1-p0-s1", o.mesh, 0, BlenderKind::Abf, uv, detail) == ImportCode::Ok);
  UT_CHECK(uv.size() == int(o.mesh.corner_count()));
  UvTestMesh moved = o.mesh;
  moved.positions[0][0] += 1.0;
  UT_CHECK(load_imported(&store, "S1-p0-s1", moved, 0, BlenderKind::Abf, uv, detail) == ImportCode::Stale);
  UvTestMesh renamed = o.mesh;
  renamed.layouts[0].name = "other";
  /* a renamed layout changes the hash too: stale before missing */
  UT_CHECK(load_imported(&store, "S1-p0-s1", renamed, 0, BlenderKind::Abf, uv, detail) == ImportCode::Stale);
  uvcases::CaseOut g3;
  UT_CHECK(generated("G3", 0, 0, g3));
  UT_CHECK(load_imported(&store, "G3-p0", g3.mesh, 0, BlenderKind::Abf, uv, detail) == ImportCode::NotApplicable);

  /* blender-* without data refuses every chart, without crashing */
  topo::Complex<C> k;
  UvBuildReport rep;
  UT_CHECK(build_complex<C>(o.mesh, k, rep));
  topo::TessCache<C> tc;
  tc.build(k);
  uv::ChartSet cs;
  uv::ChartOptions opt;
  UT_CHECK(uv::build_chart_set(k, sv(o.mesh.layouts[0].name), opt, cs, {}, &tc) == uv::ChartBuildCode::Ok);
  for (const ImportCode code : {ImportCode::Missing, ImportCode::NotApplicable, ImportCode::Failed, ImportCode::Stale,
                                ImportCode::Skipped})
  {
    const BlenderMethod m(BlenderKind::Conformal, code);
    uv::MethodInput in;
    in.k = &k;
    in.layout = sv(o.mesh.layouts[0].name);
    in.cs = &cs;
    uv::MethodOutput out;
    uv::run_method(m, in, out);
    UT_CHECK(out.status == uv::MethodStatus::Refused);
    UT_CHECK(out.reason && strcmp(out.reason, import_reason(code)) == 0);
    UT_CHECK(out.charts_refused == cs.chart_count());
    UT_CHECK(out.no_input == (code == ImportCode::NotApplicable || code == ImportCode::Skipped));
  }
  UT_CHECK(strcmp(import_reason(ImportCode::Missing), "no Blender data") == 0);
  /* Ok, but the imported layout isn't there: refused as missing */
  {
    const BlenderMethod m(BlenderKind::Abf, ImportCode::Ok);
    uv::MethodInput in;
    in.k = &k;
    in.layout = "main@blender-abf";
    in.cs = &cs;
    uv::MethodOutput out;
    uv::run_method(m, in, out);
    UT_CHECK(out.status == uv::MethodStatus::Refused);
  }

  /* uvlab end to end: stored data, n/a and a missing directory */
  for (const char *data : {UT_UV_BLENDER_DATA_DIR, "uvlab_blender_no_such_dir"}) {
    util::string d = "--blender-data=";
    d += data;
    const char *argv[] = {"x",        "--out=uvlab_blender_lab", "--cases=S1,G3,P2",
                          "--quiet",  "--views=checker",         "--methods=reference,blender-abf,blender-minstretch",
                          d.c_str()};
    Options opt;
    util::string err;
    UT_CHECK(parse_args(int(sizeof(argv) / sizeof(argv[0])), argv, opt, err));
    UT_CHECK(run_lab(opt) == 0);
  }
}

/* ---- Blender's failures (plan §15 item 1, W8b) ---- */

/* blender-<kind> on the stored data of a generated case point, as uvlab runs
 * it: the imported layout, per island, with the failed warning. False if the
 * run couldn't be set up. */
bool run_stored(const BlenderStore &store, std::string_view id, uint32_t point, uint64_t seed, BlenderKind kind,
                uv::MethodOutput &out, uint32_t &charts)
{
  uvcases::CaseOut o;
  if (!generated(id, point, seed, o) || o.mesh.layouts.size() == 0) {
    return false;
  }
  const util::string key = case_slug({uvcases::find_case(id), point, seed});
  UvTestMesh mesh = o.mesh;
  const BlenderKind kinds[] = {kind};
  util::Vector<ImportCode> codes;
  util::string note;
  add_imported_layouts(mesh, 1, &store, sv(key), kinds, codes, note);
  if (codes.size() != 1 || codes[0] != ImportCode::Ok) {
    return false;
  }
  topo::Complex<C> k;
  UvBuildReport rep;
  if (!build_complex<C>(mesh, k, rep)) {
    return false;
  }
  topo::TessCache<C> tc;
  tc.build(k);
  const std::string_view src(o.mesh.layouts[0].name);
  const util::string imp = imported_layout_name(src, kind);
  uv::ChartOptions opt;
  opt.mode = uv::ChartMode::Islands;
  uv::ChartSet cs;
  if (uv::build_chart_set(k, sv(imp), opt, cs, {}, &tc) != uv::ChartBuildCode::Ok) {
    return false;
  }
  const BlenderMethod m(kind, ImportCode::Ok, failed_warning(&store, sv(key), src, kind));
  uv::MethodInput in;
  in.k = &k;
  in.layout = sv(imp);
  in.cs = &cs;
  uv::run_method(m, in, out);
  charts = cs.chart_count();
  return true;
}

void test_failed()
{
  UT_CHECK(blender_failed_to_solve("Warning: Unwrap failed to solve 1 of 1 island(s), edge seams may need to be added"));
  UT_CHECK(!blender_failed_to_solve(""));
  UT_CHECK(!blender_failed_to_solve("Warning: something else"));
  BlenderStore store;
  if (!read_store(UT_UV_BLENDER_DATA_DIR, store)) {
    UT_CHECK(!"read_store");
    return;
  }
  /* each case point: Blender's three methods and the reason each must fail
   * with (null: the run is Ok) */
  const char *const kWarned = "failed to solve";
  const struct {
    const char *id;
    uint32_t point;
    const char *reason[kBlenderKinds]; /* abf, conformal, minstretch */
  } cases[] = {
      /* T1, a closed sphere without seams: Blender warns for every method */
      {"T1", 0, {kWarned, kWarned, kWarned}},
      /* P1 kind=2: Minimum Stretch warns; Angle Based and Conformal keep
       * both pins, warn nothing and collapse the island to a point */
      {"P1", 2, {kZeroAreaIsland, kZeroAreaIsland, kWarned}},
      /* solved: nothing fails */
      {"P1", 0, {nullptr, nullptr, nullptr}},
      {"S1", 0, {nullptr, nullptr, nullptr}},
  };
  for (const auto &c : cases) {
    const uvcases::CaseDef *d = uvcases::find_case(c.id);
    const uint64_t seed = d && d->seeded ? 1 : 0;
    for (int ki = 0; ki < kBlenderKinds; ki++) {
      const BlenderKind kind = BlenderKind(ki);
      uv::MethodOutput out;
      uint32_t charts = 0;
      const bool ran = run_stored(store, c.id, c.point, seed, kind, out, charts);
      UT_CHECK(ran);
      if (!ran) {
        continue;
      }
      const char *want = c.reason[ki];
      bool good;
      if (!want) {
        good = out.status == uv::MethodStatus::Ok && out.charts_failed == 0;
      }
      else if (want == kWarned) {
        /* every chart fails, with the stored warning itself as the reason */
        good = out.status == uv::MethodStatus::Failed && out.charts_failed == charts && out.reason &&
               blender_failed_to_solve(out.reason) && strncmp(out.reason, "Warning: Unwrap", 15) == 0;
      }
      else {
        good = out.status == uv::MethodStatus::Failed && out.charts_failed > 0 && out.reason &&
               strcmp(out.reason, want) == 0;
      }
      UT_CHECK(good);
      printf("failed: %s-p%u %s: %s, %u of %u charts failed (%s)\n", c.id, c.point, blender_kind_key(kind),
             uv::method_status_name(out.status), out.charts_failed, charts, out.reason ? out.reason : "-");
    }
  }
  /* the warning is looked up per case, layout and method */
  UT_CHECK(failed_warning(&store, "T1-p0", "main", BlenderKind::Abf) != nullptr);
  UT_CHECK(failed_warning(&store, "P1-p2", "main", BlenderKind::Abf) == nullptr);
  UT_CHECK(failed_warning(&store, "P1-p2", "main", BlenderKind::MinStretch) != nullptr);
  UT_CHECK(failed_warning(&store, "no-such-key", "main", BlenderKind::Abf) == nullptr);
  UT_CHECK(failed_warning(nullptr, "T1-p0", "main", BlenderKind::Abf) == nullptr);
}

} // namespace

int main()
{
  test_round_trip();
  test_stored();
  test_no_data();
  test_failed();
  return ut_test_end();
}
