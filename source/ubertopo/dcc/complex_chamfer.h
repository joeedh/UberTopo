#pragma once

/** \file
 * `ubertopo.complex.chamfer`: chamfers straight edges between flat faces (docs/plans/2026-12-30-chamfers/stage-4.md). The
 * operator is ops/chamfer/chamfer.h. This command reads and checks the inputs (chamfer_inputs.h), calls it, and reports what
 * was made.
 *
 * - All or nothing, and one undo step.
 * - `canRun` refuses what can be told without planning, because a tool asks it often. What only the operator can tell, such as
 *   an edge that is too short, is refused by the run.
 * - Running the command again with CommandExecutor::rerunHead() is how a distance is dragged. `expectVersion` has to be left
 *   out for that.
 * - Regions: every chamfer leaves them dirty, so the command rebuilds them. What is solid stays so.
 * - UV layouts: islands that were apart stay apart. New edges become seams where that is needed (uv/keep_islands.h), in a
 *   transaction of its own. Without layouts nothing is read and nothing is added. The command never adds a column.
 */

#include "ubertopo/dcc/chamfer_inputs.h"
#include "ubertopo/dcc/edit_command.h"
#include "ubertopo/uv/keep_islands.h"

#include <algorithm>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace ubertopo::dcc {

inline constexpr const char *kComplexChamferCommand = "ubertopo.complex.chamfer";

template <geom::CoordType C> struct ComplexChamfer : EditCommand<C, ComplexChamfer<C>> {
  using Base = EditCommand<C, ComplexChamfer<C>>;
  static constexpr const char *kLabel = kComplexChamferCommand;

  coredcc::Result<coredcc::BlockHandle> target(coredcc::Context &ctx) const
  {
    return Base::block_input(ctx);
  }

  coredcc::Status canRun(coredcc::Context &ctx) const
  {
    CDCC_TRY(Base::canRun(ctx));
    ChamferInputs<C> in;
    return read(ctx, in);
  }

  coredcc::Status edit(EditSession<C> &s, coredcc::Context &ctx)
  {
    ChamferInputs<C> in;
    CDCC_TRY(read(ctx, in));
    /* Not inside s.txn(): the operator validates when its own transaction commits, and tries again with other corners if that
     * fails. In an outer transaction only the outer commit would validate. */
    ops::ChamferResult r;
    const ops::ChamferInput input = in.input();
    const litestl::util::Vector<uv::Islands> islands = islands_around(s.complex(), input.edges);
    const topo::Journal<C> &journal = complex_block<C>(*ctx.library(), *target(ctx))->journal_cell().journal;
    const uint32_t before = journal.undo_count();
    if (const topo::EditCode c = ops::chamfer<C>(s.editor(), input, r); c != topo::EditCode::Ok) {
      const bool edited = r.refusal == ops::ChamferRefusal::Edit;
      return chamfer_detail::refusal(kLabel, r, edited && crosses(c, s.editor().report()));
    }
    /* It is one transaction. Should the command ever need several transactions, undo would only be correct if the block took over every one of them. */
    if (journal.undo_count() <= before) {
      return this->error(coredcc::StatusCode::Internal, "the chamfer is missing in the journal");
    }
    for (uint32_t i = before; i < journal.undo_count(); i++) {
      s.adopt(journal.txn(i).id);
    }
    if (s.complex().regions_dirty) {
      const coredcc::Status st = s.rebuild_regions();
      if (!st.ok() && s.editor().report().code == topo::EditCode::RegionsFailed) {
        return this->error(coredcc::StatusCode::FailedPrecondition,
                           "with the chamfers it can't be told which side of the mesh is solid. The mesh is too far from its "
                           "origin for its size: move its vertices closer to the origin first");
      }
      CDCC_TRY(st);
    }
    uv::KeptIslands kept;
    if (islands.size() > 0) {
      CDCC_TRY(keep_islands(s, {islands.data(), islands.size()}, r, kept));
    }
    return write(*ctx.outputs(), r, kept, s.complex().version());
  }

  static coredcc::lbt::Struct<ComplexChamfer> *defineBindings()
  {
    auto *st = new coredcc::lbt::Struct<ComplexChamfer>("ubertopo::dcc::ComplexChamfer", sizeof(ComplexChamfer));
    UBERTOPO_BIND_EDIT_COMMAND(st);
    return st;
  }

private:
  using PropValue = coredcc::PropValue;
  using Ids = std::vector<ident::PersistentId>;

  /* The operator names two crossing faces if there are any, also when the validation found something else first. */
  static bool crosses(topo::EditCode c, const topo::EditReport &rep)
  {
    return c == topo::EditCode::Invalid &&
           std::any_of(rep.validation.issues.begin(), rep.validation.issues.end(),
                       [](const auto &i) { return i.code == topo::ValidateCode::FaceIntersection; });
  }

  coredcc::Status read(coredcc::Context &ctx, ChamferInputs<C> &in) const
  {
    return in.read(kLabel, *ctx.inputs(), *complex_block<C>(*ctx.library(), *target(ctx)));
  }

  /** For each UV layout, which islands the faces at the ends of the edges are in. */
  static litestl::util::Vector<uv::Islands> islands_around(const topo::Complex<C> &k,
                                                           std::span<const ops::ChamferEdge> edges)
  {
    std::vector<topo::VertRef> ends;
    for (const ops::ChamferEdge &e : edges) {
      for (const topo::VertRef v : k.edge_verts(e.edge)) {
        ends.push_back(v);
      }
    }
    const litestl::util::Vector<topo::FaceRef> faces = uv::faces_around<C>(k, ends);
    return uv::islands_of(k, {faces.data(), faces.size()});
  }

  /** Marks the seams that keep the islands of @p before apart. */
  static coredcc::Status keep_islands(EditSession<C> &s,
                                      std::span<const uv::Islands> before,
                                      const ops::ChamferResult &r,
                                      uv::KeptIslands &kept)
  {
    std::vector<uv::NewFace> faces;
    Ids verts;
    for (const ops::ChamferResult::Chamfer &c : r.chamfers) {
      faces.push_back({c.face, c.follows});
    }
    for (const ops::ChamferResult::Corner &c : r.corners) {
      verts.insert(verts.end(), c.verts.begin(), c.verts.end());
      for (const ops::ChamferResult::Closing &f : c.closing) {
        faces.push_back({f.face, f.follows});
      }
    }
    return s.txn("keep islands",
                 [&](topo::Editor<C> &ed) { return uv::keep_islands<C>(ed, before, faces, verts, kept); });
  }

  static coredcc::Status set_ids(coredcc::PropertyBag &out, const char *name, const Ids &ids)
  {
    coredcc::Result<PropValue> v = ops_detail::ids_value(ids);
    CDCC_TRY(v.status());
    return out.set(name, std::move(v).value());
  }

  static coredcc::Result<PropValue> corner_value(const ops::ChamferResult::Corner &c)
  {
    Ids faces, follows;
    bool patch = false;
    for (const ops::ChamferResult::Closing &f : c.closing) {
      faces.push_back(f.face);
      follows.push_back(f.follows);
      patch = f.kind == ops::ChamferResult::Closing::Kind::Patch;
    }
    litestl::util::Vector<PropValue::Field> out;
    out.append({"key", PropValue::ofString(id_key(c.vertex))});
    out.append({"vertexStays", PropValue::ofBool(c.vertex_stays)});
    out.append({"style", PropValue::ofEnum(int64_t(c.style))});
    if (c.style == ops::ChamferCornerStyle::Point && c.used < c.ways.size()) {
      const std::vector<uint8_t> way = chamfer_detail::way_bytes(c.ways[c.used]);
      coredcc::Result<PropValue> v = PropValue::makeBytes(way);
      CDCC_TRY(v.status());
      out.append({"way", std::move(v).value()});
    }
    const std::pair<const char *, Ids> lists[] = {{"vertIds", Ids(c.verts.begin(), c.verts.end())},
                                                  {"closingIds", faces},
                                                  {"closingFollowIds", follows}};
    for (const auto &[name, ids] : lists) {
      coredcc::Result<PropValue> v = ops_detail::ids_value(ids);
      CDCC_TRY(v.status());
      out.append({name, std::move(v).value()});
    }
    out.append({"patch", PropValue::ofBool(patch)});
    out.append({"fellBack", PropValue::ofBool(c.fell_back)});
    out.append({"why", PropValue::ofEnum(int64_t(c.why))});
    return PropValue::ofStruct(std::move(out));
  }

  static coredcc::Status write(coredcc::PropertyBag &out,
                               const ops::ChamferResult &r,
                               const uv::KeptIslands &kept,
                               uint64_t version)
  {
    Ids faces, edges, follows, closing;
    for (const ops::ChamferResult::Chamfer &c : r.chamfers) {
      faces.push_back(c.face);
      edges.push_back(c.edge);
      follows.push_back(c.follows);
    }
    litestl::util::Vector<PropValue> corners;
    int64_t fell_back = 0;
    for (const ops::ChamferResult::Corner &c : r.corners) {
      for (const ops::ChamferResult::Closing &f : c.closing) {
        closing.push_back(f.face);
      }
      fell_back += c.fell_back;
      coredcc::Result<PropValue> v = corner_value(c);
      CDCC_TRY(v.status());
      corners.append(std::move(v).value());
    }
    CDCC_TRY(set_ids(out, "faceIds", faces));
    CDCC_TRY(set_ids(out, "sourceIds", edges));
    CDCC_TRY(set_ids(out, "followIds", follows));
    CDCC_TRY(set_ids(out, "closingIds", closing));
    CDCC_TRY(out.set("corners", PropValue::ofList(std::move(corners))));
    CDCC_TRY(out.set("fellBack", PropValue::ofInt(fell_back)));
    CDCC_TRY(out.set("seams", PropValue::ofInt(kept.marked)));
    CDCC_TRY(out.set("seamsMissing", PropValue::ofInt(kept.missing)));
    return out.set("version", PropValue::ofInt(int64_t(version)));
  }
};

/** Registers `ubertopo.complex.chamfer`. */
template <geom::CoordType C> coredcc::Status register_complex_chamfer(coredcc::Runtime &rt)
{
  using coredcc::PropAccess;
  using coredcc::PropertyDef;
  using namespace chamfer_detail;
  const auto bytes = [](const char *name, const char *what) { return PropertyDef::bytesProp(name).description(what); };
  const auto yes_no = [](const char *name, const char *what) { return PropertyDef::boolProp(name).description(what); };
  coredcc::CommandDef def(kComplexChamferCommand);
  def.uiName("Chamfer")
      .description("Cuts off straight edges between flat faces: each edge is replaced by a flat face, the chamfer. Give the "
                   "edges, and either distance or distances. Where chamfers meet, style says how, and corners can change that "
                   "for single vertices. It changes all edges or none. The chamfered edges are gone afterwards, and the "
                   "vertices at their ends usually too. Islands of UV layouts stay apart. To try other values, undo and run "
                   "it again, or run the last command "
                   "again with new inputs. Leave out expectVersion for that")
      .input(PropertyDef::pointerProp("block", coredcc::StructId())
                 .access(PropAccess::NotRemembered)
                 .description("The complex to edit"));
  add_chamfer_inputs(def);
  def.output(bytes("faceIds", "The chamfers, 16 bytes for each, in the order of the edges"))
      .output(bytes("sourceIds", "The edge that each chamfer replaces"))
      .output(bytes("followIds", "The old face that each chamfer has its material and UVs from"))
      .output(bytes("closingIds", "The small faces at all corners, corner by corner"));
  def.output(
      PropertyDef::listProp(
          "corners",
          PropertyDef::structProp(
              "corner",
              {PropertyDef::stringProp("key").description("The old vertex"),
               yes_no("vertexStays", "The old vertex still exists, because other faces use it"),
               bytes("vertIds", "The vertices in its place"),
               style_items(PropertyDef::enumProp("style"), false).description("The style that was made"),
               bytes("way", "For the style POINT: which way the chamfers were joined in. The input corners takes it, also with "
                            "other distances")
                   .access(PropAccess::Optional),
               bytes("closingIds", "The small faces that were needed to close this corner"),
               bytes("closingFollowIds", "The old face that each of them has its material and UVs from"),
               yes_no("patch", "The small faces fill the gap between the chamfers, as FLAT and SQUARE need. Otherwise there is "
                               "one at most, and it closes the end of a chamfer"),
               yes_no("fellBack", "The corner isn't what was asked for, but POINT with its best way"),
               misfit_items(PropertyDef::enumProp("why"))
                   .description("Why the style didn't fit. NONE together with fellBack: the way that was asked for isn't "
                                "possible any more")}))
          .description("The ends of the chamfered edges. A vertex is listed once for each group of faces there that only touch "
                       "each other at the vertex"));
  def.output(PropertyDef::intProp("fellBack").description("How many corners aren't what was asked for"))
      .output(PropertyDef::intProp("seams").description(
          "How many new edges became UV seams to keep two islands apart, in all layouts together"))
      .output(PropertyDef::intProp("seamsMissing")
                  .description("How many more edges would have to become seams, in layouts that have no marks for seams yet. The "
                               "islands beside them are joined by the next unwrap by seams"))
      .output(PropertyDef::intProp("version").description("The complex's version after it"));
  return coredcc::addNativeCommand<ComplexChamfer<C>>(rt, std::move(def)).status();
}

} // namespace ubertopo::dcc
