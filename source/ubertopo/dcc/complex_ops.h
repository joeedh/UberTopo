#pragma once

/** \file
 * `ubertopo.complex.extrude`, `ubertopo.complex.cutHole` (forgedcc's script
 * geometry plan §3.7, stage 6) and `ubertopo.complex.addFace` (plan
 * 2026-12-24-open-edges-add-face). The operators are plain functions in
 * ops/extrude.h, ops/hole.h and ops/add_face.h; these commands only read and
 * check the inputs and call them.
 *
 * - Each runs its operator in one transaction, validated once at its commit
 *   (EditSession::on_commit), and then rebuilds the regions if the edit left
 *   them dirty. Both transactions are the command's, so they undo as one step.
 * - A refusal names its code and an element that still exists after the
 *   rollback (§3.8): "ubertopo.complex.extrude: BadArgument at edge 91c0…
 *   (the offset is parallel to this edge…)".
 * - New ids come from the inputs, not the complex (D6, ops/extrude.h), so a
 *   re-run after undo gives the same keys.
 *
 * Every input is NotRemembered: a run takes nothing from the one before.
 */

#include "ubertopo/dcc/complex_elements.h"
#include "ubertopo/dcc/complex_views.h"
#include "ubertopo/dcc/edit_command.h"
#include "ubertopo/ops/add_face.h"
#include "ubertopo/ops/extrude.h"
#include "ubertopo/ops/hole.h"

#include <bit>
#include <cmath>
#include <cstring>
#include <span>
#include <string>
#include <vector>

namespace ubertopo::dcc {

inline constexpr const char *kComplexExtrudeCommand = "ubertopo.complex.extrude";
inline constexpr const char *kComplexCutHoleCommand = "ubertopo.complex.cutHole";
inline constexpr const char *kComplexAddFaceCommand = "ubertopo.complex.addFace";

namespace ops_detail {

inline std::string optional_string(const coredcc::PropertyBag &in, const char *name)
{
  const coredcc::PropValue *v = in.get(name);
  return v && !v->isUndefined() ? std::string(v->asString().c_str()) : std::string();
}

inline coredcc::Result<coredcc::PropValue> ids_value(std::span<const ident::PersistentId> ids)
{
  std::vector<uint8_t> b(ids.size() * 16);
  for (size_t i = 0; i < ids.size(); i++) {
    views_detail::put_id(b.data() + 16 * i, ids[i]);
  }
  return coredcc::PropValue::makeBytes(std::span<const uint8_t>(b.data(), b.size()));
}

inline const char *kind_word(ident::ElemKind k)
{
  switch (k) {
    case ident::ElemKind::Vertex:
      return "vertex";
    case ident::ElemKind::Edge:
      return "edge";
    default:
      return "face";
  }
}

/** An operator's refusal, named by the element its issue gives; @p fallback
 * (the session's own) when it gives none. */
inline coredcc::Status issue_status(const char *who, const ops::OpIssue &issue, coredcc::Status fallback)
{
  if (issue.ok() || issue.id == ident::kNoId) {
    return fallback;
  }
  std::string msg = std::string(who) + ": " + topo::edit_code_name(issue.code) + " at " + kind_word(issue.kind) + " " +
                    id_key(issue.id);
  if (issue.corner != topo::NONE) {
    msg += " (corner " + std::to_string(issue.corner) + " of the hole is " + short_number(issue.off) +
           " off the face: compute the corners on the face's plane)";
  }
  else if (issue.detail) {
    msg += std::string(" (") + issue.detail + ")";
  }
  else if (issue.off > 0) {
    const bool side = issue.kind == ident::ElemKind::Edge;
    msg += std::string(side ? " (a side" : " (it") + " would be bent by " + short_number(issue.off) +
           (side ? ". Split the faces next to it first with ubertopo.complex.triangulate)" : ")");
  }
  return coredcc::Status::error(coredcc::StatusCode::FailedPrecondition, msg.c_str());
}

/** The operator @p fn (an EditCode) as one transaction validated at its commit,
 * then the regions rebuilt if it left them dirty. */
template <geom::CoordType C, typename F>
coredcc::Status run_op(EditSession<C> &s, const char *who, std::string_view label, const ops::OpIssue &issue, F &&fn)
{
  s.on_commit();
  const coredcc::Status st = s.txn(label, fn);
  if (!st.ok()) {
    return issue_status(who, issue, st);
  }
  if (s.complex().regions_dirty) {
    CDCC_TRY(s.rebuild_regions());
  }
  return coredcc::Status();
}

} // namespace ops_detail

/* ---- ubertopo.complex.extrude ---- */

template <geom::CoordType C> struct ComplexExtrude : EditCommand<C, ComplexExtrude<C>> {
  using Base = EditCommand<C, ComplexExtrude<C>>;
  static constexpr const char *kLabel = kComplexExtrudeCommand;

  coredcc::Result<coredcc::BlockHandle> target(coredcc::Context &ctx) const
  {
    return Base::block_input(ctx);
  }

  /** The inputs' own refusals, so that they cost no exec; the operator's are its own. */
  coredcc::Status canRun(coredcc::Context &ctx) const
  {
    CDCC_TRY(Base::canRun(ctx));
    std::vector<topo::FaceRef> faces;
    litestl::math::double3 offset;
    return read(ctx, faces, offset);
  }

  coredcc::Status edit(EditSession<C> &s, coredcc::Context &ctx)
  {
    std::vector<topo::FaceRef> faces;
    litestl::math::double3 offset;
    CDCC_TRY(read(ctx, faces, offset));
    std::vector<ident::PersistentId> ids;
    for (const topo::FaceRef f : faces) {
      ids.push_back(s.complex().face_id(f));
    }
    const std::string seed = ops_detail::optional_string(*ctx.inputs(), "seed");
    const ident::PersistentId root = ops::extrude_root(seed, std::span<const ident::PersistentId>(ids.data(), ids.size()));
    ops::ExtrudeResult r;
    CDCC_TRY(ops_detail::run_op(s, kLabel, "extrude", r.issue, [&](topo::Editor<C> &ed) {
      return ops::extrude<C>(ed, std::span<const topo::FaceRef>(faces.data(), faces.size()), offset, root, r);
    }));
    coredcc::PropertyBag &out = *ctx.outputs();
    using Ids = std::span<const ident::PersistentId>;
    const std::pair<const char *, Ids> lists[] = {{"vertIds", Ids(r.vert_ids.data(), r.vert_ids.size())},
                                                  {"vertSourceIds", Ids(r.vert_sources.data(), r.vert_sources.size())},
                                                  {"sideIds", Ids(r.side_ids.data(), r.side_ids.size())},
                                                  {"sideEdgeIds", Ids(r.side_edges.data(), r.side_edges.size())}};
    for (const auto &[name, list] : lists) {
      coredcc::Result<coredcc::PropValue> v = ops_detail::ids_value(list);
      CDCC_TRY(v.status());
      CDCC_TRY(out.set(name, std::move(v).value()));
    }
    return out.set("version", coredcc::PropValue::ofInt(int64_t(s.complex().version())));
  }

  static coredcc::lbt::Struct<ComplexExtrude> *defineBindings()
  {
    auto *st = new coredcc::lbt::Struct<ComplexExtrude>("ubertopo::dcc::ComplexExtrude", sizeof(ComplexExtrude));
    UBERTOPO_BIND_EDIT_COMMAND(st);
    return st;
  }

private:
  coredcc::Status read(coredcc::Context &ctx, std::vector<topo::FaceRef> &faces, litestl::math::double3 &offset) const
  {
    using coredcc::StatusCode;
    const coredcc::PropertyBag &in = *ctx.inputs();
    const ComplexBlock<C> &b = *complex_block<C>(*ctx.library(), *target(ctx));
    CDCC_TRY(check_version(kLabel, in, b.complex().version()));
    const coredcc::Result<std::vector<uint32_t>> rows = read_elements(kLabel, in, b, topo::Grp::Faces);
    if (!rows.ok()) {
      return rows.status();
    }
    if (rows->empty()) {
      return this->error(StatusCode::InvalidArgument, "no faces given");
    }
    const coredcc::PropValue &o = *in.get("offset");
    offset = litestl::math::double3(o.component(0), o.component(1), o.component(2));
    if (!std::isfinite(offset[0]) || !std::isfinite(offset[1]) || !std::isfinite(offset[2])) {
      return this->error(StatusCode::InvalidArgument, "offset isn't finite");
    }
    if (offset[0] == 0 && offset[1] == 0 && offset[2] == 0) {
      return this->error(StatusCode::InvalidArgument, "offset is zero");
    }
    for (const uint32_t f : *rows) {
      faces.push_back(topo::FaceRef(f));
    }
    return coredcc::Status();
  }
};

/* ---- ubertopo.complex.cutHole ---- */

template <geom::CoordType C> struct ComplexCutHole : EditCommand<C, ComplexCutHole<C>> {
  using Base = EditCommand<C, ComplexCutHole<C>>;
  using Point = typename topo::Editor<C>::Point;
  static constexpr const char *kLabel = kComplexCutHoleCommand;
  static_assert(std::endian::native == std::endian::little, "cutHole reads its polygon as little-endian");

  coredcc::Result<coredcc::BlockHandle> target(coredcc::Context &ctx) const
  {
    return Base::block_input(ctx);
  }

  coredcc::Status canRun(coredcc::Context &ctx) const
  {
    CDCC_TRY(Base::canRun(ctx));
    topo::FaceRef f;
    std::vector<Point> poly;
    return read(ctx, f, poly);
  }

  coredcc::Status edit(EditSession<C> &s, coredcc::Context &ctx)
  {
    topo::FaceRef f;
    std::vector<Point> poly;
    CDCC_TRY(read(ctx, f, poly));
    const std::string seed = ops_detail::optional_string(*ctx.inputs(), "seed");
    ops::HoleResult r;
    CDCC_TRY(ops_detail::run_op(s, kLabel, "cut hole", r.issue, [&](topo::Editor<C> &ed) {
      return ops::cut_hole<C>(ed, f, std::span<const Point>(poly.data(), poly.size()), seed, r);
    }));
    coredcc::Result<coredcc::PropValue> v =
        ops_detail::ids_value(std::span<const ident::PersistentId>(r.vert_ids.data(), r.vert_ids.size()));
    CDCC_TRY(v.status());
    CDCC_TRY(ctx.outputs()->set("vertIds", std::move(v).value()));
    return ctx.outputs()->set("version", coredcc::PropValue::ofInt(int64_t(s.complex().version())));
  }

  static coredcc::lbt::Struct<ComplexCutHole> *defineBindings()
  {
    auto *st = new coredcc::lbt::Struct<ComplexCutHole>("ubertopo::dcc::ComplexCutHole", sizeof(ComplexCutHole));
    UBERTOPO_BIND_EDIT_COMMAND(st);
    return st;
  }

private:
  coredcc::Status read(coredcc::Context &ctx, topo::FaceRef &f, std::vector<Point> &poly) const
  {
    using coredcc::StatusCode;
    const coredcc::PropertyBag &in = *ctx.inputs();
    const ComplexBlock<C> &b = *complex_block<C>(*ctx.library(), *target(ctx));
    CDCC_TRY(check_version(kLabel, in, b.complex().version()));
    const std::string key = ops_detail::optional_string(in, "key");
    ident::PersistentId id;
    if (!parse_id_key(key, &id)) {
      return this->error(StatusCode::InvalidArgument, "key isn't a key: a key is 32 lowercase hex digits");
    }
    const topo::IdLookup l = b.editor().find_id(topo::Grp::Faces, id);
    if (l.count == 0) {
      return this->error(StatusCode::NotFound, ("no face has the key " + key).c_str());
    }
    if (l.count > 1) {
      return this->error(StatusCode::FailedPrecondition,
                         ("ambiguous persistent ID " + key + ": " + std::to_string(l.count) + " live faces hold it").c_str());
    }
    f = topo::FaceRef(l.row);
    const std::span<const uint8_t> bytes = in.get("polygon")->asBytes();
    if (bytes.size() % 24 != 0 || bytes.size() < 3 * 24) {
      return this->error(StatusCode::InvalidArgument,
                         ("polygon has " + std::to_string(bytes.size()) +
                          " bytes: it is 24 a corner (3 f64), 3 corners or more")
                             .c_str());
    }
    poly.reserve(bytes.size() / 24);
    for (size_t i = 0; i < bytes.size(); i += 24) {
      double d[3];
      std::memcpy(d, bytes.data() + i, 24);
      if (!std::isfinite(d[0]) || !std::isfinite(d[1]) || !std::isfinite(d[2])) {
        return this->error(StatusCode::InvalidArgument, ("corner " + std::to_string(i / 24) + " isn't finite").c_str());
      }
      Point p;
      for (int c = 0; c < 3; c++) {
        p[c] = d[c];
      }
      if (Point q = p; !geom::to_input<C>(q)) {
        return this->error(StatusCode::InvalidArgument, ("corner " + std::to_string(i / 24) +
                                                         " is too large: a coordinate is at most 2^200, about 1.6e60")
                                                            .c_str());
      }
      poly.push_back(p);
    }
    return coredcc::Status();
  }
};

/* ---- ubertopo.complex.addFace ---- */

template <geom::CoordType C> struct ComplexAddFace : EditCommand<C, ComplexAddFace<C>> {
  using Base = EditCommand<C, ComplexAddFace<C>>;
  static constexpr const char *kLabel = kComplexAddFaceCommand;

  coredcc::Result<coredcc::BlockHandle> target(coredcc::Context &ctx) const
  {
    return Base::block_input(ctx);
  }

  coredcc::Status canRun(coredcc::Context &ctx) const
  {
    CDCC_TRY(Base::canRun(ctx));
    std::vector<topo::VertRef> verts;
    std::vector<uint32_t> sizes;
    return read(ctx, verts, sizes);
  }

  coredcc::Status edit(EditSession<C> &s, coredcc::Context &ctx)
  {
    std::vector<topo::VertRef> verts;
    std::vector<uint32_t> sizes;
    CDCC_TRY(read(ctx, verts, sizes));
    const std::string seed = ops_detail::optional_string(*ctx.inputs(), "seed");
    const bool crossing = ctx.inputs()->get("crossing")->asBool();
    ops::AddFaceResult r;
    const coredcc::Status st = ops_detail::run_op(s, kLabel, "add face", r.issue, [&](topo::Editor<C> &ed) {
      const topo::EditCode c = ops::add_face<C>(ed, std::span<const topo::VertRef>(verts.data(), verts.size()),
                                                std::span<const uint32_t>(sizes.data(), sizes.size()), seed, r);
      if (c != topo::EditCode::Ok || !crossing) {
        return c;
      }
      const topo::FaceRef added(ed.find_id(topo::Grp::Faces, r.face).row);
      return ed.set_may_cross(std::span<const topo::FaceRef>(&added, 1), true);
    });
    if (!st.ok() && r.issue.ok()) {
      /* the validation at the commit, or the regions; it names a corner if only the new face is at fault */
      const topo::EditReport &rep = s.editor().report();
      return topo::report_element(s.complex(), rep).id != ident::kNoId || rep.code == topo::EditCode::Ok ?
                 st :
                 ops_detail::issue_status(kLabel, ops::commit_issue<C>(s.complex(), rep.code, rep, verts[0]), st);
    }
    CDCC_TRY(st);
    CDCC_TRY(ctx.outputs()->set("faceKey", coredcc::PropValue::ofString(id_key(r.face))));
    CDCC_TRY(ctx.outputs()->set("turned", coredcc::PropValue::ofBool(r.turned)));
    return ctx.outputs()->set("version", coredcc::PropValue::ofInt(int64_t(s.complex().version())));
  }

  static coredcc::lbt::Struct<ComplexAddFace> *defineBindings()
  {
    auto *st = new coredcc::lbt::Struct<ComplexAddFace>("ubertopo::dcc::ComplexAddFace", sizeof(ComplexAddFace));
    UBERTOPO_BIND_EDIT_COMMAND(st);
    return st;
  }

private:
  coredcc::Status read(coredcc::Context &ctx, std::vector<topo::VertRef> &verts, std::vector<uint32_t> &sizes) const
  {
    using coredcc::StatusCode;
    const coredcc::PropertyBag &in = *ctx.inputs();
    const ComplexBlock<C> &b = *complex_block<C>(*ctx.library(), *target(ctx));
    CDCC_TRY(check_version(kLabel, in, b.complex().version()));
    const coredcc::Result<std::vector<uint32_t>> rows = read_elements<C>(kLabel, in, b, topo::Grp::Verts);
    CDCC_TRY(rows.status());
    for (const uint32_t v : *rows) {
      verts.push_back(topo::VertRef(v));
    }
    const coredcc::PropValue *given = in.get("loopSizes");
    if (!given || given->isUndefined()) {
      sizes.push_back(uint32_t(verts.size()));
    }
    else {
      int64_t total = 0;
      bool fits = true;
      given->listEach([&](size_t, const coredcc::PropValue &item) {
        const int64_t n = item.asInt();
        fits = fits && n >= 3 && n <= int64_t(verts.size());
        total += fits ? n : 0;
        sizes.push_back(uint32_t(n));
        return fits;
      });
      if (!fits || total != int64_t(verts.size())) {
        return this->error(StatusCode::InvalidArgument,
                           ("loopSizes has the number of corners of each loop, 3 or more, and they add up to the " +
                            std::to_string(verts.size()) + " corners given")
                               .c_str());
      }
    }
    if (verts.size() < 3) {
      return this->error(StatusCode::InvalidArgument, "a face needs 3 corners or more");
    }
    return coredcc::Status();
  }
};

/** Registers `ubertopo.complex.extrude`, `ubertopo.complex.cutHole` and `ubertopo.complex.addFace`. */
template <geom::CoordType C> coredcc::Status register_complex_ops(coredcc::Runtime &rt)
{
  using coredcc::PropAccess;
  using coredcc::PropertyDef;
  const auto not_kept = [](PropertyDef d) -> PropertyDef { return d.access(PropAccess::NotRemembered); };
  coredcc::CommandDef ex(kComplexExtrudeCommand);
  ex.uiName("Extrude")
      .description("Moves faces by offset and joins them to where they were with side quads; faces that share "
                   "edges move as one region. The moved faces keep their ids and values. New ids come from seed "
                   "and the faces, so a re-run gives the same keys. The offset can have any direction.")
      .input(PropertyDef::pointerProp("block", coredcc::StructId()).access(PropAccess::NotRemembered));
  add_element_inputs(ex);
  ex.input(not_kept(PropertyDef::vecProp("offset", 3)))
      .input(not_kept(PropertyDef::stringProp("seed").access(PropAccess::Optional)));
  add_version_input(ex);
  ex.output(PropertyDef::bytesProp("vertIds").description("The moved corners, in the order of vertSourceIds"))
      .output(PropertyDef::bytesProp("vertSourceIds").description("The corners they were copied from, which stay"))
      .output(PropertyDef::bytesProp("sideIds").description("The side quads, in the order of sideEdgeIds"))
      .output(PropertyDef::bytesProp("sideEdgeIds").description("The edges the sides rise from"))
      .output(PropertyDef::intProp("version"));
  CDCC_TRY(coredcc::addNativeCommand<ComplexExtrude<C>>(rt, std::move(ex)).status());

  coredcc::CommandDef hole(kComplexCutHoleCommand);
  hole.uiName("Cut Hole")
      .description("Cuts a hole in a face: polygon holds 3 f64 a corner, in the complex's own frame as co is, "
                   "in the face's plane, inside its outline and clear of its other holes. A bent face has to be split first.")
      .input(PropertyDef::pointerProp("block", coredcc::StructId()).access(PropAccess::NotRemembered))
      .input(not_kept(PropertyDef::stringProp("key")))
      .input(not_kept(PropertyDef::bytesProp("polygon")))
      .input(not_kept(PropertyDef::stringProp("seed").access(PropAccess::Optional)));
  add_version_input(hole);
  hole.output(PropertyDef::bytesProp("vertIds")).output(PropertyDef::intProp("version"));
  CDCC_TRY(coredcc::addNativeCommand<ComplexCutHole<C>>(rt, std::move(hole)).status());

  coredcc::CommandDef add(kComplexAddFaceCommand);
  add.uiName("Add Face")
      .description("Adds a face over vertices of a complex, such as those of a hole that validate gives as one of "
                   "openLoops. Edges that the face needs are made. The corners must be in one plane, unless the "
                   "complex is projectable; close any other hole with several faces, such as triangles. The face is turned to fit its neighbours. A space that "
                   "it closes has no occupancy, also if it had one before it was opened: state it with setOccupancy")
      .input(not_kept(PropertyDef::pointerProp("block", coredcc::StructId())).description("The complex to add it to"))
      .input(not_kept(PropertyDef::listProp("keys", PropertyDef::stringProp("item")).access(PropAccess::Optional))
                 .description("The keys of the corners in order round the face. For a face with holes, the corners of "
                              "each loop after those of the one before, with loopSizes"))
      .input(not_kept(PropertyDef::bytesProp("ids").access(PropAccess::Optional))
                 .description("The same as 16 bytes a corner, instead of keys"))
      .input(not_kept(PropertyDef::listProp("loopSizes", PropertyDef::intProp("size")).access(PropAccess::Optional))
                 .description("How many corners each loop has, if the face has holes. Absent: the corners are one loop"))
      .input(not_kept(PropertyDef::stringProp("seed").access(PropAccess::Optional))
                 .description("The new face's key comes from this and the corners. Give one only if the key is taken"))
      .input(not_kept(PropertyDef::boolProp("crossing").defaultValue(coredcc::PropValue::ofBool(false)))
                 .description("Allows the new face to cross others that have this mark too, as "
                              "ubertopo.complex.setCrossing does. If the face closes a solid, the mark does nothing"));
  add_version_input(add);
  add.output(PropertyDef::stringProp("faceKey").description("The key of the new face"))
      .output(PropertyDef::boolProp("turned").description("True if the face runs against the order given, which fits "
                                                          "its neighbours better. Not a fault"))
      .output(PropertyDef::intProp("version").description("The complex's version after the edit"));
  return coredcc::addNativeCommand<ComplexAddFace<C>>(rt, std::move(add)).status();
}

} // namespace ubertopo::dcc
