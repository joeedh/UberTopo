/* uvlab: options, case selection, building each case and the main loop.
 * See lab.h. */

#include "lab.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "text.h"
#include "ubertopo/topo/tess_cache.h"
#include "ubertopo/uv/param/baseline.h"

namespace ubertopo::test::uvlab {

using namespace ubertopo::test::uvcases;
using uv::Metric;
using uv::debug::ViewKind;

/* ---- views ---- */

namespace {
const ViewSpec kViews[] = {
    {"checker", "Checker: the 3-D world grid seen through the map", ViewKind::Checker},
    {"flags", "Flags: each triangle's most severe flag", ViewKind::Flags},
    {"charts", "Charts, with boundaries and seams", ViewKind::Charts},
    {"overlap", "Overlap: samples covered once, twice, three or more times", ViewKind::Overlap},
    {"angle", "Angle: log2(s1/|s2|)", ViewKind::Metric, Metric::Angle},
    {"mips", "MIPS: s1/|s2| + |s2|/s1", ViewKind::Metric, Metric::Mips},
    {"angle_error", "Angle error: worst corner, radians", ViewKind::Metric, Metric::AngleError},
    {"area", "Area: log2(s1|s2|)", ViewKind::Metric, Metric::Area},
    {"log_sigma", "max |log2 s|", ViewKind::Metric, Metric::LogSigma},
    {"stretch_l2", "Stretch L2 (Sander)", ViewKind::Metric, Metric::StretchL2},
    {"stretch_linf", "Stretch Linf: 1/|s2|", ViewKind::Metric, Metric::StretchLinf},
    {"arap", "ARAP: (s1 - 1)^2 + (s2 - 1)^2", ViewKind::Metric, Metric::Arap},
    {"sym_dirichlet", "Symmetric Dirichlet", ViewKind::Metric, Metric::SymDirichlet},
};
const char *const kDefaultViews[] = {"checker", "flags", "charts", "overlap", "angle", "area", "stretch_l2"};
} // namespace

std::span<const ViewSpec> all_views()
{
  return kViews;
}

const ViewSpec *find_view(std::string_view name)
{
  for (const ViewSpec &v : kViews) {
    if (name == v.name) {
      return &v;
    }
  }
  return nullptr;
}

/* ---- options ---- */

void usage()
{
  printf("usage: ut_uvlab --out=DIR [options]\n"
         "  --cases=LIST     case ids (G1), groups (G), all (every generated case), blend (every\n"
         "                   .blend mesh of the manifest) or blend:<id>; default all\n"
         "  --methods=LIST   default reference,planar\n"
         "  --coords=LIST    double, float, lattice or all; default double\n"
         "  --sweep=S        default, heavy or all (the case points to run); default default\n"
         "  --views=LIST     default, all, or view names:");
  for (const ViewSpec &v : kViews) {
    printf(" %s", v.name);
  }
  printf("\n"
         "  --size=N         image size in pixels (32..1024); default 256\n"
         "  --blend-dir=DIR  the converted .blend meshes (default: UBERTOPO_BLEND_DIR)\n"
         "  --timing         also write timing.json (wall times; the only file that varies)\n"
         "  --quiet          no progress lines\n"
         "  --list           list the cases, methods and views, and exit\n");
}

namespace {

void split(std::string_view s, util::Vector<util::string> &out)
{
  size_t b = 0;
  for (size_t i = 0; i <= s.size(); i++) {
    if (i == s.size() || s[i] == ',') {
      if (i > b) {
        out.append(to_string(s.substr(b, i - b)));
      }
      b = i + 1;
    }
  }
}

} // namespace

bool parse_args(int argc, const char *const *argv, Options &o, util::string &err)
{
  o = Options();
  util::Vector<util::string> cases, methods, coords, views;
  bool coords_given = false;
  for (int i = 1; i < argc; i++) {
    std::string_view a(argv[i]);
    std::string_view name = a, value;
    bool has_value = false;
    if (const size_t eq = a.find('='); eq != std::string_view::npos) {
      name = a.substr(0, eq);
      value = a.substr(eq + 1);
      has_value = true;
    }
    auto need = [&]() -> bool {
      if (has_value) {
        return true;
      }
      if (i + 1 < argc) {
        value = argv[++i];
        return true;
      }
      err = "missing value for ";
      err += to_string(name);
      return false;
    };
    if (name == "--cases") {
      if (!need()) {
        return false;
      }
      split(value, cases);
    }
    else if (name == "--methods") {
      if (!need()) {
        return false;
      }
      split(value, methods);
    }
    else if (name == "--coords") {
      if (!need()) {
        return false;
      }
      split(value, coords);
      coords_given = true;
    }
    else if (name == "--views") {
      if (!need()) {
        return false;
      }
      split(value, views);
    }
    else if (name == "--sweep") {
      if (!need()) {
        return false;
      }
      if (value == "default") {
        o.sweep = Sweep::Default;
      }
      else if (value == "heavy") {
        o.sweep = Sweep::Heavy;
      }
      else if (value == "all") {
        o.sweep = Sweep::All;
      }
      else {
        err = "bad --sweep";
        return false;
      }
    }
    else if (name == "--out") {
      if (!need()) {
        return false;
      }
      o.out = to_string(value);
    }
    else if (name == "--blend-dir") {
      if (!need()) {
        return false;
      }
      o.blend_dir = to_string(value);
    }
    else if (name == "--size") {
      if (!need()) {
        return false;
      }
      o.size = atoi(util::string(to_string(value)).c_str());
      if (o.size < 32 || o.size > 1024) {
        err = "--size must be in 32..1024";
        return false;
      }
    }
    else if (name == "--timing") {
      o.timing = true;
    }
    else if (name == "--quiet") {
      o.quiet = true;
    }
    else if (name == "--list") {
      o.list = true;
    }
    else {
      err = "unknown argument ";
      err += to_string(a);
      return false;
    }
  }
  if (cases.size() == 0) {
    cases.append("all");
  }
  o.select = cases;
  if (methods.size() == 0) {
    methods.append("reference");
    methods.append("planar");
  }
  for (const util::string &m : methods) {
    const uv::Method *p = uv::find_baseline(std::string_view(m));
    if (!p) {
      err = "unknown method ";
      err += m;
      return false;
    }
    o.methods.append(p);
  }
  if (coords_given) {
    o.coords = 0;
    for (const util::string &c : coords) {
      const std::string_view s(c);
      if (s == "double") {
        o.coords |= kDouble;
      }
      else if (s == "float") {
        o.coords |= kFloat;
      }
      else if (s == "lattice") {
        o.coords |= kLattice;
      }
      else if (s == "all") {
        o.coords |= kAllCoords;
      }
      else {
        err = "unknown coordinate type ";
        err += c;
        return false;
      }
    }
  }
  if (views.size() == 0) {
    views.append("default");
  }
  for (const util::string &v : views) {
    const std::string_view s(v);
    if (s == "default") {
      for (const char *d : kDefaultViews) {
        o.views.append(find_view(d));
      }
    }
    else if (s == "all") {
      for (const ViewSpec &x : kViews) {
        o.views.append(&x);
      }
    }
    else if (const ViewSpec *x = find_view(s)) {
      o.views.append(x);
    }
    else {
      err = "unknown view ";
      err += v;
      return false;
    }
  }
  if (!o.list && o.out.size() == 0) {
    err = "--out is required";
    return false;
  }
  return true;
}

/* ---- case selection ---- */

namespace {

bool select_cases(Lab &lab, util::string &err)
{
  const Options &o = lab.opt;
  util::Vector<uint8_t> want;
  want.resize(all_cases().size());
  for (int i = 0; i < want.size(); i++) {
    want[i] = 0;
  }
  bool any_blend = false;
  util::Vector<util::string> blend_ids;
  for (const util::string &t : o.select) {
    const std::string_view s(t);
    if (s == "all") {
      for (int i = 0; i < want.size(); i++) {
        want[i] = 1;
      }
    }
    else if (s == "blend") {
      any_blend = true;
    }
    else if (s.substr(0, 6) == "blend:") {
      any_blend = true;
      blend_ids.append(to_string(s.substr(6)));
    }
    else if (const CaseDef *d = find_case(s)) {
      want[int(d - all_cases().data())] = 1;
    }
    else {
      bool group = false;
      for (uint32_t i = 0; i < uint32_t(all_cases().size()); i++) {
        if (s == group_name(all_cases()[i].group)) {
          want[int(i)] = 1;
          group = true;
        }
      }
      if (!group) {
        err = "unknown case or group ";
        err += t;
        return false;
      }
    }
  }
  for (const CaseRun &run : enumerate(o.sweep)) {
    if (!want[int(run.def - all_cases().data())]) {
      continue;
    }
    CaseInfo c;
    c.source = Source::Generated;
    c.run = run;
    c.id = to_string(run.def->id);
    c.group = to_string(group_name(run.def->group));
    c.label = label(run);
    c.title = to_string(run.def->title);
    c.status = to_string(status_name(run.def->status));
    if (run.def->status_note) {
      c.note = to_string(run.def->status_note);
    }
    char buf[64];
    snprintf(buf, sizeof(buf), "%s-p%u", run.def->id, run.point);
    c.slug = to_string(buf);
    if (run.def->seeded) {
      snprintf(buf, sizeof(buf), "-s%llu", (unsigned long long)run.seed);
      c.slug += buf;
    }
    lab.cases.append(std::move(c));
  }
  if (!any_blend) {
    return true;
  }
  lab.blend_dir = o.blend_dir.size() ? o.blend_dir : to_string(blend::blend_dir_from_env());
  if (lab.blend_dir.size() == 0) {
    lab.blend_message = "UBERTOPO_BLEND_DIR is not set (and no --blend-dir): the .blend cases are skipped";
    return true;
  }
  util::string merr;
  if (!blend::read_manifest(std::string_view(lab.blend_dir), lab.manifest, merr)) {
    lab.blend_message = merr;
    lab.blend_message += ": the .blend cases are skipped";
    return true;
  }
  for (uint32_t e = 0; e < uint32_t(lab.manifest.size()); e++) {
    const blend::ManifestEntry &m = lab.manifest[int(e)];
    bool take = blend_ids.size() == 0;
    for (const util::string &id : blend_ids) {
      take = take || std::string_view(id) == std::string_view(m.id);
    }
    if (!take) {
      continue;
    }
    CaseInfo c;
    c.source = Source::Blend;
    c.blend = e;
    c.id = m.id;
    c.group = "blend";
    c.label = m.id;
    c.title = m.file;
    c.title += " / ";
    c.title += m.mesh;
    c.status = "local";
    c.slug = "blend-";
    c.slug += slug(std::string_view(m.id));
    lab.cases.append(std::move(c));
  }
  for (const util::string &id : blend_ids) {
    bool found = false;
    for (const blend::ManifestEntry &m : lab.manifest) {
      found = found || std::string_view(id) == std::string_view(m.id);
    }
    if (!found) {
      err = "no .blend mesh ";
      err += id;
      err += " in the manifest";
      return false;
    }
  }
  return true;
}

void list_all(const Lab &lab)
{
  printf("methods:\n");
  for (const uv::Method *m : uv::baseline_methods()) {
    printf("  %-10s %s\n", m->name(), m->description());
  }
  printf("views:\n");
  for (const ViewSpec &v : kViews) {
    printf("  %-14s %s\n", v.name, v.title);
  }
  printf("cases (%s sweep):\n",
         lab.opt.sweep == Sweep::Default ? "default" : lab.opt.sweep == Sweep::Heavy ? "heavy" : "all");
  for (const CaseInfo &c : lab.cases) {
    printf("  %-24s %-6s %s\n", c.slug.c_str(), c.group.c_str(), c.label.c_str());
  }
  if (lab.blend_message.size()) {
    printf("%s\n", lab.blend_message.c_str());
  }
}

/* ---- building a case ---- */

const char *coord_slug(Coord c)
{
  return c == Coord::Double ? "double" : c == Coord::Float ? "float" : "lattice";
}

struct CaseMesh {
  UvTestMesh mesh;
  geom::TileFrame lattice_frame;
  uint8_t coords = kAllCoords;
  util::string note; /* the reader's drops */
  util::string error;
};

/* The layout's input UVs per UV vertex of @p cs, for comparing a method with
 * them (§5.2): empty if the layout has no set UV. A chart where an input UV
 * is unset, or where the coedges of a UV vertex disagree (the input's islands
 * don't follow the chart's seams), gets unset UVs, so compare_to_reference
 * skips it. */
void gather_reference(const topo::ComplexBase &k, std::string_view layout, const uv::ChartSet &cs,
                      util::Vector<litestl::math::float2> &ref)
{
  uv::UvGather g;
  if (!uv::gather_uvs(k, layout, cs, ref, &g)) {
    ref.clear();
    return;
  }
  uint32_t set = 0;
  for (const auto &u : ref) {
    set += uv::finite_uv(u);
  }
  if (set == 0) {
    ref.clear();
    return;
  }
  const auto *coord = uv::find<"coord">(k, layout);
  for (uint32_t c = 0; c < cs.chart_count(); c++) {
    bool bad = false;
    for (uint32_t u = cs.uv_off[int(c)]; u < cs.uv_off[int(c) + 1] && !bad; u++) {
      const litestl::math::float2 a = ref[int(u)];
      bad = !uv::finite_uv(a);
      for (const uint32_t ce : cs.coedges_of_uv(u)) {
        const litestl::math::float2 b = (*coord)[ce];
        bad = bad || !(a[0] == b[0] && a[1] == b[1]);
      }
    }
    if (bad) {
      for (uint32_t u = cs.uv_off[int(c)]; u < cs.uv_off[int(c) + 1]; u++) {
        ref[int(u)] = uv::unset_uv();
      }
    }
  }
}

template <geom::CoordType C> void process(Lab &lab, uint32_t ci, const CaseMesh &cm, Coord coord)
{
  const CaseInfo &info = lab.cases[int(ci)];
  const geom::TileFrame frame = coord == Coord::Lattice ? cm.lattice_frame : geom::TileFrame{};
  topo::Complex<C> k;
  UvBuildReport br;
  UvTestMesh built = cm.mesh;
  util::Vector<blend::DroppedFace> dropped;
  bool ok;
  if (info.source == Source::Blend) {
    util::Vector<uint32_t> kept_of;
    ok = blend::build_blend_complex<C>(built, k, br, dropped, kept_of, frame);
  }
  else {
    ok = build_complex<C>(built, k, br, frame);
  }
  topo::TessCache<C> tc;
  uint32_t faces = 0, tris = 0, notess = 0;
  if (ok) {
    tc.build(k);
    k.faces.for_each_live([&](uint32_t f) {
      faces++;
      if (tc.status(f) == topo::TessFaceStatus::Ok) {
        tris += uint32_t(tc.face(f).tris.size());
      }
      else {
        notess++;
      }
    });
  }
  const uint32_t nl = uint32_t(built.layouts.size());
  for (uint32_t li = 0; li < (nl ? nl : 1); li++) {
    Row row;
    row.case_index = ci;
    row.coord = coord;
    row.layout = li;
    row.layout_name = nl ? built.layouts[int(li)].name : util::string("(none)");
    row.slug = info.slug;
    row.slug += "-";
    row.slug += coord_slug(coord);
    char buf[32];
    snprintf(buf, sizeof(buf), "-L%u", li);
    row.slug += buf;
    row.positions = uint32_t(built.positions.size());
    row.polygons = uint32_t(built.polygons.size());
    row.corners = built.corner_count();
    row.faces = faces;
    row.tris = tris;
    row.notess = notess;
    row.dropped = uint32_t(dropped.size());
    row.mesh_note = cm.note;
    if (dropped.size()) {
      uint32_t n[64] = {};
      for (const blend::DroppedFace &d : dropped) {
        n[int(d.code) & 63]++;
      }
      if (row.mesh_note.size()) {
        row.mesh_note += "; ";
      }
      row.mesh_note += "the builder refused";
      for (int c = 0; c < 64; c++) {
        if (n[c]) {
          snprintf(buf, sizeof(buf), " %u ", n[c]);
          row.mesh_note += buf;
          row.mesh_note += topo::build_code_name(topo::BuildCode(c));
        }
      }
      row.mesh_note += " (dropped)";
    }
    if (!ok) {
      row.error = "the build failed";
      if (br.issues.size() && br.issues[0].code != UvMeshCode::Builder) {
        snprintf(buf, sizeof(buf), " (mesh issue %d at %u)", int(br.issues[0].code), br.issues[0].index);
        row.error += buf;
      }
      for (int i = 0; i < br.build.issues.size() && i < 4; i++) {
        if (topo::build_code_is_error(br.build.issues[i].code)) {
          snprintf(buf, sizeof(buf), "; builder: %s (key %u)", topo::build_code_name(br.build.issues[i].code),
                   br.build.issues[i].key);
          row.error += buf;
        }
      }
      lab.rows.append(std::move(row));
      continue;
    }
    if (!nl) {
      row.error = "the mesh has no layout";
      lab.rows.append(std::move(row));
      continue;
    }
    const std::string_view lname(row.layout_name);
    uv::ChartSet cs[2];
    bool have[2] = {false, false};
    util::Vector<litestl::math::float2> ref[2];
    for (const uv::Method *m : lab.opt.methods) {
      const int mode = int(m->traits().charts);
      RunResult res;
      res.method = to_string(m->name());
      if (!have[mode]) {
        uv::ChartOptions copt;
        copt.mode = m->traits().charts;
        if (uv::build_chart_set(k, lname, copt, cs[mode], {}, &tc) != uv::ChartBuildCode::Ok) {
          res.error = "build_chart_set failed";
          row.runs.append(std::move(res));
          continue;
        }
        have[mode] = true;
        gather_reference(k, lname, cs[mode], ref[mode]);
      }
      RunInput in;
      in.lab = &lab;
      in.info = &info;
      in.row = &row;
      in.k = &k;
      in.cs = &cs[mode];
      in.method = m;
      if (m->traits().charts != uv::ChartMode::Islands) {
        in.ref = std::span<const litestl::math::float2>(ref[mode].data(), ref[mode].size());
      }
      run_one(in, res);
      row.runs.append(std::move(res));
    }
    if (!lab.opt.quiet) {
      printf("%-30s %-7s %-12s", info.label.c_str(), coord_slug(coord), row.layout_name.c_str());
      for (const RunResult &r : row.runs) {
        printf("  %s: %s", r.method.c_str(), r.error.size() ? "error" : uv::method_status_name(r.status));
        if (r.counts.flipped) {
          printf(" flips %u", r.counts.flipped);
        }
        if (r.overlaps()) {
          printf(" overlaps %u", r.overlaps());
        }
      }
      printf("\n");
    }
    lab.rows.append(std::move(row));
  }
}

bool load_case(const Lab &lab, const CaseInfo &info, CaseMesh &cm)
{
  if (info.source == Source::Generated) {
    CaseOut o;
    if (!generate(info.run, o)) {
      cm.error = "generate failed";
      return false;
    }
    cm.mesh = std::move(o.mesh);
    cm.lattice_frame = o.lattice_frame;
    cm.coords = o.coords;
    if (o.note) {
      cm.note = to_string(o.note);
    }
    return true;
  }
  const blend::ManifestEntry &e = lab.manifest[int(info.blend)];
  const util::string jp = blend::join_path(std::string_view(lab.blend_dir), std::string_view(e.json));
  const util::string bp = blend::join_path(std::string_view(lab.blend_dir), std::string_view(e.buffer));
  blend::ReadReport rr;
  if (!blend::read_mesh(jp.c_str(), bp.c_str(), std::string_view(e.mesh), cm.mesh, rr)) {
    cm.error = rr.error;
    return false;
  }
  cm.coords = kAllCoords;
  char buf[256];
  if (rr.short_faces || rr.repeated_faces || rr.nonfinite_faces || rr.coincident_faces || rr.seams_loose ||
      rr.seams_dropped)
  {
    snprintf(buf, sizeof(buf),
             "the reader dropped %u faces with under 3 corners, %u with a repeated vertex, %u with a "
             "non-finite position, %u with two corners at one position, %u loose seams, %u seams of dropped faces",
             rr.short_faces, rr.repeated_faces, rr.nonfinite_faces, rr.coincident_faces, rr.seams_loose,
             rr.seams_dropped);
    cm.note = to_string(buf);
  }
  return true;
}

bool write_out(const Lab &lab, const char *name, const util::Vector<char> &text)
{
  const util::string p = blend::join_path(std::string_view(lab.opt.out), name);
  if (!json::write_file(p.c_str(), text.data(), text.size())) {
    fprintf(stderr, "uvlab: can't write %s\n", p.c_str());
    return false;
  }
  return true;
}

} // namespace

int run_lab(const Options &o)
{
  Lab lab;
  lab.opt = o;
  util::string err;
  if (!select_cases(lab, err)) {
    fprintf(stderr, "uvlab: %s\n", err.c_str());
    return 2;
  }
  if (o.list) {
    list_all(lab);
    return 0;
  }
  if (lab.blend_message.size()) {
    printf("uvlab: %s\n", lab.blend_message.c_str());
  }
  if (!make_dirs(std::string_view(o.out))) {
    fprintf(stderr, "uvlab: can't create %s\n", o.out.c_str());
    return 2;
  }
  for (uint32_t ci = 0; ci < uint32_t(lab.cases.size()); ci++) {
    CaseMesh cm;
    if (!load_case(lab, lab.cases[int(ci)], cm)) {
      Row row;
      row.case_index = ci;
      row.slug = lab.cases[int(ci)].slug;
      row.error = cm.error;
      fprintf(stderr, "uvlab: %s: %s\n", lab.cases[int(ci)].label.c_str(), cm.error.c_str());
      lab.rows.append(std::move(row));
      continue;
    }
    const uint8_t coords = cm.coords & o.coords;
    if (coords & kDouble) {
      process<double>(lab, ci, cm, Coord::Double);
    }
    if (coords & kFloat) {
      process<float>(lab, ci, cm, Coord::Float);
    }
    if (coords & kLattice) {
      process<geom::Lattice>(lab, ci, cm, Coord::Lattice);
    }
  }
  util::Vector<char> text;
  write_index_html(lab, text);
  bool ok = write_out(lab, "index.html", text);
  text.clear();
  write_summary_json(lab, text);
  ok = write_out(lab, "summary.json", text) && ok;
  if (o.timing) {
    text.clear();
    write_timing_json(lab, text);
    ok = write_out(lab, "timing.json", text) && ok;
  }
  uint32_t runs = 0, errors = 0;
  for (const Row &r : lab.rows) {
    runs += uint32_t(r.runs.size());
    errors += r.error.size() != 0;
    for (const RunResult &x : r.runs) {
      errors += x.error.size() != 0;
    }
  }
  if (!o.quiet) {
    printf("uvlab: %u rows, %u runs, %u errors; %s/index.html\n", uint32_t(lab.rows.size()), runs, errors,
           o.out.c_str());
  }
  return ok ? 0 : 1;
}

} // namespace ubertopo::test::uvlab
