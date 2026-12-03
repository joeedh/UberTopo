#pragma once

/* Meshes from the owner's .blend corpus (plan 2026-12-02-uv-generation
 * OI-UV-1, W6), read from blendex's mesh export into a UvTestMesh.
 *
 * The corpus is private and UberTopo is public: converted meshes live in a
 * local directory outside every repository, named by UBERTOPO_BLEND_DIR, and
 * are never committed. tools/uv/blend_convert.mjs makes them with
 * `blendex export mesh FILE MESH --buffer PATH` and writes manifest.json
 * there, with the counts the reader must reproduce.
 *
 * read_mesh() reads one mesh of an export (JSON plus its --buffer stream;
 * arrays written inline as JSON are read too, unless elided). blendex's
 * model is in its docs/data-model.md. The fields map as OI-UV-1 says:
 *  - `position` (mesh-local float3) widens to double. Mesh-local, as Blender
 *    unwraps; the object's matrix is not applied.
 *  - `face_offsets` and `corner_verts` give the corners; each face is one
 *    loop, so polygon p is loop p.
 *  - `material_index` (face int32, absent when all 0) is the polygon's front
 *    and back material.
 *  - Each UV map (`uv_maps.names`, in order) is a layout with its name kept
 *    as is. A map with no data (0 elements) is a layout of unset UVs. Its
 *    pins come from `.pn.<map>`. UV bits are copied, so a NaN or infinity
 *    stays what it was, and the layout reads it as unset or a fault.
 *  - `uv_seam` (edge bool) gives the seams, shared by every layout. A seam on
 *    a loose edge (no face corner uses it) is dropped and counted.
 * Blender doesn't validate meshes on load, so the reader checks:
 *  - faces with fewer than three corners, faces that use a vertex twice,
 *    faces with a non-finite position, and faces with two corners at the
 *    same position (distinct points) are dropped and counted. The builder
 *    refuses the first two, build_complex the third, and the fourth makes a
 *    zero-length edge whose radial order the builder can't form (it reports
 *    InternalError keyed by edge, so build_blend_complex can't drop it);
 *  - points no kept face uses are left out, so positions are renumbered;
 *  - seams whose edge only dropped faces use are dropped and counted;
 *  - non-finite UVs are counted per layout.
 * The report keeps blendex's own counts (before any drop), so a test can
 * compare them with the manifest, and maps each polygon and position back to
 * its Blender face and point.
 *
 * build_blend_complex<C>() builds such a mesh, dropping the faces the
 * builder refuses (DegenerateLoop and NotProjectable faces occur in real
 * meshes) and building again, up to four rounds. Each dropped face is
 * listed with the builder's code. */

#include <bit>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string_view>

#include "json.h"
#include "litestl/util/set.h"
#include "litestl/util/string.h"
#include "litestl/util/vector.h"
#include "uv_mesh.h"

namespace ubertopo::test::blend {

namespace util = litestl::util;
using litestl::math::double3;
using litestl::math::float2;

static_assert(std::endian::native == std::endian::little, "blendex buffers are little-endian");

struct LayoutInfo {
  util::string name;
  uint32_t uvs = 0;       /* elements in the export: corners, or 0 for a map with no data */
  uint32_t pins = 0;      /* corners pinned in .pn.<name> */
  uint32_t nonfinite = 0; /* corners whose UV isn't finite */
  bool pin_layer = false; /* .pn.<name> exists */
};

struct ReadReport {
  util::string error; /* empty on success */
  util::string file, blender, mesh;
  /* blendex's counts, before anything is dropped */
  uint32_t points = 0, edges = 0, faces = 0, corners = 0;
  uint32_t materials = 0;   /* material slots */
  uint32_t seams = 0;       /* edges marked uv_seam */
  uint32_t seams_loose = 0; /* of those, on loose edges (dropped) */
  util::Vector<LayoutInfo> layouts;
  util::Vector<util::string> warnings; /* blendex's warning codes */
  /* what the reader dropped */
  uint32_t short_faces = 0;     /* fewer than three corners */
  uint32_t repeated_faces = 0;  /* a vertex used twice */
  uint32_t nonfinite_faces = 0; /* a non-finite position */
  uint32_t coincident_faces = 0; /* two corners at one position */
  uint32_t unused_points = 0;   /* used by no kept face */
  uint32_t seams_dropped = 0;   /* not loose, but used only by dropped faces */
  /* polygon -> Blender face; position -> Blender point */
  util::Vector<uint32_t> face_of_polygon, point_of_position;

  bool ok() const
  {
    return error.size() == 0;
  }
};

namespace detail {

inline void set_error(ReadReport &rep, const char *what, std::string_view detail = {})
{
  if (rep.error.size()) {
    return;
  }
  rep.error = what;
  if (detail.size()) {
    rep.error += ": ";
    for (const char c : detail) {
      rep.error += c;
    }
  }
}

/* A typed bulk envelope ({"$t", "n", "buffer"} or {"$t", "n", "data"}) as
 * @p comps values of @p T per element. Floats read "NaN" and the infinities
 * from inline data. */
template <typename T>
bool load(json::Ref env, std::string_view type, int comps, const util::Vector<char> &bin, util::Vector<T> &out,
          ReadReport &rep, std::string_view what)
{
  out.clear();
  if (!env.is_object()) {
    set_error(rep, "missing array", what);
    return false;
  }
  if (env.get("$t").str() != type) {
    set_error(rep, "unexpected element type", what);
    return false;
  }
  const double nd = env.get("n").number_or(-1.0);
  if (!(nd >= 0.0) || nd > 2147483647.0 / comps) {
    set_error(rep, "bad element count", what);
    return false;
  }
  const size_t n = size_t(nd), values = n * size_t(comps);
  out.resize(values);
  const json::Ref buf = env.get("buffer");
  if (buf.valid()) {
    const double off = buf.get("offset").number_or(-1.0), bytes = buf.get("bytes").number_or(-1.0);
    if (!(off >= 0.0) || !(bytes >= 0.0) || size_t(bytes) != values * sizeof(T) ||
        off + bytes > double(bin.size()))
    {
      set_error(rep, "buffer range outside the stream", what);
      return false;
    }
    if (values) {
      memcpy(out.data(), bin.data() + size_t(off), values * sizeof(T));
    }
    return true;
  }
  if (env.get("elided").valid()) {
    set_error(rep, "array is elided (export with --buffer, or without --max-items)", what);
    return false;
  }
  const json::Ref data = env.get("data");
  if (!data.is_array() || data.size() != n) {
    set_error(rep, "inline data doesn't match n", what);
    return false;
  }
  size_t k = 0;
  for (json::Ref e = data.first(); e.valid(); e = e.next()) {
    if (comps == 1) {
      out[int(k++)] = T(e.number_or(0.0));
      continue;
    }
    if (!e.is_array() || e.size() != uint32_t(comps)) {
      set_error(rep, "inline element has the wrong size", what);
      return false;
    }
    for (json::Ref c = e.first(); c.valid(); c = c.next()) {
      out[int(k++)] = T(c.number_or(0.0));
    }
  }
  return true;
}

inline uint64_t edge_key(uint32_t a, uint32_t b)
{
  return a < b ? (uint64_t(a) << 32) | b : (uint64_t(b) << 32) | a;
}

inline util::string to_string(std::string_view v)
{
  util::string s;
  for (const char c : v) {
    s += c;
  }
  return s;
}

} // namespace detail

/** @p in without the polygons whose @p keep is 0, into @p out: corners,
 * loops and layouts follow; positions no kept polygon uses are left out (old
 * to new in @p pos_map, NONE if left out); seams survive if a kept loop still
 * has their edge, and the count of those that don't goes to @p seams_dropped
 * (per layout, the most). @p poly_map gets old polygon -> new, NONE if
 * dropped. */
inline void filter_polygons(const UvTestMesh &in, const util::Vector<uint8_t> &keep, UvTestMesh &out,
                            util::Vector<uint32_t> &pos_map, util::Vector<uint32_t> &poly_map,
                            uint32_t *seams_dropped = nullptr)
{
  out = UvTestMesh();
  out.loop_start.clear();
  out.loop_start.append(0);
  const uint32_t np = uint32_t(in.positions.size());
  pos_map.resize(np);
  for (uint32_t i = 0; i < np; i++) {
    pos_map[int(i)] = topo::NONE;
  }
  poly_map.resize(in.polygons.size());
  for (uint32_t p = 0; p < uint32_t(in.polygons.size()); p++) {
    poly_map[int(p)] = topo::NONE;
    if (!keep[int(p)]) {
      continue;
    }
    const UvTestPolygon &poly = in.polygons[int(p)];
    for (uint32_t c = in.loop_start[int(poly.first_loop)]; c < in.loop_start[int(poly.first_loop + poly.loop_count)];
         c++)
    {
      pos_map[int(in.corner_vert[int(c)])] = 0;
    }
  }
  for (uint32_t i = 0; i < np; i++) {
    if (pos_map[int(i)] != topo::NONE) {
      pos_map[int(i)] = uint32_t(out.positions.size());
      out.positions.append(in.positions[int(i)]);
    }
  }
  util::Vector<uint32_t> corner_src;
  for (uint32_t p = 0; p < uint32_t(in.polygons.size()); p++) {
    if (!keep[int(p)]) {
      continue;
    }
    UvTestPolygon poly = in.polygons[int(p)];
    const uint32_t l0 = poly.first_loop;
    poly.first_loop = out.loop_count();
    for (uint32_t l = l0; l < l0 + poly.loop_count; l++) {
      for (uint32_t c = in.loop_start[int(l)]; c < in.loop_start[int(l + 1)]; c++) {
        out.corner_vert.append(pos_map[int(in.corner_vert[int(c)])]);
        corner_src.append(c);
      }
      out.loop_start.append(out.corner_count());
    }
    poly_map[int(p)] = uint32_t(out.polygons.size());
    out.polygons.append(poly);
  }
  util::Set<uint64_t> edges;
  for (uint32_t l = 0; l < out.loop_count(); l++) {
    const uint32_t b = out.loop_start[int(l)], e = out.loop_start[int(l + 1)];
    for (uint32_t c = b; c < e; c++) {
      edges.add(detail::edge_key(out.corner_vert[int(c)], out.corner_vert[int(c + 1 < e ? c + 1 : b)]));
    }
  }
  uint32_t dropped = 0;
  for (const UvTestLayout &li : in.layouts) {
    UvTestLayout lo;
    lo.name = li.name;
    if (li.uv.size()) {
      lo.uv.resize(corner_src.size());
      for (int c = 0; c < corner_src.size(); c++) {
        lo.uv[c] = li.uv[int(corner_src[c])];
      }
    }
    if (li.pin.size()) {
      lo.pin.resize(corner_src.size());
      for (int c = 0; c < corner_src.size(); c++) {
        lo.pin[c] = li.pin[int(corner_src[c])];
      }
    }
    uint32_t d = 0;
    for (const auto &s : li.seams) {
      const uint32_t a = pos_map[int(s[0])], b = pos_map[int(s[1])];
      if (a != topo::NONE && b != topo::NONE && edges.contains(detail::edge_key(a, b))) {
        lo.seams.append({a, b});
      }
      else {
        d++;
      }
    }
    dropped = d > dropped ? d : dropped;
    out.layouts.append(std::move(lo));
  }
  if (seams_dropped) {
    *seams_dropped = dropped;
  }
}

/** Reads mesh @p mesh_name (the first mesh if empty) of the blendex export
 * at @p json_path, with its buffer stream at @p buffer_path (may be null if
 * the arrays are inline), into @p out (see the header comment). False, with
 * rep.error set, if the export can't be read. */
inline bool read_mesh(const char *json_path, const char *buffer_path, std::string_view mesh_name, UvTestMesh &out,
                      ReadReport &rep)
{
  using detail::load;
  using detail::set_error;
  out = UvTestMesh();
  rep = ReadReport();
  util::Vector<char> text, bin;
  if (!json::read_file(json_path, text)) {
    set_error(rep, "can't read", json_path);
    return false;
  }
  if (buffer_path && !json::read_file(buffer_path, bin)) {
    set_error(rep, "can't read", buffer_path);
    return false;
  }
  json::Doc doc;
  json::ParseError perr;
  if (!doc.parse(std::string_view(text.data(), text.size()), &perr)) {
    set_error(rep, "bad JSON", perr.what);
    return false;
  }
  const json::Ref root = doc.root();
  rep.file = detail::to_string(root.get("file").str());
  rep.blender = detail::to_string(root.get("blender").str());
  if (buffer_path && root.get("buffer").get("bytes").number_or(-1.0) != double(bin.size())) {
    set_error(rep, "the buffer stream's length doesn't match the export");
    return false;
  }
  json::Ref m;
  for (json::Ref r = root.get("meshes").first(); r.valid(); r = r.next()) {
    if (mesh_name.empty() || r.get("name").str() == mesh_name) {
      m = r;
      break;
    }
  }
  if (!m.valid()) {
    set_error(rep, "no such mesh", mesh_name);
    return false;
  }
  rep.mesh = detail::to_string(m.get("name").str());
  const json::Ref counts = m.get("counts");
  rep.points = uint32_t(counts.get("points").number_or(0.0));
  rep.edges = uint32_t(counts.get("edges").number_or(0.0));
  rep.faces = uint32_t(counts.get("faces").number_or(0.0));
  rep.corners = uint32_t(counts.get("corners").number_or(0.0));
  rep.materials = m.get("materials").size();
  for (json::Ref w = m.get("warnings").first(); w.valid(); w = w.next()) {
    rep.warnings.append(detail::to_string(w.get("code").str()));
  }

  /* topology */
  const json::Ref topo_ = m.get("topology");
  util::Vector<int32_t> face_off, corner_vert, corner_edge, edge_verts;
  if (!load(topo_.get("face_offsets"), "int32", 1, bin, face_off, rep, "face_offsets") ||
      !load(topo_.get("corner_verts"), "int32", 1, bin, corner_vert, rep, "corner_verts") ||
      !load(topo_.get("corner_edges"), "int32", 1, bin, corner_edge, rep, "corner_edges") ||
      !load(topo_.get("edge_verts"), "int32x2", 2, bin, edge_verts, rep, "edge_verts"))
  {
    return false;
  }
  const uint32_t nf = rep.faces, nc = rep.corners, np = rep.points, ne = rep.edges;
  if (uint32_t(face_off.size()) != nf + 1 || uint32_t(corner_vert.size()) != nc ||
      uint32_t(corner_edge.size()) != nc || uint32_t(edge_verts.size()) != 2 * ne)
  {
    set_error(rep, "topology sizes don't match the counts");
    return false;
  }
  if (face_off[0] != 0 || uint32_t(face_off[int(nf)]) != nc) {
    set_error(rep, "face_offsets don't cover the corners");
    return false;
  }
  for (uint32_t f = 0; f < nf; f++) {
    if (face_off[int(f + 1)] < face_off[int(f)]) {
      set_error(rep, "face_offsets decrease");
      return false;
    }
  }
  for (uint32_t c = 0; c < nc; c++) {
    if (corner_vert[int(c)] < 0 || uint32_t(corner_vert[int(c)]) >= np || corner_edge[int(c)] < 0 ||
        uint32_t(corner_edge[int(c)]) >= ne)
    {
      set_error(rep, "a corner names no point or edge");
      return false;
    }
  }
  for (uint32_t e = 0; e < 2 * ne; e++) {
    if (edge_verts[int(e)] < 0 || uint32_t(edge_verts[int(e)]) >= np) {
      set_error(rep, "an edge names no point");
      return false;
    }
  }

  /* attributes by name */
  auto attribute = [&](std::string_view name) -> json::Ref {
    for (json::Ref a = m.get("attributes").first(); a.valid(); a = a.next()) {
      if (a.get("name").str() == name) {
        return a;
      }
    }
    return {};
  };
  util::Vector<float> pos;
  if (!load(attribute("position").get("data"), "float3", 3, bin, pos, rep, "position")) {
    return false;
  }
  if (uint32_t(pos.size()) != 3 * np) {
    set_error(rep, "position has the wrong size");
    return false;
  }
  util::Vector<int32_t> mat;
  if (const json::Ref a = attribute("material_index"); a.valid()) {
    if (a.get("domain").str() != "face" || !load(a.get("data"), "int32", 1, bin, mat, rep, "material_index") ||
        uint32_t(mat.size()) != nf)
    {
      set_error(rep, "material_index is not one int32 per face");
      return false;
    }
  }
  util::Vector<uint8_t> seam;
  if (const json::Ref a = attribute("uv_seam"); a.valid()) {
    if (a.get("domain").str() != "edge" || !load(a.get("data"), "bool", 1, bin, seam, rep, "uv_seam") ||
        uint32_t(seam.size()) != ne)
    {
      set_error(rep, "uv_seam is not one bool per edge");
      return false;
    }
  }

  /* the raw mesh: every face, one loop each */
  for (uint32_t i = 0; i < np; i++) {
    out.positions.append(double3(double(pos[int(3 * i)]), double(pos[int(3 * i + 1)]), double(pos[int(3 * i + 2)])));
  }
  out.loop_start.clear();
  out.loop_start.append(0);
  for (uint32_t c = 0; c < nc; c++) {
    out.corner_vert.append(uint32_t(corner_vert[int(c)]));
  }
  for (uint32_t f = 0; f < nf; f++) {
    UvTestPolygon p;
    p.first_loop = f;
    p.loop_count = 1;
    const uint32_t mi = mat.size() ? uint32_t(mat[int(f)] < 0 ? 0 : mat[int(f)]) : 0;
    p.material[0] = p.material[1] = mi;
    out.polygons.append(p);
    out.loop_start.append(uint32_t(face_off[int(f + 1)]));
  }
  /* A face with no corners gives an empty loop here. Every face with fewer
   * than three corners is dropped below, so no empty loop is ever built. */

  util::Vector<std::array<uint32_t, 2>> seams;
  if (seam.size()) {
    util::Vector<uint8_t> used;
    used.resize(ne);
    for (uint32_t e = 0; e < ne; e++) {
      used[int(e)] = 0;
    }
    for (uint32_t c = 0; c < nc; c++) {
      used[corner_edge[int(c)]] = 1;
    }
    for (uint32_t e = 0; e < ne; e++) {
      if (!seam[int(e)]) {
        continue;
      }
      rep.seams++;
      if (!used[int(e)]) {
        rep.seams_loose++;
        continue;
      }
      seams.append({uint32_t(edge_verts[int(2 * e)]), uint32_t(edge_verts[int(2 * e + 1)])});
    }
  }

  const json::Ref uvmaps = m.get("uv_maps").get("names");
  for (json::Ref nm = uvmaps.first(); nm.valid(); nm = nm.next()) {
    const std::string_view name = nm.str();
    const json::Ref a = attribute(name);
    LayoutInfo info;
    info.name = detail::to_string(name);
    UvTestLayout l;
    l.name = info.name;
    util::Vector<float> uv;
    if (!a.valid() || a.get("domain").str() != "corner" || !load(a.get("data"), "float2", 2, bin, uv, rep, name)) {
      set_error(rep, "a UV map is not a float2 corner attribute", name);
      return false;
    }
    info.uvs = uint32_t(uv.size() / 2);
    if (info.uvs != 0 && info.uvs != nc) {
      set_error(rep, "a UV map has the wrong size", name);
      return false;
    }
    if (info.uvs) {
      l.uv.resize(nc);
      for (uint32_t c = 0; c < nc; c++) {
        l.uv[int(c)] = float2(uv[int(2 * c)], uv[int(2 * c + 1)]);
        info.nonfinite += !(std::isfinite(uv[int(2 * c)]) && std::isfinite(uv[int(2 * c + 1)]));
      }
    }
    util::string pn = ".pn.";
    pn += info.name;
    if (const json::Ref pa = attribute(std::string_view(pn)); pa.valid()) {
      util::Vector<uint8_t> pins;
      if (pa.get("domain").str() != "corner" || !load(pa.get("data"), "bool", 1, bin, pins, rep, std::string_view(pn)) ||
          uint32_t(pins.size()) != nc)
      {
        set_error(rep, "a pin layer is not one bool per corner", std::string_view(pn));
        return false;
      }
      info.pin_layer = true;
      l.pin.resize(nc);
      for (uint32_t c = 0; c < nc; c++) {
        l.pin[int(c)] = pins[int(c)] ? 1 : 0;
        info.pins += pins[int(c)] != 0;
      }
    }
    l.seams = seams;
    rep.layouts.append(std::move(info));
    out.layouts.append(std::move(l));
  }

  /* drop what the builder or build_complex would refuse */
  util::Vector<uint8_t> keep;
  keep.resize(nf);
  util::Set<uint32_t> seen;
  for (uint32_t f = 0; f < nf; f++) {
    const uint32_t b = uint32_t(face_off[int(f)]), e = uint32_t(face_off[int(f + 1)]);
    keep[int(f)] = 1;
    if (e - b < 3) {
      rep.short_faces++;
      keep[int(f)] = 0;
      continue;
    }
    seen.clear();
    bool repeated = false, nonfinite = false;
    for (uint32_t c = b; c < e; c++) {
      const uint32_t v = uint32_t(corner_vert[int(c)]);
      repeated = repeated || seen.contains(v);
      seen.add(v);
      const double3 &p = out.positions[int(v)];
      nonfinite = nonfinite || !(std::isfinite(p[0]) && std::isfinite(p[1]) && std::isfinite(p[2]));
    }
    /* two corners at the same position (distinct points): the edge between
     * them has no length and the builder can't order its radial cycle */
    bool coincident = false;
    for (uint32_t c = b; c < e && !repeated && !coincident; c++) {
      const double3 &p = out.positions[int(corner_vert[int(c)])];
      for (uint32_t d = c + 1; d < e && !coincident; d++) {
        const double3 &q = out.positions[int(corner_vert[int(d)])];
        coincident = p[0] == q[0] && p[1] == q[1] && p[2] == q[2];
      }
    }
    if (repeated) {
      rep.repeated_faces++;
      keep[int(f)] = 0;
    }
    else if (nonfinite) {
      rep.nonfinite_faces++;
      keep[int(f)] = 0;
    }
    else if (coincident) {
      rep.coincident_faces++;
      keep[int(f)] = 0;
    }
  }
  UvTestMesh raw = std::move(out);
  util::Vector<uint32_t> pos_map, poly_map;
  filter_polygons(raw, keep, out, pos_map, poly_map, &rep.seams_dropped);
  rep.face_of_polygon.resize(out.polygons.size());
  for (uint32_t f = 0; f < nf; f++) {
    if (poly_map[int(f)] != topo::NONE) {
      rep.face_of_polygon[int(poly_map[int(f)])] = f;
    }
  }
  rep.point_of_position.resize(out.positions.size());
  for (uint32_t i = 0; i < np; i++) {
    if (pos_map[int(i)] != topo::NONE) {
      rep.point_of_position[int(pos_map[int(i)])] = i;
    }
  }
  rep.unused_points = np - uint32_t(out.positions.size());
  return true;
}

/** A face build_blend_complex dropped: the polygon of the mesh it was given,
 * and the builder's code for it. */
struct DroppedFace {
  uint32_t polygon = 0;
  topo::BuildCode code = topo::BuildCode::InternalError;
};

/** Builds @p mesh into @p k, dropping the polygons the builder refuses and
 * building again, up to four rounds. On success @p mesh is the mesh that was
 * built (so UvBuildReport's indices refer to it), @p kept_of maps its
 * polygons to the polygons of the mesh given, and @p dropped lists the
 * dropped ones. False if a round fails for a reason that names no face. */
template <geom::CoordType C>
bool build_blend_complex(UvTestMesh &mesh, topo::Complex<C> &k, UvBuildReport &rep, util::Vector<DroppedFace> &dropped,
                         util::Vector<uint32_t> &kept_of, const geom::TileFrame &frame = {})
{
  dropped.clear();
  kept_of.resize(mesh.polygons.size());
  for (int p = 0; p < kept_of.size(); p++) {
    kept_of[p] = uint32_t(p);
  }
  for (int round = 0; round < 4; round++) {
    if (build_complex<C>(mesh, k, rep, frame)) {
      return true;
    }
    util::Vector<uint8_t> keep;
    keep.resize(mesh.polygons.size());
    for (int p = 0; p < keep.size(); p++) {
      keep[p] = 1;
    }
    uint32_t n = 0;
    for (const topo::BuildIssue &i : rep.build.issues) {
      if (topo::build_code_is_error(i.code) && i.key < uint32_t(keep.size()) && keep[int(i.key)]) {
        keep[int(i.key)] = 0;
        dropped.append({kept_of[int(i.key)], i.code});
        n++;
      }
    }
    if (n == 0) {
      return false;
    }
    UvTestMesh next;
    util::Vector<uint32_t> pos_map, poly_map;
    filter_polygons(mesh, keep, next, pos_map, poly_map);
    util::Vector<uint32_t> next_kept;
    next_kept.resize(next.polygons.size());
    for (int p = 0; p < poly_map.size(); p++) {
      if (poly_map[p] != topo::NONE) {
        next_kept[int(poly_map[p])] = kept_of[p];
      }
    }
    mesh = std::move(next);
    kept_of = std::move(next_kept);
  }
  return false;
}

/* ---- the manifest (tools/uv/blend_convert.mjs) ---- */

struct ManifestLayout {
  util::string name;
  uint32_t pins = 0, nonfinite = 0;
};

struct ManifestEntry {
  util::string id, file, mesh, json, buffer, blender;
  uint32_t points = 0, edges = 0, faces = 0, corners = 0, materials = 0, seams = 0, seams_loose = 0;
  util::Vector<ManifestLayout> layouts;
};

/** The directory of converted meshes: UBERTOPO_BLEND_DIR, or "" if unset. */
inline const char *blend_dir_from_env()
{
#ifdef _MSC_VER
#pragma warning(suppress : 4996)
#endif
  const char *d = getenv("UBERTOPO_BLEND_DIR");
  return d ? d : "";
}

/** Joins a directory and a file name with '/'. */
inline util::string join_path(std::string_view dir, std::string_view name)
{
  util::string s;
  for (const char c : dir) {
    s += c;
  }
  if (s.size() && s[s.size() - 1] != '/' && s[s.size() - 1] != '\\') {
    s += '/';
  }
  for (const char c : name) {
    s += c;
  }
  return s;
}

/** Reads @p dir/manifest.json into @p out. False, with @p error set, if it
 * can't be read. */
inline bool read_manifest(std::string_view dir, util::Vector<ManifestEntry> &out, util::string &error)
{
  out.clear();
  const util::string path = join_path(dir, "manifest.json");
  util::Vector<char> text;
  if (!json::read_file(path.c_str(), text)) {
    error = "can't read ";
    error += path;
    return false;
  }
  json::Doc doc;
  json::ParseError perr;
  if (!doc.parse(std::string_view(text.data(), text.size()), &perr)) {
    error = "bad JSON in ";
    error += path;
    return false;
  }
  auto s = [](json::Ref r) { return detail::to_string(r.str()); };
  auto u = [](json::Ref r) { return uint32_t(r.number_or(0.0)); };
  for (json::Ref e = doc.root().get("meshes").first(); e.valid(); e = e.next()) {
    ManifestEntry m;
    m.id = s(e.get("id"));
    m.file = s(e.get("file"));
    m.mesh = s(e.get("mesh"));
    m.json = s(e.get("json"));
    m.buffer = s(e.get("buffer"));
    m.blender = s(e.get("blender"));
    m.points = u(e.get("points"));
    m.edges = u(e.get("edges"));
    m.faces = u(e.get("faces"));
    m.corners = u(e.get("corners"));
    m.materials = u(e.get("materials"));
    m.seams = u(e.get("seams"));
    m.seams_loose = u(e.get("seams_loose"));
    for (json::Ref l = e.get("layouts").first(); l.valid(); l = l.next()) {
      ManifestLayout ml;
      ml.name = s(l.get("name"));
      ml.pins = u(l.get("pins"));
      ml.nonfinite = u(l.get("nonfinite"));
      m.layouts.append(std::move(ml));
    }
    out.append(std::move(m));
  }
  return true;
}

} // namespace ubertopo::test::blend
