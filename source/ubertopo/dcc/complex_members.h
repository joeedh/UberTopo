#pragma once

/** \file
 * Read-only members of a held complex, for reading a few elements live, by key
 * (forgedcc plan 2026-12-22-script-geometry §3.3).
 *
 * - `ubertopo.Complex`: `name`, the block's; `origin`, the frame's origin,
 *   which positions are relative to; `version`, Complex::version(). The
 *   version moves on every change of any column, undo and redo included (an
 *   undo rewrites rows, which takes a new stamp); only a barrier's undo puts
 *   back the version it had, with its content. Two equal versions of one
 *   complex mean equal content. `edges` is registered with `faces` and `verts`
 *   (complex_api.h).
 * - `ubertopo.Face`: `key`; `loopSizes`, corners per loop, the outer loop first
 *   and then the holes; `vertKeys`, every loop's corners in loop order, in the
 *   order of `loopSizes`; `edgeKeys`, parallel to `vertKeys`: entry i is the
 *   edge from corner i to the next corner of its loop.
 * - `ubertopo.Vertex`: `key`; `edgeKeys`, the edges at the vertex in disk order.
 * - `ubertopo.Edge`: `key`; `vertKeys`, its own start and end (`.e.vs`);
 *   `faceKeys`, one per coedge in radial order, so a face that uses the edge
 *   twice is there twice.
 *
 * Each element reached by key leaves an item in the block (ComplexBlock::item),
 * so these are for a few elements. A walk over many uses the topology view.
 * An item whose element has gone reads empty lists.
 */

#include "ubertopo/dcc/complex_items.h"
#include "ubertopo/geom/predicates.h"
#include "ubertopo/topo/face_skeleton.h"
#include "ubertopo/topo/radial.h"

#include "coredcc/api/struct.h"

namespace ubertopo::dcc {

inline constexpr const char *kEdgeStruct = "ubertopo.Edge";

namespace members_detail {

namespace dd = datapath_detail;

/** The loops of face @p f, its outer loop first, then its holes in their
 * stored order. A face's first stored loop need not be its outer one: the
 * outer loop is found as the validator and the editor find it, as the loop
 * with the face's lexicographically least point along its projection axis. */
template <geom::CoordType C>
litestl::util::Vector<topo::LoopRef, 8> loops_outer_first(const topo::Complex<C> &k, topo::FaceRef f)
{
  litestl::util::Vector<topo::LoopRef, 8> loops;
  k.for_each_loop(f, [&](topo::LoopRef l) { loops.append(l); });
  if (loops.size() < 2) {
    return loops;
  }
  topo::Skeleton<C> sk(k);
  topo::FacePoints<C> fp;
  if (!fp.gather(k, f, sk)) {
    return loops;
  }
  /* the stored axis of a projected face, else the dominant one (edit_detail::face_axis) */
  const int stored = k.face_proj_axis(f);
  const int axis = stored >= 0 ? stored : topo::face_frame<C>(fp.view()).axis;
  if (axis < 0) {
    return loops; /* a degenerate face: no outer loop to tell */
  }
  const uint32_t outer = geom::outer_loop_proj<C>(fp.view(), axis);
  if (outer == 0 || outer >= loops.size()) {
    return loops;
  }
  litestl::util::Vector<topo::LoopRef, 8> out;
  out.append(loops[outer]);
  for (uint32_t i = 0; i < loops.size(); i++) {
    if (i != outer) {
      out.append(loops[i]);
    }
  }
  return out;
}

inline coredcc::PropValue key_value(ident::PersistentId id)
{
  return coredcc::PropValue::ofString(id_key(id));
}

/** A read-only member of an element item, from @p fn(block, row), or @p empty
 * when the element has gone. */
template <geom::CoordType C, typename Fn>
void add_item_member(coredcc::ApiStruct &st, coredcc::PropertyDef def, coredcc::PropValue empty, Fn fn)
{
  coredcc::ValueAccessor a;
  a.get = [fn, empty](const coredcc::PointerRef &self, coredcc::Context &) {
    const ElementItem<C> &it = dd::item_of<C>(self);
    const coredcc::Result<uint32_t> row = dd::row_of(it);
    return row.ok() ? fn(it.block->complex(), *row) : empty;
  };
  st.add(std::move(def).access(coredcc::PropAccess::ReadOnly), std::move(a));
}

/** Every element item has `key`: the ID it was reached by, live or not. */
template <geom::CoordType C> void add_key_member(coredcc::ApiStruct &st)
{
  coredcc::ValueAccessor a;
  a.get = [](const coredcc::PointerRef &self, coredcc::Context &) { return key_value(dd::item_of<C>(self).id); };
  st.add(coredcc::PropertyDef::stringProp("key").access(coredcc::PropAccess::ReadOnly), std::move(a));
}

inline coredcc::PropertyDef key_list_prop(const char *name)
{
  return coredcc::PropertyDef::listProp(name, coredcc::PropertyDef::stringProp("key"));
}

inline coredcc::PropValue empty_list()
{
  return coredcc::PropValue::ofList({});
}

} // namespace members_detail

/** Adds §3.3's members to the face struct. */
template <geom::CoordType C> void add_face_members(coredcc::ApiStruct &face)
{
  namespace md = members_detail;
  using topo::CoedgeRef;
  using topo::FaceRef;
  using topo::LoopRef;
  md::add_key_member<C>(face);
  md::add_item_member<C>(face,
                         coredcc::PropertyDef::listProp("loopSizes", coredcc::PropertyDef::intProp("size")),
                         md::empty_list(),
                         [](const topo::Complex<C> &k, uint32_t row) {
                           litestl::util::Vector<coredcc::PropValue> sizes;
                           for (const LoopRef l : md::loops_outer_first(k, FaceRef(row))) {
                             sizes.append(coredcc::PropValue::ofInt(int64_t(k.loop_size(l))));
                           }
                           return coredcc::PropValue::ofList(std::move(sizes));
                         });
  for (const bool edges : {false, true}) {
    md::add_item_member<C>(face,
                           md::key_list_prop(edges ? "edgeKeys" : "vertKeys"),
                           md::empty_list(),
                           [edges](const topo::Complex<C> &k, uint32_t row) {
                             litestl::util::Vector<coredcc::PropValue> keys;
                             for (const LoopRef l : md::loops_outer_first(k, FaceRef(row))) {
                               k.for_each_coedge(l, [&](CoedgeRef c) {
                                 keys.append(md::key_value(edges ? k.edge_id(k.edge_of(c)) : k.vert_id(k.start_vert(c))));
                               });
                             }
                             return coredcc::PropValue::ofList(std::move(keys));
                           });
  }
}

/** Adds §3.3's members to the vertex struct. */
template <geom::CoordType C> void add_vert_members(coredcc::ApiStruct &vert)
{
  namespace md = members_detail;
  md::add_key_member<C>(vert);
  md::add_item_member<C>(
      vert, md::key_list_prop("edgeKeys"), md::empty_list(), [](const topo::Complex<C> &k, uint32_t row) {
        litestl::util::Vector<coredcc::PropValue> keys;
        k.for_each_edge_at(topo::VertRef(row), [&](topo::EdgeRef e) { keys.append(md::key_value(k.edge_id(e))); });
        return coredcc::PropValue::ofList(std::move(keys));
      });
}

/** The edge struct, `ubertopo.Edge`, with §3.3's members. */
template <geom::CoordType C> coredcc::ApiStruct edge_struct()
{
  namespace md = members_detail;
  coredcc::ApiStruct edge(kEdgeStruct);
  md::add_key_member<C>(edge);
  md::add_item_member<C>(
      edge, md::key_list_prop("vertKeys"), md::empty_list(), [](const topo::Complex<C> &k, uint32_t row) {
        litestl::util::Vector<coredcc::PropValue> keys;
        for (const topo::VertRef v : k.edge_verts(topo::EdgeRef(row))) {
          keys.append(md::key_value(k.vert_id(v)));
        }
        return coredcc::PropValue::ofList(std::move(keys));
      });
  md::add_item_member<C>(
      edge, md::key_list_prop("faceKeys"), md::empty_list(), [](const topo::Complex<C> &k, uint32_t row) {
        litestl::util::Vector<coredcc::PropValue> keys;
        k.for_each_radial(topo::EdgeRef(row),
                          [&](topo::CoedgeRef c) { keys.append(md::key_value(k.face_id(k.face_of(c)))); });
        return coredcc::PropValue::ofList(std::move(keys));
      });
  return edge;
}

/** Adds `name`, `origin` and `version` to the complex struct. `name` is the
 * block's, which a datapath path names it by (`complexes["<name>"]` in
 * forgedcc): a script that has a pointer to a complex, from an object's
 * `data`, gets its path from it. */
template <geom::CoordType C> void add_complex_members(coredcc::ApiStruct &cx)
{
  namespace dd = datapath_detail;
  coredcc::ValueAccessor name;
  name.get = [](const coredcc::PointerRef &self, coredcc::Context &ctx) {
    const coredcc::Library *lib = ctx.library();
    const coredcc::Datablock *d = lib && self.owner.kind == coredcc::OwnerKey::Kind::Block ?
                                      lib->get(lib->find(self.owner.block)) :
                                      nullptr;
    return coredcc::PropValue::ofString(d ? std::string_view(d->name().c_str()) : std::string_view());
  };
  cx.add(coredcc::PropertyDef::stringProp("name").access(coredcc::PropAccess::ReadOnly), std::move(name));
  coredcc::ValueAccessor origin;
  origin.get = [](const coredcc::PointerRef &self, coredcc::Context &) {
    const litestl::math::double3 o = dd::block_of<C>(self).complex().frame.origin;
    return coredcc::PropValue::ofVec3(o[0], o[1], o[2]);
  };
  cx.add(coredcc::PropertyDef::vecProp("origin", 3).access(coredcc::PropAccess::ReadOnly), std::move(origin));
  coredcc::ValueAccessor version;
  version.get = [](const coredcc::PointerRef &self, coredcc::Context &) {
    return coredcc::PropValue::ofInt(int64_t(dd::block_of<C>(self).complex().version()));
  };
  cx.add(coredcc::PropertyDef::intProp("version").access(coredcc::PropAccess::ReadOnly), std::move(version));
}

} // namespace ubertopo::dcc
