#pragma once

/* UvTestMesh (plan 2026-12-02-uv-generation §4.2, §7.1, OI-UV-1): the
 * in-memory form of a UV test mesh. The case generators (tests/gen/uv_cases/)
 * and the owner's .blend reader fill it; build_complex<C> turns it into a
 * complex with its layouts written.
 *
 * Layout of the mesh:
 *  - positions in world metres (double);
 *  - corners: position indices, the loops back to back; loop l's corners are
 *    [loop_start[l], loop_start[l + 1]);
 *  - polygons: consecutive runs of loops, the outer loop first, then holes
 *    (wound against it). Polygon p's loops start where p - 1's end;
 *  - per layout, indexed like the corners: UVs and pins (each may be empty:
 *    empty UVs are all unset, uv::unset_uv(), and empty pins all false), and
 *    seams as pairs of position indices naming an edge of some loop.
 *
 * build_complex<C>:
 *  - checks the mesh, then emits it to topo::Builder: position i is vertex
 *    key i and polygon p is face key p, so the BuildReport's keys name them.
 *    IDs derive from vert_key / face_key when set, else from the indices;
 *    Non-planar polygons become projected faces (allow_projectable_faces).
 *    Positions are converted to tile-local C through @p frame;
 *  - all or nothing (§4.2): any mesh issue or builder error leaves @p out
 *    empty. A non-finite or unrepresentable position is a mesh issue;
 *  - writes each layout directly on the fresh complex (P5's write without an
 *    editor), bit for bit: a non-finite UV is stored as given, and readers
 *    treat it as unset (uv/layout.h). An empty UV list writes nothing, so
 *    every corner keeps coord's default, unset;
 *  - writes non-zero materials to the face-side column kUvTestMaterial;
 *  - reports the rows of every position, polygon and corner. Corner i of a
 *    polygon maps to the coedge of its face that starts at the corner's
 *    vertex (a vertex is used once per face, so that coedge is unique). */

#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <string_view>

#include "litestl/math/vector.h"
#include "litestl/util/map.h"
#include "litestl/util/set.h"
#include "litestl/util/string.h"
#include "litestl/util/vector.h"
#include "ubertopo/topo/builder.h"
#include "ubertopo/uv/layout.h"

namespace ubertopo::test {

/** The face-side column build_complex writes materials to (front 2f, back 2f + 1). */
inline constexpr std::string_view kUvTestMaterial = "test.material";

struct UvTestLayout {
  litestl::util::string name;
  litestl::util::Vector<litestl::math::float2> uv; /* per corner, or empty (all unset) */
  litestl::util::Vector<uint8_t> pin;              /* per corner (non-zero: pinned), or empty */
  litestl::util::Vector<std::array<uint32_t, 2>> seams;
};

struct UvTestPolygon {
  uint32_t first_loop = 0, loop_count = 0;
  uint32_t material[2] = {0, 0}; /* front, back */
  uint8_t flags = 0;             /* topo::face_flags: Virtual, Aperture */
};

struct UvTestMesh {
  litestl::util::Vector<litestl::math::double3> positions;
  litestl::util::Vector<uint32_t> corner_vert;
  litestl::util::Vector<uint32_t> loop_start{0u};
  litestl::util::Vector<UvTestPolygon> polygons;
  litestl::util::Vector<UvTestLayout> layouts;
  /* the keys build_complex derives persistent IDs from: position i's is
   * vert_key[i], polygon p's face_key[p]; empty: the index. The probes
   * (uv_probe.h) set them so a renumbered element keeps its ID (§5.3, W18). */
  litestl::util::Vector<uint32_t> vert_key;
  litestl::util::Vector<uint32_t> face_key;

  uint32_t corner_count() const
  {
    return uint32_t(corner_vert.size());
  }
  uint32_t loop_count() const
  {
    return uint32_t(loop_start.size()) - 1;
  }

  uint32_t vertex(const litestl::math::double3 &p)
  {
    positions.append(p);
    return uint32_t(positions.size()) - 1;
  }
  uint32_t vertex(double x, double y, double z)
  {
    return vertex(litestl::math::double3(x, y, z));
  }

  /** A polygon from loops of position indices: outer loop first. */
  uint32_t polygon(std::span<const uint32_t> verts, std::span<const uint32_t> loop_sizes, uint8_t flags = 0)
  {
    UvTestPolygon p;
    p.first_loop = loop_count();
    p.loop_count = uint32_t(loop_sizes.size());
    p.flags = flags;
    uint32_t at = 0;
    for (const uint32_t n : loop_sizes) {
      for (uint32_t i = 0; i < n && at < verts.size(); i++) {
        corner_vert.append(verts[at++]);
      }
      loop_start.append(corner_count());
    }
    polygons.append(p);
    return uint32_t(polygons.size()) - 1;
  }
  uint32_t polygon(std::initializer_list<std::initializer_list<uint32_t>> loops, uint8_t flags = 0)
  {
    litestl::util::Vector<uint32_t, 16> verts;
    litestl::util::Vector<uint32_t, 4> sizes;
    for (const auto &l : loops) {
      for (const uint32_t v : l) {
        verts.append(v);
      }
      sizes.append(uint32_t(l.size()));
    }
    return polygon(std::span<const uint32_t>(verts.data(), verts.size()),
                   std::span<const uint32_t>(sizes.data(), sizes.size()), flags);
  }

  /** Adds a layout with an unset UV (uv::unset_uv()) per corner so far and
   * no pins or seams. The reference is invalidated by the next layout(). */
  UvTestLayout &layout(std::string_view name)
  {
    UvTestLayout l;
    for (char ch : name) {
      l.name += ch;
    }
    l.uv.resize(int(corner_count()));
    for (int i = 0; i < l.uv.size(); i++) {
      l.uv[i] = uv::unset_uv();
    }
    layouts.append(std::move(l));
    return layouts[layouts.size() - 1];
  }

  /** Corner index of corner @p i of loop @p l (0 = outer) of polygon @p p. */
  uint32_t corner(uint32_t p, uint32_t l, uint32_t i) const
  {
    return loop_start[int(polygons[int(p)].first_loop + l)] + i;
  }
};

enum class UvMeshCode : uint8_t {
  BadLoops,            /* loop_start doesn't cover the corners in order */
  BadPolygon,          /* no loops, or its loops don't follow the previous polygon's */
  BadCornerVertex,     /* index: corner; it names no position */
  NonFinitePosition,   /* index: position */
  PositionOutOfRange,  /* index: position; not representable in C (overflow, lattice range) */
  EmptyLayoutName,     /* layout: the layout */
  DuplicateLayoutName, /* layout: the second one */
  BadLayoutSize,       /* layout; uv or pin is neither empty nor one per corner */
  SeamNotAnEdge,       /* layout; index: seam; its pair is no loop edge */
  Builder,             /* the builder refused the mesh: see UvBuildReport::build */
  Unmapped,            /* index: corner; no coedge found (an internal error) */
  BadKeys,             /* vert_key or face_key is neither empty nor one per position / polygon */
};

struct UvMeshIssue {
  UvMeshCode code;
  uint32_t index = topo::NONE;
  uint32_t layout = topo::NONE;
};

struct UvBuildReport {
  topo::BuildReport build;
  litestl::util::Vector<UvMeshIssue> issues;
  /* rows of the built complex, on success */
  litestl::util::Vector<uint32_t> vert_of;   /* position -> vertex */
  litestl::util::Vector<uint32_t> face_of;   /* polygon -> face */
  litestl::util::Vector<uint32_t> coedge_of; /* corner -> coedge */

  bool ok() const
  {
    return issues.size() == 0 && build.ok();
  }
  uint32_t count(UvMeshCode c) const
  {
    uint32_t n = 0;
    for (const UvMeshIssue &i : issues) {
      n += i.code == c;
    }
    return n;
  }
};

namespace uv_mesh_detail {

inline ident::PersistentId root()
{
  return ident::derive(ident::tag::TestOnly, std::string_view("uv_test_mesh"));
}

inline uint64_t edge_key(uint32_t a, uint32_t b)
{
  return a < b ? (uint64_t(a) << 32) | b : (uint64_t(b) << 32) | a;
}

template <geom::CoordType C>
bool to_point(const litestl::math::double3 &world, const geom::TileFrame &frame, geom::Point<C> &out)
{
  const litestl::math::double3 local(world[0] - frame.origin[0], world[1] - frame.origin[1],
                                     world[2] - frame.origin[2]);
  if constexpr (std::is_same_v<C, geom::Lattice>) {
    return frame.to_lattice(local, out);
  }
  else {
    out = geom::Point<C>(C(local[0]), C(local[1]), C(local[2]));
    return std::isfinite(out[0]) && std::isfinite(out[1]) && std::isfinite(out[2]);
  }
}

/* the mesh's own checks, before anything is built */
inline void check(const UvTestMesh &m, UvBuildReport &rep)
{
  auto issue = [&](UvMeshCode c, uint32_t index = topo::NONE, uint32_t layout = topo::NONE) {
    rep.issues.append({c, index, layout});
  };
  const uint32_t nc = m.corner_count();
  bool loops_ok = m.loop_start.size() >= 1 && m.loop_start[0] == 0 && m.loop_start[m.loop_start.size() - 1] == nc;
  for (int l = 1; loops_ok && l < m.loop_start.size(); l++) {
    loops_ok = m.loop_start[l] > m.loop_start[l - 1];
  }
  if (!loops_ok) {
    issue(UvMeshCode::BadLoops);
    return;
  }
  uint32_t next_loop = 0;
  for (uint32_t p = 0; p < uint32_t(m.polygons.size()); p++) {
    const UvTestPolygon &poly = m.polygons[int(p)];
    if (poly.loop_count == 0 || poly.first_loop != next_loop || poly.loop_count > m.loop_count() - next_loop) {
      issue(UvMeshCode::BadPolygon, p);
      return;
    }
    next_loop += poly.loop_count;
  }
  if (next_loop != m.loop_count()) {
    issue(UvMeshCode::BadPolygon, uint32_t(m.polygons.size()));
    return;
  }
  if ((m.vert_key.size() != 0 && m.vert_key.size() != m.positions.size()) ||
      (m.face_key.size() != 0 && m.face_key.size() != m.polygons.size()))
  {
    issue(UvMeshCode::BadKeys);
    return;
  }
  for (uint32_t c = 0; c < nc; c++) {
    if (m.corner_vert[int(c)] >= uint32_t(m.positions.size())) {
      issue(UvMeshCode::BadCornerVertex, c);
    }
  }
  for (uint32_t i = 0; i < uint32_t(m.positions.size()); i++) {
    const litestl::math::double3 &p = m.positions[int(i)];
    if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2])) {
      issue(UvMeshCode::NonFinitePosition, i);
    }
  }
  if (rep.issues.size() != 0) {
    return;
  }
  litestl::util::Set<uint64_t> edges;
  for (uint32_t l = 0; l < m.loop_count(); l++) {
    const uint32_t b = m.loop_start[int(l)], e = m.loop_start[int(l + 1)];
    for (uint32_t c = b; c < e; c++) {
      edges.add(edge_key(m.corner_vert[int(c)], m.corner_vert[int(c + 1 < e ? c + 1 : b)]));
    }
  }
  for (uint32_t li = 0; li < uint32_t(m.layouts.size()); li++) {
    const UvTestLayout &l = m.layouts[int(li)];
    if (l.name.size() == 0) {
      issue(UvMeshCode::EmptyLayoutName, topo::NONE, li);
    }
    for (uint32_t lj = 0; lj < li; lj++) {
      if (std::string_view(m.layouts[int(lj)].name) == std::string_view(l.name)) {
        issue(UvMeshCode::DuplicateLayoutName, topo::NONE, li);
        break;
      }
    }
    if ((l.uv.size() != 0 && uint32_t(l.uv.size()) != nc) || (l.pin.size() != 0 && uint32_t(l.pin.size()) != nc)) {
      issue(UvMeshCode::BadLayoutSize, topo::NONE, li);
    }
    for (uint32_t s = 0; s < uint32_t(l.seams.size()); s++) {
      const std::array<uint32_t, 2> &pair = l.seams[int(s)];
      if (!edges.contains(edge_key(pair[0], pair[1]))) {
        issue(UvMeshCode::SeamNotAnEdge, s, li);
      }
    }
  }
}

} // namespace uv_mesh_detail

/** Builds @p m into @p out (see the header comment). False, with @p out
 * empty and the reasons in @p rep, if the mesh or the builder fails. */
template <geom::CoordType C>
bool build_complex(const UvTestMesh &m, topo::Complex<C> &out, UvBuildReport &rep, const geom::TileFrame &frame = {})
{
  using namespace uv_mesh_detail;
  namespace util = litestl::util;
  out = topo::Complex<C>();
  rep = UvBuildReport();
  check(m, rep);
  if (rep.issues.size() != 0) {
    return false;
  }

  /* emit */
  const ident::PersistentId r = root();
  const uint32_t np = uint32_t(m.positions.size()), nf = uint32_t(m.polygons.size()), nc = m.corner_count();
  util::Vector<ident::PersistentId> vid, fid;
  topo::Builder<C> b(frame);
  for (uint32_t i = 0; i < np; i++) {
    geom::Point<C> p;
    if (!to_point<C>(m.positions[int(i)], frame, p)) {
      rep.issues.append({UvMeshCode::PositionOutOfRange, i, topo::NONE});
      continue;
    }
    vid.append(ident::derive_generator(r, "v", m.vert_key.size() ? m.vert_key[int(i)] : i));
    b.vertex(vid.last(), p);
  }
  if (rep.issues.size() != 0) {
    return false;
  }
  util::Vector<uint32_t, 8> sizes;
  for (uint32_t p = 0; p < nf; p++) {
    const UvTestPolygon &poly = m.polygons[int(p)];
    sizes.clear();
    for (uint32_t l = poly.first_loop; l < poly.first_loop + poly.loop_count; l++) {
      sizes.append(m.loop_start[int(l + 1)] - m.loop_start[int(l)]);
    }
    const uint32_t c0 = m.loop_start[int(poly.first_loop)];
    const uint32_t c1 = m.loop_start[int(poly.first_loop + poly.loop_count)];
    fid.append(ident::derive_generator(r, "f", m.face_key.size() ? m.face_key[int(p)] : p));
    b.face(fid.last(), std::span<const uint32_t>(m.corner_vert.data() + c0, c1 - c0),
           std::span<const uint32_t>(sizes.data(), sizes.size()), {}, {}, poly.flags);
  }
  topo::BuildPolicy policy;
  policy.allow_projectable_faces = true;
  if (!b.build(out, rep.build, policy)) {
    rep.issues.append({UvMeshCode::Builder, topo::NONE, topo::NONE});
    out = topo::Complex<C>();
    return false;
  }

  /* rows */
  util::Map<ident::PersistentId, uint32_t> vrow, frow;
  out.verts.for_each_live([&](uint32_t v) { vrow.add(out.vert_id(topo::VertRef(v)), v); });
  out.faces.for_each_live([&](uint32_t f) { frow.add(out.face_id(topo::FaceRef(f)), f); });
  rep.vert_of.resize(int(np));
  for (uint32_t i = 0; i < np; i++) {
    rep.vert_of[int(i)] = vrow.lookup(vid[int(i)]);
  }
  rep.face_of.resize(int(nf));
  rep.coedge_of.resize(int(nc));
  util::Vector<uint32_t> at_vert; /* vertex -> coedge of the current face */
  at_vert.resize(int(out.verts.capacity()));
  for (int i = 0; i < at_vert.size(); i++) {
    at_vert[i] = topo::NONE;
  }
  for (uint32_t p = 0; p < nf; p++) {
    const topo::FaceRef f(frow.lookup(fid[int(p)]));
    rep.face_of[int(p)] = f.i;
    out.for_each_loop(f, [&](topo::LoopRef l) {
      out.for_each_coedge(l, [&](topo::CoedgeRef c) { at_vert[int(out.start_vert(c).i)] = c.i; });
    });
    const UvTestPolygon &poly = m.polygons[int(p)];
    for (uint32_t c = m.loop_start[int(poly.first_loop)]; c < m.loop_start[int(poly.first_loop + poly.loop_count)];
         c++)
    {
      const uint32_t v = rep.vert_of[int(m.corner_vert[int(c)])];
      rep.coedge_of[int(c)] = at_vert[int(v)];
      if (at_vert[int(v)] == topo::NONE) {
        rep.issues.append({UvMeshCode::Unmapped, c, topo::NONE});
      }
    }
    out.for_each_loop(f, [&](topo::LoopRef l) {
      out.for_each_coedge(l, [&](topo::CoedgeRef c) { at_vert[int(out.start_vert(c).i)] = topo::NONE; });
    });
  }

  /* layouts: the direct write of P5 on a complex no editor holds yet */
  for (uint32_t li = 0; li < uint32_t(m.layouts.size()) && rep.issues.size() == 0; li++) {
    const UvTestLayout &l = m.layouts[int(li)];
    const std::string_view name(l.name);
    uv::create_layout(out, name);
    auto *coord = uv::find<"coord">(out, name);
    auto *pin = uv::find<"pin">(out, name);
    auto *seam = uv::find<"seam">(out, name);
    for (uint32_t c = 0; c < uint32_t(l.uv.size()); c++) {
      coord->set(rep.coedge_of[int(c)], l.uv[int(c)]);
    }
    for (uint32_t c = 0; c < uint32_t(l.pin.size()); c++) {
      if (l.pin[int(c)]) {
        litestl::attr::set_bool(*pin, rep.coedge_of[int(c)], true);
      }
    }
    for (uint32_t s = 0; s < uint32_t(l.seams.size()); s++) {
      const topo::VertRef a(rep.vert_of[int(l.seams[int(s)][0])]), z(rep.vert_of[int(l.seams[int(s)][1])]);
      topo::EdgeRef found;
      out.for_each_edge_at(a, [&](topo::EdgeRef e) {
        const auto vs = out.edge_verts(e);
        if ((vs[0] == a && vs[1] == z) || (vs[0] == z && vs[1] == a)) {
          found = e;
        }
      });
      if (!found) {
        rep.issues.append({UvMeshCode::SeamNotAnEdge, s, li});
        break;
      }
      litestl::attr::set_bool(*seam, found.i, true);
    }
  }

  /* materials */
  bool any_material = false;
  for (const UvTestPolygon &poly : m.polygons) {
    any_material = any_material || poly.material[0] != 0 || poly.material[1] != 0;
  }
  if (any_material && rep.issues.size() == 0) {
    auto *mat = out.faces.sides().group().template ensure<litestl::attr::Column<uint32_t>>(kUvTestMaterial);
    for (uint32_t p = 0; p < nf; p++) {
      for (uint32_t s = 0; s < 2; s++) {
        mat->set(2 * rep.face_of[int(p)] + s, m.polygons[int(p)].material[s]);
      }
    }
  }

  if (rep.issues.size() != 0) {
    out = topo::Complex<C>();
    return false;
  }
  return true;
}

} // namespace ubertopo::test
