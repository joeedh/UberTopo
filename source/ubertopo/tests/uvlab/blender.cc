/* uvlab's Blender comparison: the methods, the stored results and the
 * export (blender.h). */

#include "blender.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "gen/uv_cases/registry.h"
#include "lab.h"
#include "text.h"
#include "ubertopo/uv/metrics/metrics.h"
#include "ubertopo/uv/metrics/tri_metrics.h"

namespace ubertopo::test::uvlab {

using litestl::math::float2;

/* ---- the methods ---- */

const char *blender_kind_key(BlenderKind k)
{
  switch (k) {
    case BlenderKind::Abf: return "abf";
    case BlenderKind::Conformal: return "conformal";
    case BlenderKind::MinStretch: return "minstretch";
  }
  return "?";
}

const char *import_reason(ImportCode c)
{
  switch (c) {
    case ImportCode::Ok: return nullptr;
    case ImportCode::Missing: return "no Blender data";
    case ImportCode::NotApplicable: return "Blender n/a for this case (P4)";
    case ImportCode::Skipped: return "no Blender data: the case point is too large to store";
    case ImportCode::Failed: return "Blender failed on this case";
    case ImportCode::Stale: return "stale Blender data: the mesh changed since it was stored";
  }
  return "?";
}

const char *BlenderMethod::name() const
{
  switch (kind_) {
    case BlenderKind::Abf: return "blender-abf";
    case BlenderKind::Conformal: return "blender-conformal";
    case BlenderKind::MinStretch: return "blender-minstretch";
  }
  return "?";
}

const char *BlenderMethod::description() const
{
  switch (kind_) {
    case BlenderKind::Abf: return "Blender's Angle Based unwrap (stored), measured per island";
    case BlenderKind::Conformal: return "Blender's Conformal unwrap (stored), measured per island";
    case BlenderKind::MinStretch: return "Blender's Minimum Stretch unwrap (stored), measured per island";
  }
  return "?";
}

bool blender_failed_to_solve(std::string_view warnings)
{
  return warnings.find("failed to solve") != std::string_view::npos;
}

namespace {

/* A, the sum of |A_uv| over the chart's judge triangles, is 0: every one is
 * collinear in float (uv_area2 is 0 only then). A chart without judge
 * triangles has nothing to judge, so it isn't. */
bool zero_area_chart(const uv::ChartSet &cs, uint32_t c, std::span<const float2> uv)
{
  const uv::ChartView ch = cs.chart(c);
  if (ch.judge_begin == ch.judge_end) {
    return false;
  }
  for (uint32_t t = ch.judge_begin; t < ch.judge_end; t++) {
    const std::array<uint32_t, 3> &v = cs.judge.verts[int(t)];
    if (uv::uv_area2(uv[v[0]], uv[v[1]], uv[v[2]]) != 0.0) {
      return false;
    }
  }
  return true;
}

} // namespace

void BlenderMethod::run(const uv::MethodInput &in, uv::MethodOutput &out) const
{
  const uv::ChartSet &cs = *in.cs;
  auto refuse_all = [&](const char *why) {
    out.reason = why;
    for (int c = 0; c < out.chart.size(); c++) {
      out.chart[c] = {uv::MethodStatus::Refused, why};
    }
  };
  if (code_ != ImportCode::Ok) {
    out.no_input = code_ == ImportCode::NotApplicable || code_ == ImportCode::Skipped;
    refuse_all(import_reason(code_));
    return;
  }
  util::Vector<float2> uv;
  if (!uv::gather_uvs(*in.k, in.layout, cs, uv)) {
    refuse_all(import_reason(ImportCode::Missing));
    return;
  }
  for (int u = 0; u < uv.size(); u++) {
    out.uv[u] = uv[u];
  }
  for (uint32_t c = 0; c < cs.chart_count(); c++) {
    for (uint32_t u = cs.uv_off[int(c)]; u < cs.uv_off[int(c) + 1]; u++) {
      if (!uv::finite_uv(out.uv[int(u)])) {
        out.chart[int(c)] = {uv::MethodStatus::Refused, "Blender left UVs unset or not finite"};
        break;
      }
    }
  }
  /* Blender's failures (see the header comment) */
  const std::span<const float2> uvs(out.uv.data(), size_t(out.uv.size()));
  for (uint32_t c = 0; c < cs.chart_count(); c++) {
    uv::ChartOutcome &o = out.chart[int(c)];
    if (o.status != uv::MethodStatus::Ok) {
      continue;
    }
    if (failed_) {
      o = {uv::MethodStatus::Failed, failed_};
    }
    else if (zero_area_chart(cs, c, uvs)) {
      o = {uv::MethodStatus::Failed, kZeroAreaIsland};
    }
  }
}

namespace {
const BlenderMethod kAbf(BlenderKind::Abf);
const BlenderMethod kConformal(BlenderKind::Conformal);
const BlenderMethod kMinStretch(BlenderKind::MinStretch);
const BlenderMethod *const kBlenderMethods[] = {&kAbf, &kConformal, &kMinStretch};
} // namespace

std::span<const BlenderMethod *const> blender_methods()
{
  return kBlenderMethods;
}

const BlenderMethod *find_blender_method(std::string_view name)
{
  for (const BlenderMethod *m : kBlenderMethods) {
    if (name == m->name()) {
      return m;
    }
  }
  return nullptr;
}

const BlenderMethod *as_blender_method(const uv::Method *m)
{
  for (const BlenderMethod *b : kBlenderMethods) {
    if (m == b) {
      return b;
    }
  }
  return nullptr;
}

util::string imported_layout_name(std::string_view layout, BlenderKind k)
{
  util::string s = to_string(layout);
  s += "@blender-";
  s += blender_kind_key(k);
  return s;
}

/* ---- the stored results ---- */

namespace {

bool parse_hash(std::string_view s, uint64_t &out)
{
  if (s.size() != 16) {
    return false;
  }
  uint64_t h = 0;
  for (const char c : s) {
    int d;
    if (c >= '0' && c <= '9') {
      d = c - '0';
    }
    else if (c >= 'a' && c <= 'f') {
      d = c - 'a' + 10;
    }
    else {
      return false;
    }
    h = (h << 4) | uint64_t(d);
  }
  out = h;
  return true;
}

void format_hash(uint64_t h, char buf[17])
{
  snprintf(buf, 17, "%016llx", (unsigned long long)h);
}

} // namespace

const StoredCase *BlenderStore::find(std::string_view key) const
{
  for (const StoredCase &c : cases) {
    if (std::string_view(c.key) == key) {
      return &c;
    }
  }
  return nullptr;
}

const StoredRun *BlenderStore::find_run(std::string_view key, std::string_view layout, BlenderKind k) const
{
  const StoredCase *c = find(key);
  if (!c) {
    return nullptr;
  }
  for (const StoredLayout &l : c->layouts) {
    if (std::string_view(l.name) == layout) {
      return &l.run[int(k)];
    }
  }
  return nullptr;
}

const char *failed_warning(const BlenderStore *s, std::string_view key, std::string_view layout, BlenderKind k)
{
  const StoredRun *r = s ? s->find_run(key, layout, k) : nullptr;
  return r && r->ok && blender_failed_to_solve(std::string_view(r->warnings)) ? r->warnings.c_str() : nullptr;
}

bool read_store(std::string_view dir, BlenderStore &s)
{
  s = BlenderStore();
  s.dir = to_string(dir);
  const util::string path = blend::join_path(dir, "manifest.json");
  util::Vector<char> text;
  if (!json::read_file(path.c_str(), text)) {
    s.error = "can't read ";
    s.error += path;
    return false;
  }
  json::Doc doc;
  if (!doc.parse(std::string_view(text.data(), text.size()))) {
    s.error = "bad JSON in ";
    s.error += path;
    return false;
  }
  const json::Ref root = doc.root();
  if (root.get("format").str() != "ubertopo-uv-blender-1") {
    s.error = "unknown format in ";
    s.error += path;
    return false;
  }
  s.version = to_string(root.get("blender").get("version").str());
  s.build_hash = to_string(root.get("blender").get("hash").str());
  auto u = [](json::Ref r) { return uint32_t(r.number_or(0.0)); };
  for (json::Ref e = root.get("cases").first(); e.valid(); e = e.next()) {
    StoredCase c;
    c.key = to_string(e.get("key").str());
    c.label = to_string(e.get("label").str());
    c.status = to_string(e.get("status").str());
    c.reason = to_string(e.get("reason").str());
    c.file = to_string(e.get("file").str());
    parse_hash(e.get("hash").str(), c.hash);
    c.polygons = u(e.get("polygons"));
    c.corners = u(e.get("corners"));
    for (json::Ref l = e.get("layouts").first(); l.valid(); l = l.next()) {
      StoredLayout sl;
      sl.name = to_string(l.get("name").str());
      sl.roundtrip = to_string(l.get("roundtrip").str());
      const json::Ref ms = l.get("methods");
      for (int k = 0; k < kBlenderKinds; k++) {
        const json::Ref m = ms.get(blender_kind_key(BlenderKind(k)));
        StoredRun &r = sl.run[k];
        r.ok = m.get("status").str() == "ok";
        r.error = to_string(m.get("error").str());
        r.warnings = to_string(m.get("warnings").str());
        r.offset = uint64_t(m.get("offset").number_or(0.0));
        r.pins = u(m.get("pins"));
        r.pins_kept = u(m.get("pins_kept"));
      }
      c.layouts.append(std::move(sl));
    }
    s.cases.append(std::move(c));
  }
  return true;
}

ImportCode load_imported(const BlenderStore *s, std::string_view key, const UvTestMesh &mesh, uint32_t layout,
                         BlenderKind k, util::Vector<float2> &uv, util::string &detail)
{
  uv.clear();
  detail = util::string();
  if (!s || !s->ok()) {
    detail = s ? s->error : util::string("no Blender results directory");
    return ImportCode::Missing;
  }
  const StoredCase *c = s->find(key);
  if (!c) {
    detail = "the case isn't in ";
    detail += s->dir;
    return ImportCode::Missing;
  }
  const std::string_view st(c->status);
  if (st == "n/a") {
    detail = c->reason;
    return ImportCode::NotApplicable;
  }
  if (st == "skipped") {
    detail = c->reason;
    return ImportCode::Skipped;
  }
  if (st != "ok") {
    detail = c->reason;
    return ImportCode::Failed;
  }
  if (c->hash != uvcases::mesh_hash(mesh) || c->corners != mesh.corner_count() ||
      c->polygons != uint32_t(mesh.polygons.size()))
  {
    detail = "the mesh's hash or counts differ from the stored ones: regenerate (docs/uvlab.md)";
    return ImportCode::Stale;
  }
  const std::string_view lname(mesh.layouts[int(layout)].name);
  const StoredLayout *sl = nullptr;
  for (const StoredLayout &l : c->layouts) {
    if (std::string_view(l.name) == lname) {
      sl = &l;
    }
  }
  if (!sl) {
    detail = "no results for the layout";
    return ImportCode::Missing;
  }
  const StoredRun &r = sl->run[int(k)];
  if (!r.ok) {
    detail = r.error;
    return ImportCode::Failed;
  }
  util::Vector<char> bin;
  const util::string path = blend::join_path(std::string_view(s->dir), std::string_view(c->file));
  const uint64_t n = uint64_t(mesh.corner_count());
  if (!json::read_file(path.c_str(), bin) || r.offset + n * 8 > uint64_t(bin.size())) {
    detail = "can't read ";
    detail += path;
    return ImportCode::Missing;
  }
  uv.resize(int(n));
  memcpy(uv.data(), bin.data() + r.offset, size_t(n * 8));
  detail = r.warnings;
  return ImportCode::Ok;
}

void add_imported_layouts(UvTestMesh &mesh, uint32_t layouts, const BlenderStore *s, std::string_view key,
                          std::span<const BlenderKind> kinds, util::Vector<ImportCode> &codes, util::string &note)
{
  codes.clear();
  note = util::string();
  util::Vector<UvTestLayout> added;
  util::string first_detail, warning;
  ImportCode first = ImportCode::Ok;
  for (uint32_t li = 0; li < layouts; li++) {
    for (const BlenderKind k : kinds) {
      UvTestLayout l;
      util::string detail;
      const ImportCode c = load_imported(s, key, mesh, li, k, l.uv, detail);
      codes.append(c);
      if (c == ImportCode::Ok && detail.size() && warning.size() == 0) {
        warning = "Blender (";
        warning += blender_kind_key(k);
        warning += "): ";
        warning += detail;
      }
      if (c != ImportCode::Ok) {
        if (first == ImportCode::Ok) {
          first = c;
          first_detail = detail;
        }
        continue;
      }
      const UvTestLayout &src = mesh.layouts[int(li)];
      l.name = imported_layout_name(std::string_view(src.name), k);
      l.pin = src.pin;
      l.seams = src.seams;
      added.append(std::move(l));
    }
  }
  for (UvTestLayout &l : added) {
    mesh.layouts.append(std::move(l));
  }
  if (first != ImportCode::Ok) {
    note = "Blender: ";
    note += import_reason(first);
    if (first_detail.size()) {
      note += " (";
      note += first_detail;
      note += ")";
    }
  }
  if (warning.size()) {
    if (note.size()) {
      note += "; ";
    }
    note += warning;
  }
}

/* ---- the export ---- */

namespace {

void put_bytes(util::Vector<uint8_t> &o, const void *p, size_t n)
{
  const size_t at = size_t(o.size());
  o.resize(int(at + n));
  memcpy(o.data() + at, p, n);
}

void pad4(util::Vector<uint8_t> &o)
{
  while (o.size() % 4) {
    o.append(0);
  }
}

} // namespace

bool encode_export(const UvTestMesh &m, ExportedMesh &out)
{
  out = ExportedMesh();
  for (const UvTestPolygon &p : m.polygons) {
    if (p.loop_count != 1) {
      return false;
    }
  }
  util::Vector<uint8_t> &o = out.bin;
  out.positions = uint64_t(o.size());
  for (const auto &p : m.positions) {
    const double v[3] = {p[0], p[1], p[2]};
    put_bytes(o, v, sizeof(v));
  }
  out.loop_start = uint64_t(o.size());
  for (uint32_t p = 0; p <= uint32_t(m.polygons.size()); p++) {
    const uint32_t s = p < uint32_t(m.polygons.size()) ? m.loop_start[int(m.polygons[int(p)].first_loop)]
                                                        : m.corner_count();
    put_bytes(o, &s, 4);
  }
  out.corner_vert = uint64_t(o.size());
  put_bytes(o, m.corner_vert.data(), size_t(m.corner_vert.size()) * 4);
  out.select = uint64_t(o.size());
  for (const UvTestPolygon &p : m.polygons) {
    const bool skip = (p.flags & (topo::face_flags::Virtual | topo::face_flags::Aperture)) != 0;
    o.append(skip ? 0 : 1);
    out.unselected += skip;
  }
  pad4(o);
  const uint32_t nc = m.corner_count();
  for (const UvTestLayout &l : m.layouts) {
    ExportedMesh::Layout el;
    el.uv = uint64_t(o.size());
    for (uint32_t c = 0; c < nc; c++) {
      const float2 v = l.uv.size() ? l.uv[int(c)] : uv::unset_uv();
      const float f[2] = {v[0], v[1]};
      put_bytes(o, f, sizeof(f));
      el.uvs_set += uv::finite_uv(v);
    }
    el.pin = uint64_t(o.size());
    for (uint32_t c = 0; c < nc; c++) {
      const bool pinned = l.pin.size() && l.pin[int(c)] && l.uv.size() && uv::finite_uv(l.uv[int(c)]);
      o.append(pinned ? 1 : 0);
      el.pins += pinned;
    }
    pad4(o);
    el.seam = uint64_t(o.size());
    for (const auto &s : l.seams) {
      put_bytes(o, s.data(), 8);
    }
    el.seams = uint32_t(l.seams.size());
    out.layouts.append(el);
  }
  return true;
}

bool export_item(std::string_view dir, const ExportItem &item, json::Writer &w, util::string &err, bool *exported)
{
  const UvTestMesh &m = *item.mesh;
  ExportedMesh em;
  std::string_view reason = item.reason;
  bool applies = item.applies;
  if (applies && m.layouts.size() == 0) {
    applies = false;
    reason = "the mesh has no layout";
  }
  bool skipped = false;
  char limit[128];
  const uint64_t total = uint64_t(m.corner_count()) * uint64_t(m.layouts.size());
  if (applies && item.max_corners && total > item.max_corners) {
    applies = false;
    skipped = true;
    snprintf(limit, sizeof(limit), "%llu corners over the layouts, above the stored-data limit of %u",
             (unsigned long long)total, item.max_corners);
    reason = limit;
  }
  if (applies && !encode_export(m, em)) {
    applies = false;
    reason = "a polygon has holes (Blender has no faces with holes, P4)";
  }
  if (exported) {
    *exported = applies;
  }
  w.begin_object();
  w.field_str("key", item.key);
  w.field_str("label", item.label);
  w.field_str("status", applies ? "export" : skipped ? "skipped" : "n/a");
  w.field_str("reason", applies ? std::string_view() : reason);
  char hash[17];
  format_hash(uvcases::mesh_hash(m), hash);
  w.field_str("hash", hash);
  w.field_int("positions", int64_t(m.positions.size()));
  w.field_int("polygons", int64_t(m.polygons.size()));
  w.field_int("corners", int64_t(m.corner_count()));
  if (applies) {
    util::string file = to_string(item.key);
    file += ".bin";
    w.field_str("file", std::string_view(file));
    w.field_int("unselected", em.unselected);
    w.key("offsets");
    w.begin_object(true);
    w.field_int("positions", int64_t(em.positions));
    w.field_int("loop_start", int64_t(em.loop_start));
    w.field_int("corner_vert", int64_t(em.corner_vert));
    w.field_int("select", int64_t(em.select));
    w.end_object();
    w.key("layouts");
    w.begin_array();
    for (int li = 0; li < em.layouts.size(); li++) {
      const ExportedMesh::Layout &l = em.layouts[li];
      w.begin_object(true);
      w.field_str("name", std::string_view(m.layouts[li].name));
      w.field_int("uvs_set", l.uvs_set);
      w.field_int("pins", l.pins);
      w.field_int("seams", l.seams);
      w.field_int("uv", int64_t(l.uv));
      w.field_int("pin", int64_t(l.pin));
      w.field_int("seam", int64_t(l.seam));
      w.end_object();
    }
    w.end_array();
    const util::string path = blend::join_path(dir, std::string_view(file));
    if (!json::write_file(path.c_str(), em.bin.data(), size_t(em.bin.size()))) {
      err = "can't write ";
      err += path;
      w.end_object();
      return false;
    }
  }
  w.end_object();
  return true;
}

int export_blender(const Lab &lab)
{
  const Options &o = lab.opt;
  const std::string_view dir(o.export_blender);
  if (!make_dirs(dir)) {
    fprintf(stderr, "uvlab: can't create %s\n", o.export_blender.c_str());
    return 2;
  }
  util::Vector<char> text;
  json::Writer w(text);
  w.begin_object();
  w.field_str("format", "ubertopo-uv-blender-export-1");
  w.field_str("sweep", o.sweep == uvcases::Sweep::Default ? "default"
                       : o.sweep == uvcases::Sweep::Heavy ? "heavy"
                                                          : "all");
  w.key("cases");
  w.begin_array();
  uint32_t exported = 0, na = 0, errors = 0;
  for (const CaseInfo &info : lab.cases) {
    CaseMesh cm;
    if (!load_case(lab, info, cm)) {
      fprintf(stderr, "uvlab: %s: %s\n", info.label.c_str(), cm.error.c_str());
      errors++;
      continue;
    }
    ExportItem item;
    item.key = std::string_view(info.slug);
    item.label = std::string_view(info.label);
    item.mesh = &cm.mesh;
    item.applies = !cm.blender_na;
    item.reason = std::string_view(cm.blender_note);
    item.max_corners = o.blender_max_corners;
    util::string err;
    bool written = false;
    if (!export_item(dir, item, w, err, &written)) {
      fprintf(stderr, "uvlab: %s\n", err.c_str());
      errors++;
    }
    exported += written;
    na += !written;
  }
  w.end_array();
  w.end_object();
  w.finish();
  const util::string path = blend::join_path(dir, "export.json");
  if (!json::write_file(path.c_str(), text.data(), size_t(text.size()))) {
    fprintf(stderr, "uvlab: can't write %s\n", path.c_str());
    return 1;
  }
  if (!o.quiet) {
    printf("uvlab: exported %u cases for Blender (%u n/a or skipped, %u errors) to %s\n", exported, na, errors,
           o.export_blender.c_str());
  }
  return errors ? 1 : 0;
}

} // namespace ubertopo::test::uvlab
