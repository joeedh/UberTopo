#pragma once

/** \file
 * coredcc's RenderGeometry for `ubertopo.Complex` blocks (plan
 * 2026-12-20-b3-render-geometry), and three functions for what it has no place
 * for: which face a number is, the regions on a face's sides, and what was
 * drawn.
 *
 * - Triangles are T(f) of the block's one TessCache (ComplexBlock::tess), laid
 *   out by topo/face_mesh.h: each face has its own vertices.
 * - Positions are in the block's own space, as Spatial's are.
 * - `normal`: one for a whole face, or one per vertex on a face with a surface.
 *   Made from doubles: from the float positions, a thin triangle far from the
 *   origin would tilt a flat wall's shading.
 * - `face`: the face's row, or -1 past coredcc's largest number.
 * - `uv:<layout>`: 0, 0 all over a face that uv::face_uvs says lacks UVs.
 *   A bare `uv` isn't answered, because every layout has a name.
 * - The version is the complex's. There is no `changes` slot yet (stage 2).
 *
 * Everything here runs on the block's owning thread, and changes nothing the
 * document can see. */

#include "ubertopo/dcc/complex_block.h"
#include "ubertopo/topo/face_mesh.h"
#include "ubertopo/topo/occupancy.h"
#include "ubertopo/topo/regions.h"
#include "ubertopo/uv/face_uvs.h"

#include "coredcc/base/iface/registry.h"
#include "coredcc/lib/library.h"
#include "coredcc/scene/render_geometry.h"

#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace ubertopo::dcc {

/** The number `face` gives the vertices of face row @p f. */
inline float render_face_number(uint32_t f)
{
  return f <= uint32_t(coredcc::kGeometryMaxFace) ? float(f) : -1.0f;
}

/** OutOfRange, naming the sizes, if coredcc can't take this many. */
inline coredcc::Status render_sizes_ok(uint64_t vertices, uint64_t indices)
{
  if (vertices <= coredcc::kGeometryMaxVertices && indices <= coredcc::kGeometryMaxIndices) {
    return coredcc::Status();
  }
  return coredcc::Status::error(coredcc::StatusCode::OutOfRange,
                                ("ubertopo.Complex: too large to draw: " + std::to_string(vertices) + " vertices and " +
                                 std::to_string(indices) + " indices")
                                    .c_str());
}

namespace render_detail {

using coredcc::Status;
using litestl::math::double3;

template <geom::CoordType C>
void write_normals(const topo::TessCache<C> &cache, const topo::FaceMesh &mesh, std::span<float> out)
{
  litestl::util::Vector<double3> corners;
  size_t w = 0;
  for (const topo::FaceMeshPart &p : mesh.parts) {
    const topo::TessFace<C> e = cache.face(p.face);
    const bool bends = e.status == topo::TessFaceStatus::Surfaced;
    if (bends) {
      topo::corner_normals(e, p.normal, corners);
    }
    for (size_t i = 0; i < e.pts.size(); i++) {
      const double3 &n = bends ? corners[i] : p.normal;
      for (int j = 0; j < 3; j++) {
        out[w++] = float(n[j]);
      }
    }
  }
}

template <geom::CoordType C>
void write_uvs(const topo::TessCache<C> &cache,
               const topo::FaceMesh &mesh,
               const uv::LayoutView &layout,
               std::span<float> out)
{
  size_t w = 0;
  for (const topo::FaceMeshPart &p : mesh.parts) {
    const topo::TessFace<C> e = cache.face(p.face);
    const bool all = uv::face_uvs(e, layout) == uv::FaceUvs::All;
    for (size_t i = 0; i < e.pts.size(); i++) {
      const uv::float2 v = all ? layout.uv(e.coedges[i]) : uv::float2(0.0f, 0.0f);
      out[w++] = v[0];
      out[w++] = v[1];
    }
  }
}

template <geom::CoordType C> double version(const ComplexBlock<C> &b)
{
  return double(b.complex().version());
}

template <geom::CoordType C> Status fill(const ComplexBlock<C> &b, coredcc::GeometrySink &sink)
{
  const topo::Complex<C> &k = b.complex();
  const topo::TessCache<C> &cache = b.tess();
  topo::FaceMesh mesh;
  topo::face_mesh(cache, mesh);
  CDCC_TRY(render_sizes_ok(mesh.vertices, mesh.indices));
  const uint32_t vertices = uint32_t(mesh.vertices), indices = uint32_t(mesh.indices);
  CDCC_TRY(sink.begin(vertices, indices));
  sink.setSkipped(mesh.skipped);
  sink.setApproximated(mesh.approximated);
  if (vertices == 0) {
    return Status();
  }
  /* an empty span is a run the sink refused: it remembers why, and fails the
   * caller's update */
  const auto refused = [] {
    return Status::error(coredcc::StatusCode::Internal, "ubertopo.Complex: the geometry sink refused a run");
  };
  const std::span<float> pos = sink.positionsOut(0, vertices);
  const std::span<uint32_t> idx = sink.indicesOut(0, indices);
  if (pos.empty() || idx.empty()) {
    return refused();
  }
  size_t wp = 0, wi = 0;
  for (const topo::FaceMeshPart &p : mesh.parts) {
    const topo::TessFace<C> e = cache.face(p.face);
    for (const geom::Point<C> &q : e.pts) {
      const double3 d = geom::to_double3<C>(q);
      for (int j = 0; j < 3; j++) {
        pos[wp++] = float(d[j]);
      }
    }
    for (const geom::Triangle &t : e.tris) {
      for (int j = 0; j < 3; j++) {
        idx[wi++] = p.first_vertex + uint32_t(t[j]);
      }
    }
  }
  for (int a = 0; a < sink.attributeCount(); a++) {
    const coredcc::GeometryName name = coredcc::parseGeometryName(sink.attributeName(a));
    uv::LayoutView layout;
    if (name.role == coredcc::GeometryRole::Uv && !name.set.empty()) {
      layout = uv::LayoutView::of(k, name.set);
    }
    const bool normal = name.role == coredcc::GeometryRole::Normal && name.set.empty();
    const bool face = name.role == coredcc::GeometryRole::Face;
    if (!normal && !face && !layout) {
      continue; /* not ours: coredcc fills it */
    }
    const std::span<float> out = sink.attributeOut(a, 0, vertices);
    if (out.empty()) {
      return refused();
    }
    if (normal) {
      write_normals(cache, mesh, out);
    }
    else if (layout) {
      write_uvs(cache, mesh, layout, out);
    }
    else {
      size_t w = 0;
      for (const topo::FaceMeshPart &p : mesh.parts) {
        const float number = render_face_number(p.face);
        for (size_t n = cache.face(p.face).pts.size(); n > 0; n--) {
          out[w++] = number;
        }
      }
    }
  }
  return Status();
}

/* Adaptor functions with the exact signatures BIND_ADAPTOR_METHOD takes. */
template <geom::CoordType C> struct Slots {
  static double version(const ComplexBlock<C> &b)
  {
    return render_detail::version(b);
  }
  static Status fill(const ComplexBlock<C> &b, coredcc::GeometrySink &sink)
  {
    return render_detail::fill(b, sink);
  }
};

} // namespace render_detail

/** Adds RenderGeometry's slots to the block type's one adaptor
 * (register_complex_capabilities, complex_api.h). */
template <geom::CoordType C> void bind_complex_render(coredcc::lbt::Struct<ComplexBlock<C>> *st)
{
  using S = render_detail::Slots<C>;
  BIND_ADAPTOR_METHOD(st, version, S::version, MARGS());
  BIND_ADAPTOR_METHOD(st, fill, S::fill, MARGS("sink"));
}

/* ---- beside the capability ---- */

/** The face that @p number means in the mesh of version @p version (what the
 * block's RenderGeometry gave): a reference to `faces["<id>"]`. Null if the
 * block's version has moved since, because another face may have taken the row,
 * and for a number that is no live face's. */
inline coredcc::StableRef
render_face_ref(const coredcc::Library &lib, coredcc::BlockHandle h, double version, float number)
{
  const ComplexBlock<double> *b = complex_block<double>(lib, h);
  if (!b || render_detail::version(*b) != version || !(number >= 0.0f && number <= coredcc::kGeometryMaxFace)) {
    return coredcc::StableRef();
  }
  const uint32_t f = uint32_t(number);
  if (float(f) != number || !b->complex().faces.live(f)) {
    return coredcc::StableRef();
  }
  coredcc::StableRef ref;
  ref.owner = coredcc::OwnerKey::ofBlock(lib.get(h)->id());
  ref.key.append(coredcc::KeySegment::member("faces"));
  ref.key.append(coredcc::KeySegment::stringKey(id_key(b->complex().face_id(topo::FaceRef(f)))));
  ref.type = coredcc::StructId::of(kFaceStruct);
  return ref;
}

/** The regions a complex's faces bound, for a renderer that cuts it open. */
struct RenderSpaces {
  enum class State : uint8_t {
    NotStated, /* nothing says which regions are solid or empty; the lists are empty */
    Lost,      /* something does, but the regions can't be built; the lists are empty */
    Known,
  };
  State state = State::NotStated;
  /** By region row. */
  litestl::util::Vector<topo::Occupancy> occupancy;
  /** Two region rows for each face number: behind the face, then in front of
   * it. NONE for a number that is no live face's. A face without a number (-1)
   * isn't here. */
  litestl::util::Vector<uint32_t> sides;
};

/** O(1) when nothing is stated. Dirty regions are built on a copy of the
 * complex, which costs far more than the lists. */
inline RenderSpaces render_spaces(const ComplexBlock<double> &b)
{
  RenderSpaces out;
  const topo::Complex<double> &k = b.complex();
  if (!topo::occupancy_column(k)) {
    return out;
  }
  std::optional<topo::Complex<double>> rebuilt;
  if (k.regions_dirty) {
    rebuilt.emplace(k);
    topo::RegionReport report;
    if (!topo::build_regions(*rebuilt, report)) {
      out.state = RenderSpaces::State::Lost;
      return out;
    }
  }
  const topo::Complex<double> &s = rebuilt ? *rebuilt : k;
  out.state = RenderSpaces::State::Known;
  for (uint32_t r = 0; r < uint32_t(s.regions.capacity()); r++) {
    out.occupancy.append(topo::occupancy(s, topo::RegionRef(r)));
  }
  for (uint32_t f = 0; f < uint32_t(s.faces.capacity()) && render_face_number(f) >= 0.0f; f++) {
    const bool live = s.faces.live(f);
    out.sides.append(live ? s.region(topo::FaceRef(f), topo::BACK).i : topo::NONE);
    out.sides.append(live ? s.region(topo::FaceRef(f), topo::FRONT).i : topo::NONE);
  }
  return out;
}

/** What a fill draws, for a host's warnings. */
struct RenderReport {
  uint32_t drawn = 0;
  uint32_t skipped = 0;      /* no triangles, or no normal */
  uint32_t approximated = 0; /* T(f) stands in for a curved face */
  uint32_t unnumbered = 0;   /* drawn, with `face` -1 */
  /** Whether the layout asked about exists; the counts below are 0 if not.
   * uv::layouts lists those that do. */
  bool layout_found = false;
  uint32_t uv_unset = 0; /* drawn with 0, 0: a corner has no UV */
  uint32_t uv_inner = 0; /* drawn with 0, 0: a point on a curved edge or inside the face */
};

/** @p layout may be empty: then only the first counts. */
inline RenderReport render_report(const ComplexBlock<double> &b, std::string_view layout)
{
  RenderReport out;
  const topo::TessCache<double> &cache = b.tess();
  topo::FaceMesh mesh;
  topo::face_mesh(cache, mesh);
  const uv::LayoutView v = layout.empty() ? uv::LayoutView() : uv::LayoutView::of(b.complex(), layout);
  out.drawn = uint32_t(mesh.parts.size());
  out.skipped = mesh.skipped;
  out.approximated = mesh.approximated;
  out.layout_found = bool(v);
  for (const topo::FaceMeshPart &p : mesh.parts) {
    out.unnumbered += render_face_number(p.face) < 0.0f ? 1 : 0;
    if (v) {
      const uv::FaceUvs u = uv::face_uvs(cache.face(p.face), v);
      out.uv_unset += u == uv::FaceUvs::Unset ? 1 : 0;
      out.uv_inner += u == uv::FaceUvs::Inner ? 1 : 0;
    }
  }
  return out;
}

} // namespace ubertopo::dcc
