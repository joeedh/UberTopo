#pragma once

/** \file
 * A held complex's topology as copied columns, for walks by script (forgedcc
 * plan 2026-12-22-script-geometry §3.4): `<complex>.topology`, the struct
 * `ubertopo.Topology`.
 *
 * - Every member is read-only. A column is Bytes, little-endian, one entry a
 *   row in row order, dead rows included: `vertLive` and the others say which
 *   rows are live. Each column is its own member, so a walk loads only what it
 *   reads.
 * - IDs are 16 bytes: the high word big-endian, then the low word big-endian,
 *   so the bytes in order are the key's 32 hex digits.
 * - Links are row numbers (`uint32`, NONE = 0xffffffff), as UberTopo stores
 *   them (topo/schema.h). `edgeDisk` packs an edge and a slot as UberTopo
 *   does: edge `p >> 1`, slot `p & 1`. `faceRegion`, `faceShell` and
 *   `faceShellNext` hold both sides, front then back.
 * - `faceOuterLoop` is the row of each face's outer loop, which need not be its
 *   first (complex_members.h, loops_outer_first).
 * - A column over one Bytes value's cap (64 MiB) reads as Undefined: a getter
 *   can't return an error, and its members are Optional. A script checks the
 *   size first from the row counts.
 * - Rows mean nothing outside the view they came from: an edit may free and
 *   reuse them. `version` says which content the columns are of.
 *
 * Only C = double, as the rest of the datapath.
 */

#include "ubertopo/dcc/complex_members.h"

#include "coredcc/api/struct.h"
#include "coredcc/props/value.h"

#include <cstring>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace ubertopo::dcc {

inline constexpr const char *kTopologyStruct = "ubertopo.Topology";

namespace views_detail {

using K = topo::Complex<double>;

inline void put_u32(uint8_t *d, uint32_t v)
{
  for (int i = 0; i < 4; i++) {
    d[i] = uint8_t(v >> (8 * i));
  }
}
inline void put_u64_be(uint8_t *d, uint64_t v)
{
  for (int i = 0; i < 8; i++) {
    d[i] = uint8_t(v >> (8 * (7 - i)));
  }
}
inline void put_f64(uint8_t *d, double v)
{
  uint64_t bits;
  std::memcpy(&bits, &v, sizeof(bits));
  for (int i = 0; i < 8; i++) {
    d[i] = uint8_t(bits >> (8 * i));
  }
}
inline void put_id(uint8_t *d, ident::PersistentId id)
{
  put_u64_be(d, id.hi);
  put_u64_be(d + 8, id.lo);
}

/** Which domain a column's rows are of. */
enum class Rows : uint8_t { Verts, Edges, Coedges, Loops, Faces };

inline uint32_t rows(const K &k, Rows r)
{
  switch (r) {
    case Rows::Verts:
      return k.verts.capacity();
    case Rows::Edges:
      return k.edges.capacity();
    case Rows::Coedges:
      return k.coedges.capacity();
    case Rows::Loops:
      return k.loops.capacity();
    case Rows::Faces:
      return k.faces.capacity();
  }
  return 0;
}

/** One column of the view: its member's name, its rows, its bytes a row, and
 * the writer of one row. */
struct Column {
  const char *name;
  Rows rows;
  uint32_t bytes;
  void (*write)(const K &k, uint32_t row, uint8_t *out);
};

template <litestl::util::StrLiteral Name, class D> void write_link(const D &dom, uint32_t row, uint8_t *out)
{
  put_u32(out, dom.template get<Name>()[row]);
}
template <litestl::util::StrLiteral Name, size_t N, class D> void write_links(const D &dom, uint32_t row, uint8_t *out)
{
  const auto &v = dom.template get<Name>()[row];
  for (size_t i = 0; i < N; i++) {
    put_u32(out + 4 * i, v[i]);
  }
}

/** Every column, in the order the struct lists them. */
inline std::span<const Column> columns()
{
  using topo::FaceRef;
  static const Column table[] = {
      {"vertLive", Rows::Verts, 1, [](const K &k, uint32_t r, uint8_t *o) { *o = k.verts.live(r) ? 1 : 0; }},
      {"vertEdge", Rows::Verts, 4, [](const K &k, uint32_t r, uint8_t *o) { write_link<".v.e">(k.verts, r, o); }},
      {"vertPositions",
       Rows::Verts,
       24,
       [](const K &k, uint32_t r, uint8_t *o) {
         const auto &p = k.verts.template get<"pos">()[r];
         for (int i = 0; i < 3; i++) {
           put_f64(o + 8 * i, double(p[i]));
         }
       }},
      {"vertIds", Rows::Verts, 16, [](const K &k, uint32_t r, uint8_t *o) { put_id(o, k.verts.template get<".id">()[r]); }},

      {"edgeLive", Rows::Edges, 1, [](const K &k, uint32_t r, uint8_t *o) { *o = k.edges.live(r) ? 1 : 0; }},
      {"edgeVerts", Rows::Edges, 8, [](const K &k, uint32_t r, uint8_t *o) { write_links<".e.vs", 2>(k.edges, r, o); }},
      {"edgeDisk", Rows::Edges, 16, [](const K &k, uint32_t r, uint8_t *o) { write_links<".e.disk", 4>(k.edges, r, o); }},
      {"edgeCoedge", Rows::Edges, 4, [](const K &k, uint32_t r, uint8_t *o) { write_link<".e.c">(k.edges, r, o); }},
      {"edgeIds", Rows::Edges, 16, [](const K &k, uint32_t r, uint8_t *o) { put_id(o, k.edges.get<".id">()[r]); }},

      {"coedgeLive", Rows::Coedges, 1, [](const K &k, uint32_t r, uint8_t *o) { *o = k.coedges.live(r) ? 1 : 0; }},
      {"coedgeEdge", Rows::Coedges, 4, [](const K &k, uint32_t r, uint8_t *o) { write_link<".c.e">(k.coedges, r, o); }},
      {"coedgeVert", Rows::Coedges, 4, [](const K &k, uint32_t r, uint8_t *o) { write_link<".c.v">(k.coedges, r, o); }},
      {"coedgeLoop", Rows::Coedges, 4, [](const K &k, uint32_t r, uint8_t *o) { write_link<".c.l">(k.coedges, r, o); }},
      {"coedgeNext", Rows::Coedges, 4, [](const K &k, uint32_t r, uint8_t *o) { write_link<".c.next">(k.coedges, r, o); }},
      {"coedgePrev", Rows::Coedges, 4, [](const K &k, uint32_t r, uint8_t *o) { write_link<".c.prev">(k.coedges, r, o); }},
      {"coedgeRadialNext",
       Rows::Coedges,
       4,
       [](const K &k, uint32_t r, uint8_t *o) { write_link<".c.radial_next">(k.coedges, r, o); }},
      {"coedgeRadialPrev",
       Rows::Coedges,
       4,
       [](const K &k, uint32_t r, uint8_t *o) { write_link<".c.radial_prev">(k.coedges, r, o); }},
      {"coedgeFlags", Rows::Coedges, 1, [](const K &k, uint32_t r, uint8_t *o) { *o = k.coedges.get<".c.flags">()[r]; }},

      {"loopLive", Rows::Loops, 1, [](const K &k, uint32_t r, uint8_t *o) { *o = k.loops.live(r) ? 1 : 0; }},
      {"loopCoedge", Rows::Loops, 4, [](const K &k, uint32_t r, uint8_t *o) { write_link<".l.c">(k.loops, r, o); }},
      {"loopFace", Rows::Loops, 4, [](const K &k, uint32_t r, uint8_t *o) { write_link<".l.f">(k.loops, r, o); }},
      {"loopNext", Rows::Loops, 4, [](const K &k, uint32_t r, uint8_t *o) { write_link<".l.next">(k.loops, r, o); }},
      {"loopSize", Rows::Loops, 4, [](const K &k, uint32_t r, uint8_t *o) { write_link<".l.size">(k.loops, r, o); }},
      {"loopIds", Rows::Loops, 16, [](const K &k, uint32_t r, uint8_t *o) { put_id(o, k.loops.get<".id">()[r]); }},

      {"faceLive", Rows::Faces, 1, [](const K &k, uint32_t r, uint8_t *o) { *o = k.faces.live(r) ? 1 : 0; }},
      {"faceLoop", Rows::Faces, 4, [](const K &k, uint32_t r, uint8_t *o) { write_link<".f.l">(k.faces, r, o); }},
      {"faceOuterLoop",
       Rows::Faces,
       4,
       [](const K &k, uint32_t r, uint8_t *o) {
         if (!k.faces.live(r)) {
           put_u32(o, topo::NONE);
           return;
         }
         const auto loops = members_detail::loops_outer_first(k, FaceRef(r));
         put_u32(o, loops.size() == 0 ? topo::NONE : loops[0].i);
       }},
      {"faceRegion", Rows::Faces, 8, [](const K &k, uint32_t r, uint8_t *o) { write_links<".f.region", 2>(k.faces, r, o); }},
      {"faceShell", Rows::Faces, 8, [](const K &k, uint32_t r, uint8_t *o) { write_links<".f.shell", 2>(k.faces, r, o); }},
      {"faceShellNext",
       Rows::Faces,
       8,
       [](const K &k, uint32_t r, uint8_t *o) {
         for (uint32_t side = 0; side < 2; side++) {
           put_u32(o + 4 * side, k.faces.sides().get<".fs.shell_next">()[topo::face_side_index(FaceRef(r), side)]);
         }
       }},
      {"faceFlags", Rows::Faces, 1, [](const K &k, uint32_t r, uint8_t *o) { *o = k.faces.get<".f.flags">()[r]; }},
      {"faceIds", Rows::Faces, 16, [](const K &k, uint32_t r, uint8_t *o) { put_id(o, k.faces.get<".id">()[r]); }},
  };
  return table;
}

inline const Column *find_column(std::string_view name)
{
  for (const Column &c : columns()) {
    if (name == c.name) {
      return &c;
    }
  }
  return nullptr;
}

} // namespace views_detail

/** The bytes of view column @p name of @p k, or nothing when it is over
 * @p cap bytes or isn't a column. The datapath passes coredcc's cap on one
 * Bytes value; a test passes a small one. */
inline std::optional<std::vector<uint8_t>>
topology_column(const topo::Complex<double> &k, std::string_view name, uint64_t cap)
{
  const views_detail::Column *c = views_detail::find_column(name);
  if (!c) {
    return std::nullopt;
  }
  const uint32_t n = views_detail::rows(k, c->rows);
  if (uint64_t(n) * c->bytes > cap) {
    return std::nullopt;
  }
  std::vector<uint8_t> out(size_t(n) * c->bytes);
  for (uint32_t r = 0; r < n; r++) {
    c->write(k, r, out.data() + size_t(r) * c->bytes);
  }
  return out;
}

/** The struct `ubertopo.Topology`: `version`, the row counts and every column. */
inline coredcc::ApiStruct topology_struct()
{
  namespace vd = views_detail;
  namespace dd = datapath_detail;
  coredcc::ApiStruct st(kTopologyStruct);
  st.description("A complex's topology as copied columns, in row order, dead rows included");
  coredcc::ValueAccessor version;
  version.get = [](const coredcc::PointerRef &self, coredcc::Context &) {
    return coredcc::PropValue::ofInt(int64_t(dd::block_of<double>(self).complex().version()));
  };
  st.add(coredcc::PropertyDef::intProp("version").access(coredcc::PropAccess::ReadOnly), std::move(version));
  const std::pair<const char *, vd::Rows> counts[] = {{"vertRows", vd::Rows::Verts},
                                                      {"edgeRows", vd::Rows::Edges},
                                                      {"coedgeRows", vd::Rows::Coedges},
                                                      {"loopRows", vd::Rows::Loops},
                                                      {"faceRows", vd::Rows::Faces}};
  for (const auto &count : counts) {
    const vd::Rows r = count.second;
    coredcc::ValueAccessor a;
    a.get = [r](const coredcc::PointerRef &self, coredcc::Context &) {
      return coredcc::PropValue::ofInt(int64_t(vd::rows(dd::block_of<double>(self).complex(), r)));
    };
    st.add(coredcc::PropertyDef::intProp(count.first).access(coredcc::PropAccess::ReadOnly), std::move(a));
  }
  for (const vd::Column &c : vd::columns()) {
    coredcc::ValueAccessor a;
    const char *name = c.name;
    a.get = [name](const coredcc::PointerRef &self, coredcc::Context &) {
      std::optional<std::vector<uint8_t>> bytes =
          topology_column(dd::block_of<double>(self).complex(), name, coredcc::kBytesMaxSize);
      if (!bytes) {
        return coredcc::PropValue();
      }
      coredcc::Result<coredcc::PropValue> v = coredcc::PropValue::makeBytes(*bytes);
      return v.ok() ? *std::move(v) : coredcc::PropValue();
    };
    st.add(coredcc::PropertyDef::bytesProp(name).access(coredcc::PropAccess::ReadOnly).access(coredcc::PropAccess::Optional),
           std::move(a));
  }
  return st;
}

/** Adds the pointer `topology` to the complex struct: the view of the same
 * block, a fixed pointer inside its owner. */
inline void add_topology_pointer(coredcc::ApiStruct &cx)
{
  coredcc::PointerAccessor p;
  p.target = coredcc::StructId::of(kTopologyStruct);
  p.get = [](const coredcc::PointerRef &self, coredcc::Context &) {
    return coredcc::PointerRef{self.data, coredcc::StructId::of(kTopologyStruct), coredcc::OwnerKey()};
  };
  cx.addPointer(coredcc::PropertyDef::pointerProp("topology", coredcc::StructId::of(kTopologyStruct))
                    .access(coredcc::PropAccess::ReadOnly),
                std::move(p));
}

} // namespace ubertopo::dcc
