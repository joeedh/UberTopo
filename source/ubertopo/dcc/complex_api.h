#pragma once

/** \file
 * The datapath of a held complex (plan 2026-11-30-datapath-undo §3.3.1-§3.3.4).
 *
 * - Structs: `ubertopo.Complex` (the block's data struct) with `faces`,
 *   `verts` and `edges` collections keyed by persistent ID (complex_items.h);
 *   `ubertopo.Face` exposes the custom float column `weight` and, read-only,
 *   what is on each side (`occupancyFront`, `occupancyBack`); `ubertopo.Vertex`
 *   exposes `co`. The read-only members for reading a few elements live (keys,
 *   a face's loops, an edge's faces, `origin`, `version`) are in
 *   complex_members.h; `topology`, the topology as copied columns for walks,
 *   is in complex_views.h.
 * - Keys are exactly 32 lowercase hex digits (the ID's hi then lo word). A
 *   collection item is addressed by ID, never by row, so a path keeps naming
 *   its element after rows are freed and reused, and after undo and redo.
 * - Getters read through const access only (the block's const views and
 *   Editor::find_id). Setters write only inside the block's write scope, through
 *   the EditSession that opened it (§3.3.2); otherwise they refuse.
 * - `setValueUndo` on any member of a complex goes to the block type's handler,
 *   which runs `ubertopo.complex.set`: an EditCommand whose undo and redo are
 *   the journal's, never the setter's (§3.3.3). Calls with one gesture on one
 *   member fold into one undo step, with one journal transaction per call
 *   (§3.3.4).
 *
 * Only C = double: `ubertopo.Complex` is the double complex's block type.
 */

#include "ubertopo/dcc/complex_clearance.h"
#include "ubertopo/dcc/complex_overlaps.h"
#include "ubertopo/dcc/complex_thickness.h"
#include "ubertopo/dcc/complex_drag.h"
#include "ubertopo/dcc/complex_layouts.h"
#include "ubertopo/dcc/complex_make.h"
#include "ubertopo/dcc/complex_columns.h"
#include "ubertopo/dcc/complex_positions.h"
#include "ubertopo/dcc/complex_members.h"
#include "ubertopo/dcc/complex_views.h"
#include "ubertopo/dcc/complex_object.h"
#include "ubertopo/dcc/complex_crossing.h"
#include "ubertopo/dcc/complex_occupancy.h"
#include "ubertopo/dcc/complex_occupancy_at.h"
#include "ubertopo/dcc/complex_ops.h"
#include "ubertopo/dcc/complex_triangulate.h"
#include "ubertopo/dcc/complex_cut_bands.h"
#include "ubertopo/dcc/complex_chamfer.h"
#include "ubertopo/dcc/complex_chamfer_corners.h"
#include "ubertopo/dcc/complex_render.h"
#include "ubertopo/dcc/complex_unwrap.h"
#include "ubertopo/dcc/complex_validate.h"
#include "ubertopo/dcc/complex_spatial.h"
#include "ubertopo/dcc/edit_command.h"
#include "ubertopo/topo/edit/same_values.h"

#include "coredcc/api/resolve.h"
#include "coredcc/base/kit.h"
#include "coredcc/api/struct.h"
#include "coredcc/command/executor.h"
#include "coredcc/command/set_property.h"
#include "coredcc/parse/path.h"
#include "coredcc/scene/builtins.h"
#include "coredcc/scene/object.h"

#include <map>
#include <string>
#include <utility>

namespace ubertopo::dcc {

inline constexpr const char *kComplexStruct = "ubertopo.Complex";
inline constexpr const char *kVertexStruct = "ubertopo.Vertex";
inline constexpr const char *kComplexSetCommand = "ubertopo.complex.set";

/* ---- keys: id_key and parse_id_key are in complex_block.h ---- */

namespace datapath_detail {

/** Calls of the setters, for tests: undo and redo must not call them. */
inline uint64_t setter_calls = 0;

/** The open write scope's editor, or the refusal (§3.3.2). */
template <geom::CoordType C> coredcc::Result<topo::Editor<C> *> scope_editor(const ComplexBlock<C> &b)
{
  const JournalCell<C> &cell = b.journal_cell();
  if (cell.write_open == 0 || !cell.session) {
    return coredcc::Status::error(coredcc::StatusCode::FailedPrecondition,
                                  "a complex is written only through an EditCommand: use setValueUndo");
  }
  return &cell.session->editor();
}

template <geom::CoordType C> coredcc::Status write_status(const ComplexBlock<C> &b, topo::EditCode c)
{
  if (c == topo::EditCode::Ok) {
    return coredcc::Status();
  }
  return edit_status(b.journal_cell().session->who(), c, b.editor().report());
}

} // namespace datapath_detail

/* ---- ubertopo.complex.set ---- */

/** The command behind setValueUndo on a complex member (§3.3.3). Made from an
 * instance by the handler, holding the path, the value, the canonical address
 * and the gesture. Its exec writes in one transaction; undo and redo are the
 * journal's. A member's setter writes nothing when the value is there already,
 * and then this is no undo step. */
struct ComplexSet : EditCommand<double, ComplexSet> {
  static constexpr const char *kLabel = "ubertopo.complex.set";

  coredcc::Path path;
  coredcc::PropValue value;
  coredcc::StableRef ref;
  uint64_t gesture = 0;

  coredcc::Result<coredcc::BlockHandle> target(coredcc::Context &ctx) const
  {
    const coredcc::BlockHandle h = ref.owner.kind == coredcc::OwnerKey::Kind::Block && ctx.library() ?
                                       ctx.library()->find(ref.owner.block) :
                                       coredcc::BlockHandle();
    if (!h) {
      return error(coredcc::StatusCode::NotFound, "no such complex block");
    }
    return h;
  }
  coredcc::Status edit(EditSession<double> &s, coredcc::Context &ctx)
  {
    CDCC_TRY(s.txn_status("set", [&](topo::Editor<double> &) -> coredcc::Status {
      coredcc::Result<coredcc::ResolvedPath> rp = coredcc::resolveForWrite(ctx, path);
      if (!rp.ok()) {
        return rp.status();
      }
      return coredcc::setValue(ctx, *rp, value);
    }));
    ctx.setChangedNothing(s.changed_nothing());
    return coredcc::Status();
  }

  uint64_t foldKey() const
  {
    if (gesture == 0) {
      return 0;
    }
    const uint64_t k = ref.computeHash() ^ (gesture * 0x9E3779B97F4A7C15ull);
    return k == 0 ? 1 : k;
  }
  /** Folds a later call of the same gesture on the same member: its
   * transactions join this command's, if they sit directly above (§3.3.4). */
  bool foldFrom(coredcc::Command next)
  {
    ComplexSet *n = next.as<ComplexSet>();
    if (!n || n->gesture != gesture || !(n->ref == ref)) {
      return false;
    }
    if (!fold_handles_from(*n)) {
      return false;
    }
    value = n->value;
    return true;
  }

  static coredcc::lbt::Struct<ComplexSet> *defineBindings()
  {
    auto *st = new coredcc::lbt::Struct<ComplexSet>("ubertopo::dcc::ComplexSet", sizeof(ComplexSet));
    UBERTOPO_BIND_EDIT_COMMAND(st);
    BIND_STRUCT_METHOD(st, foldKey, MARGS());
    BIND_STRUCT_METHOD(st, foldFrom, MARGS("next"));
    return st;
  }
};

/** The block type's undo handler (§3.3.3). */
inline coredcc::Status complex_set_undo(coredcc::Context &ctx,
                                        const coredcc::ResolvedPath &rp,
                                        const coredcc::Path &path,
                                        const coredcc::PropValue &value,
                                        uint64_t gesture)
{
  /* 1. the block, Live */
  coredcc::Library *lib = ctx.library();
  const coredcc::OwnerKey &owner = rp.canonical.owner;
  const coredcc::BlockHandle h =
      lib && owner.kind == coredcc::OwnerKey::Kind::Block ? lib->find(owner.block) : coredcc::BlockHandle();
  const ComplexBlock<double> *b = h ? complex_block<double>(*lib, h) : nullptr;
  if (!b) {
    return coredcc::Status::error(coredcc::StatusCode::FailedPrecondition,
                                  "ubertopo.complex.set: the complex block isn't live");
  }
  /* 2. inside an EditCommand's transaction: the write joins it, but only from
   * that EditCommand itself. A sub run from its body (one without redo would be
   * run again on redo, with no transaction open) is refused. */
  const JournalCell<double> &cell = b->journal_cell();
  if (cell.write_open > 0) {
    const coredcc::CommandRecord *rec = ctx.executor() ? ctx.executor()->innermost() : nullptr;
    if (!rec || const_cast<coredcc::CommandRecord *>(rec)->command().self() != cell.owner) {
      return coredcc::Status::error(
          coredcc::StatusCode::FailedPrecondition,
          (std::string("ubertopo.complex.set: an edit command's transaction is open on this complex, and '") +
           (rec ? rec->def().name().c_str() : "no command") +
           "' isn't that command: only it may write the complex now")
              .c_str());
    }
    return coredcc::setValue(ctx, rp, value);
  }
  /* 3. its own command */
  const coredcc::CommandDef *def = ctx.runtime().ext<coredcc::CommandRegistry>().find(kComplexSetCommand);
  if (!def) {
    return coredcc::Status::error(coredcc::StatusCode::FailedPrecondition,
                                  "ubertopo.complex.set isn't registered");
  }
  ComplexSet *impl = litestl::alloc::New<ComplexSet>("ubertopo::dcc::ComplexSet");
  impl->path = path;
  impl->value = value;
  impl->ref = rp.canonical;
  impl->gesture = gesture;
  coredcc::Result<coredcc::Owned<coredcc::Command>> cmd =
      coredcc::own<coredcc::Command>(ctx.runtime(), "ubertopo.complex.set#impl", impl);
  if (!cmd.ok()) {
    return cmd.status();
  }
  return coredcc::runUndoable(ctx, *def, std::move(cmd).value(), gesture).status();
}

/* ---- registration ---- */

namespace datapath_detail {

inline coredcc::Status no_undo_free(const coredcc::ApiStruct &st)
{
  for (int i = 0; i < st.memberCount(); i++) {
    if (st.member(i).def().hasAccess(coredcc::PropAccess::NoUndo)) {
      CDCC_ASSERT(false, "a complex member has NoUndo: its writes would skip the journal");
      return coredcc::Status::error(coredcc::StatusCode::Internal,
                                    (std::string(st.name().c_str()) + "." + st.member(i).name() +
                                     " has NoUndo; complex members must not (plan 2026-11-30-datapath-undo §3.3.1)")
                                        .c_str());
    }
  }
  return coredcc::Status();
}

inline coredcc::Status add_struct(coredcc::ApiRegistry &reg, coredcc::ApiStruct st)
{
  CDCC_TRY(no_undo_free(st));
  return reg.add(std::move(st)).status();
}

} // namespace datapath_detail

/** Registers what coredcc asks a complex block for: Spatial, Invalidation and
 * RenderGeometry. They are one adaptor under the block's type name, and coredcc
 * keeps the first binding made under a name, so it must hold every slot: one
 * bound later would be missing, and an optional one without an error. */
template <geom::CoordType C> coredcc::Status register_complex_capabilities(coredcc::Runtime &rt)
{
  const auto bind = [](coredcc::lbt::Struct<ComplexBlock<C>> *st) {
    bind_complex_spatial<C>(st);
    bind_complex_render<C>(st);
  };
  const char *name = complex_type_name<C>();
  CDCC_TRY((coredcc::registerAdaptor<coredcc::Spatial, ComplexBlock<C>>(rt, name, bind)));
  CDCC_TRY((coredcc::registerAdaptor<coredcc::Invalidation, ComplexBlock<C>>(rt, name, bind)));
  return coredcc::registerAdaptor<coredcc::RenderGeometry, ComplexBlock<C>>(rt, name, bind);
}

/** Registers the `ubertopo.Complex` block type with its datapath: the structs, the
 * capabilities, the handler, and every `ubertopo.complex.*` command:
 * - editing members and dragging: `set`, `drag`;
 * - objects and new complexes: `newObject`, `create`, `make`, `box`, `prism`;
 * - vertices and columns: `setPositions`, `listColumns`, `readColumn`, `setColumn`,
 *   `addColumn`;
 * - operators: `extrude`, `cutHole`, `addFace`, `triangulate`,
 *   `cutBands`, `chamfer`;
 * - sheets that may cross each other: `setCrossing`;
 * - occupancy: `setOccupancy`, `setOccupancyAt`;
 * - UV layouts: `unwrap`, `listLayouts`, `renameLayout`, `deleteLayout`;
 * - queries: `clearance`, `thickness`, `thicknessAt`, `chamferCorners`;
 * - the whole complex: `validate`, `contentHash`. */
inline coredcc::Status register_complex(coredcc::Runtime &rt)
{
  namespace dd = datapath_detail;
  using C = double;
  coredcc::ApiRegistry &reg = rt.ext<coredcc::ApiRegistry>();

  coredcc::ApiStruct face(kFaceStruct);
  {
    coredcc::ValueAccessor a;
    a.get = [](const coredcc::PointerRef &self, coredcc::Context &) {
      const ElementItem<C> &it = dd::item_of<C>(self);
      const coredcc::Result<uint32_t> row = dd::row_of(it);
      const auto *col = static_cast<const litestl::attr::Column<float> *>(
          it.block->complex().faces.group().find_any(kFaceWeightColumn));
      return coredcc::PropValue::ofFloat(row.ok() && col ? double(col->get(*row)) : 0.0);
    };
    a.set = [](const coredcc::PointerRef &self, coredcc::Context &, const coredcc::PropValue &v) -> coredcc::Status {
      dd::setter_calls++;
      const ElementItem<C> &it = dd::item_of<C>(self);
      coredcc::Result<topo::Editor<C> *> ed = dd::scope_editor(*it.block);
      if (!ed.ok()) {
        return ed.status();
      }
      const coredcc::Result<uint32_t> row = dd::row_of(it);
      if (!row.ok()) {
        return row.status();
      }
      const int col = it.block->complex().faces.group().index_of(kFaceWeightColumn);
      if (col < 0) {
        return coredcc::Status::error(coredcc::StatusCode::NotFound, "ubertopo.Face: the complex has no weight column");
      }
      const float f = float(v.asFloat());
      const std::span<const uint8_t> bytes(reinterpret_cast<const uint8_t *>(&f), sizeof(f));
      const uint32_t at = *row;
      if (topo::same_values(it.block->complex().faces.group().column(uint32_t(col)), {&at, 1}, bytes)) {
        return coredcc::Status();
      }
      return dd::write_status(*it.block, (*ed)->set_attr(topo::Grp::Faces, at, uint32_t(col), bytes));
    };
    face.add(coredcc::PropertyDef::floatProp("weight"), std::move(a));
    add_face_members<C>(face);
    /* no setter: a write would mark a whole region through one of its faces;
     * ubertopo.complex.setOccupancy says that */
    for (const uint32_t side : {0u, 1u}) {
      coredcc::ValueAccessor o;
      o.get = [side](const coredcc::PointerRef &self, coredcc::Context &) {
        const ElementItem<C> &it = dd::item_of<C>(self);
        const coredcc::Result<uint32_t> row = dd::row_of(it);
        return coredcc::PropValue::ofEnum(
            int64_t(row.ok() ? side_occupancy(it.block->complex(), *row, side) : topo::Occupancy::Unknown));
      };
      face.add(occupancy_prop(side == 0 ? "occupancyFront" : "occupancyBack").access(coredcc::PropAccess::ReadOnly),
               std::move(o));
    }
  }
  coredcc::ApiStruct vert(kVertexStruct);
  {
    coredcc::ValueAccessor a;
    a.get = [](const coredcc::PointerRef &self, coredcc::Context &) {
      const ElementItem<C> &it = dd::item_of<C>(self);
      const coredcc::Result<uint32_t> row = dd::row_of(it);
      double c[3] = {0, 0, 0};
      if (row.ok()) {
        const auto &p = it.block->complex().pos(topo::VertRef(*row));
        for (int i = 0; i < 3; i++) {
          c[i] = p[i];
        }
      }
      return coredcc::PropValue::ofComponents(coredcc::valueTypeFor(coredcc::PropKind::Vec3), c);
    };
    a.set = [](const coredcc::PointerRef &self, coredcc::Context &, const coredcc::PropValue &v) -> coredcc::Status {
      dd::setter_calls++;
      const ElementItem<C> &it = dd::item_of<C>(self);
      coredcc::Result<topo::Editor<C> *> ed = dd::scope_editor(*it.block);
      if (!ed.ok()) {
        return ed.status();
      }
      const coredcc::Result<uint32_t> row = dd::row_of(it);
      if (!row.ok()) {
        return row.status();
      }
      typename topo::Editor<C>::Point p;
      for (int i = 0; i < 3; i++) {
        p[i] = v.component(i);
      }
      /* setPositions with one vertex, so that both have the same rule for bent faces */
      const topo::VertRef vert(*row);
      const std::span<const topo::VertRef> verts(&vert, 1);
      const std::span<const typename topo::Editor<C>::Point> to(&p, 1);
      if (topo::same_positions(it.block->complex(), verts, to)) {
        return coredcc::Status();
      }
      const topo::EditCode c = (*ed)->set_positions(verts, to);
      return c == topo::EditCode::Ok ? coredcc::Status() :
                                       edit_status_at(it.block->journal_cell().session->who(), c, (*ed)->report(),
                                                      it.block->complex(), {.unbend = kUnbendCo});
    };
    vert.add(coredcc::PropertyDef::vecProp("co", 3), std::move(a));
    add_vert_members<C>(vert);
  }
  coredcc::ApiStruct edge = edge_struct<C>();
  coredcc::ApiStruct cx(kComplexStruct);
  /* so core.object.new takes a complex as an object's data */
  cx.parent(coredcc::StructId::of(coredcc::kObjectDataStruct));
  cx.addCollection(coredcc::PropertyDef::collectionProp("faces", coredcc::StructId::of(kFaceStruct)),
                   dd::collection<C>(topo::Grp::Faces, kFaceStruct));
  cx.addCollection(coredcc::PropertyDef::collectionProp("verts", coredcc::StructId::of(kVertexStruct)),
                   dd::collection<C>(topo::Grp::Verts, kVertexStruct));
  cx.addCollection(coredcc::PropertyDef::collectionProp("edges", coredcc::StructId::of(kEdgeStruct)),
                   dd::collection<C>(topo::Grp::Edges, kEdgeStruct));
  add_complex_members<C>(cx);
  add_topology_pointer(cx);

  CDCC_TRY(dd::add_struct(reg, std::move(face)));
  CDCC_TRY(dd::add_struct(reg, std::move(vert)));
  CDCC_TRY(dd::add_struct(reg, std::move(edge)));
  CDCC_TRY(dd::add_struct(reg, topology_struct()));
  CDCC_TRY(dd::add_struct(reg, std::move(cx)));
  CDCC_TRY(coredcc::addNativeCommand<ComplexSet>(
               rt, coredcc::CommandDef(kComplexSetCommand).uiName("Set Complex Property").flags(coredcc::CommandFlags::Private))
               .status());
  if (coredcc::Status s = register_complex_capabilities<C>(rt); !s.ok()) {
    return s;
  }
  CDCC_TRY(register_complex_object<C>(rt));
  CDCC_TRY(register_complex_make<C>(rt));
  CDCC_TRY(register_complex_positions<C>(rt));
  CDCC_TRY(register_complex_columns<C>(rt));
  CDCC_TRY(register_complex_ops<C>(rt));
  CDCC_TRY(register_complex_triangulate<C>(rt));
  CDCC_TRY(register_complex_cut_bands<C>(rt));
  CDCC_TRY(register_complex_chamfer<C>(rt));
  CDCC_TRY(register_complex_chamfer_corners<C>(rt));
  CDCC_TRY(register_complex_crossing<C>(rt));
  CDCC_TRY(register_complex_drag(rt));
  CDCC_TRY(register_complex_occupancy(rt));
  CDCC_TRY(register_complex_occupancy_at(rt));
  CDCC_TRY(register_complex_unwrap(rt));
  CDCC_TRY(register_complex_layouts(rt));
  CDCC_TRY(register_complex_clearance(rt));
  CDCC_TRY(register_complex_overlaps(rt));
  CDCC_TRY(register_complex_thickness(rt));
  CDCC_TRY(register_complex_validate<C>(rt));
  return register_complex_type<C>(rt, coredcc::StructId::of(kComplexStruct), complex_set_undo);
}

/** UberTopo as a coredcc kit: id `ubertopo`, version 1, registering what
 * register_complex does. A host loads it with `rt.kits().add(ubertopo_kit())`;
 * kits that need UberTopo name it with `.dependency("ubertopo", 1)`. */
inline coredcc::KitDef ubertopo_kit()
{
  coredcc::KitDef def("ubertopo");
  def.version(1)
      .uiName("UberTopo")
      .description("The UberTopo complex block: its datapath, Spatial, edit commands and newObject")
      .registerFn([](coredcc::Runtime &rt) { return register_complex(rt); });
  return def;
}

/** The PointerRef of a complex block's data, for a datapath root; null for a
 * block that isn't Live or isn't a complex. */
inline coredcc::PointerRef complex_ref(const coredcc::Library &lib, coredcc::BlockHandle h)
{
  const coredcc::Datablock *d = lib.get(h);
  if (!d || !d->clientData() || d->type() != complex_type<double>()) {
    return coredcc::PointerRef();
  }
  return coredcc::PointerRef{d->clientData(), coredcc::StructId::of(kComplexStruct), coredcc::OwnerKey::ofBlock(d->id())};
}

} // namespace ubertopo::dcc
