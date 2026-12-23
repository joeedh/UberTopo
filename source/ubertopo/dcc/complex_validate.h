#pragma once

/** \file
 * Two commands that only read a complex (plan 2026-12-23-complex-feedback-
 * commands, Gap 2): `ubertopo.complex.validate`, topo/validate.h's full check
 * with keys in place of rows, and `ubertopo.complex.contentHash`,
 * topo::content_hash as a string.
 *
 * validate:
 * - Regions that are out of date are rebuilt on a scratch copy, and the copy
 *   is checked. Its vertices, edges and faces have the block's rows and keys.
 * - The rebuild needs sound links, so they are checked first, and their faults
 *   end the check as they do in topo::validate.
 * - If the rebuild fails, the block's own complex is checked without its
 *   regions, and the failure is a fault too (RegionsStale), the first listed.
 * - The complex may be broken, so naming an element follows no link before
 *   checking that it is in range and live.
 *
 * contentHash hashes the complex as it is, also when its regions are out of
 * date: that is a change since the last hash, and it is what a save writes.
 *
 * Only C = double is registered, as the rest of the datapath.
 */

#include "ubertopo/dcc/complex_columns.h"
#include "ubertopo/dcc/complex_occupancy.h"
#include "ubertopo/topo/io.h"
#include "ubertopo/topo/regions.h"
#include "ubertopo/topo/validate.h"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>

namespace ubertopo::dcc {

inline constexpr const char *kComplexValidateCommand = "ubertopo.complex.validate";
inline constexpr const char *kComplexContentHashCommand = "ubertopo.complex.contentHash";

namespace validate_detail {

/** The element an issue is about, as a script can find it. */
struct Named {
  const char *domain = "";
  std::string key;
  /** A second face involved. */
  std::string face;
};

template <geom::CoordType C> std::string face_key(const topo::Complex<C> &k, uint32_t f)
{
  return k.faces.live(f) ? id_key(k.face_id(topo::FaceRef(f))) : std::string();
}

/** The face of loop @p l, or NONE. */
template <geom::CoordType C> uint32_t face_of_loop(const topo::Complex<C> &k, uint32_t l)
{
  return k.loops.live(l) ? k.face_of(topo::LoopRef(l)).i : ident::NONE;
}

/** A face with a side in shell @p s, or NONE. */
template <geom::CoordType C> uint32_t face_of_shell(const topo::Complex<C> &k, uint32_t s)
{
  const uint32_t side = k.shells.live(s) ? k.shells.template get<".s.first">()[s] : ident::NONE;
  return side == ident::NONE ? ident::NONE : side / 2;
}

/** Names row @p i.index of @p k: coedges, loops, face sides, shells and regions
 * have no keys, so they are named by their edge or a face of theirs. Any link
 * may be broken; what can't be named stays empty. */
template <geom::CoordType C> Named name_of(const topo::Complex<C> &k, const topo::ValidationIssue &i)
{
  using ident::ElemKind;
  Named n;
  uint32_t face = ident::NONE;
  n.face = face_key(k, i.other_face);
  switch (i.kind) {
    case ElemKind::Vertex:
      if (k.verts.live(i.index)) {
        n.domain = "verts";
        n.key = id_key(k.vert_id(topo::VertRef(i.index)));
      }
      return n;
    case ElemKind::Edge:
      if (k.edges.live(i.index)) {
        n.domain = "edges";
        n.key = id_key(k.edge_id(topo::EdgeRef(i.index)));
      }
      return n;
    case ElemKind::Coedge: {
      if (!k.coedges.live(i.index)) {
        return n;
      }
      const uint32_t e = k.edge_of(topo::CoedgeRef(i.index)).i;
      face = face_of_loop(k, k.loop_of(topo::CoedgeRef(i.index)).i);
      if (k.edges.live(e)) {
        n.domain = "edges";
        n.key = id_key(k.edge_id(topo::EdgeRef(e)));
        n.face = face_key(k, face);
        return n;
      }
      break; /* no edge: its face, if that is sound */
    }
    case ElemKind::Loop:
      face = face_of_loop(k, i.index);
      break;
    case ElemKind::Face:
      face = i.index;
      break;
    case ElemKind::FaceSide:
      face = i.index / 2;
      break;
    case ElemKind::Shell:
      face = face_of_shell(k, i.index);
      break;
    case ElemKind::Region:
      /* RegionsStale names no region: it is about all of them */
      if (i.code != topo::ValidateCode::RegionsStale && k.regions.live(i.index)) {
        face = face_of_shell(k, k.regions.template get<".r.shell">()[i.index]);
      }
      break;
  }
  n.key = face_key(k, face);
  n.domain = n.key.empty() ? "" : "faces";
  return n;
}

inline coredcc::PropValue issue_value(topo::ValidateCode code, std::string_view message, const Named &n)
{
  using coredcc::PropValue;
  litestl::util::Vector<PropValue::Field> f;
  f.append({"code", PropValue::ofString(topo::validate_code_name(code))});
  f.append({"message", PropValue::ofString(message)});
  f.append({"domain", PropValue::ofString(n.domain)});
  f.append({"key", PropValue::ofString(n.key)});
  f.append({"face", PropValue::ofString(n.face)});
  return PropValue::ofStruct(std::move(f));
}

} // namespace validate_detail

template <geom::CoordType C> struct ComplexValidate {
  static constexpr const char *kLabel = kComplexValidateCommand;

  coredcc::Status canRun(coredcc::Context &ctx) const
  {
    return columns_detail::read_block<C>(kLabel, ctx).status();
  }
  coredcc::Status exec(coredcc::Context &ctx)
  {
    using coredcc::PropValue;
    using topo::ValidateLevel;
    const coredcc::Result<const ComplexBlock<C> *> b = columns_detail::read_block<C>(kLabel, ctx);
    if (!b.ok()) {
      return b.status();
    }
    const topo::Complex<C> &k = (*b)->complex();
    topo::ValidationReport rep;
    std::string not_rebuilt; /* why the regions couldn't be */
    if (!k.regions_dirty) {
      rep = topo::validate(k, ValidateLevel::Global);
    }
    else if (rep = topo::validate(k, ValidateLevel::Combinatorial); rep.ok()) {
      topo::Complex<C> scratch(k);
      topo::RegionReport rr;
      if (topo::build_regions(scratch, rr)) {
        rep = topo::validate(scratch, ValidateLevel::Global);
        return write(ctx, scratch, rep, not_rebuilt);
      }
      not_rebuilt = occupancy_detail::regions_why(rr) +
                    ", so whether they match the faces wasn't checked. Fix any other fault listed and run this again";
      rep = topo::validate(k, ValidateLevel::Global);
    }
    return write(ctx, k, rep, not_rebuilt);
  }
  UBERTOPO_COLUMN_READER_SLOTS(ComplexValidate)

private:
  static coredcc::Status write(coredcc::Context &ctx,
                               const topo::Complex<C> &k,
                               const topo::ValidationReport &rep,
                               const std::string &not_rebuilt)
  {
    using coredcc::PropValue;
    constexpr int kMost = int(topo::ValidationReport::kCap);
    litestl::util::Vector<PropValue> issues;
    if (!not_rebuilt.empty()) {
      issues.append(validate_detail::issue_value(topo::ValidateCode::RegionsStale, not_rebuilt, {}));
    }
    for (const topo::ValidationIssue &i : rep.issues) {
      if (int(issues.size()) == kMost) {
        break;
      }
      issues.append(validate_detail::issue_value(i.code, topo::validate_code_text(i.code), validate_detail::name_of(k, i)));
    }
    const int64_t count = int64_t(rep.total) + (not_rebuilt.empty() ? 0 : 1);
    CDCC_TRY(ctx.outputs()->set("valid", PropValue::ofBool(count == 0)));
    CDCC_TRY(ctx.outputs()->set("issueCount", PropValue::ofInt(count)));
    return ctx.outputs()->set("issues", PropValue::ofList(std::move(issues)));
  }
};

template <geom::CoordType C> struct ComplexContentHash {
  static constexpr const char *kLabel = kComplexContentHashCommand;

  coredcc::Status canRun(coredcc::Context &ctx) const
  {
    return columns_detail::read_block<C>(kLabel, ctx).status();
  }
  coredcc::Status exec(coredcc::Context &ctx)
  {
    const coredcc::Result<const ComplexBlock<C> *> b = columns_detail::read_block<C>(kLabel, ctx);
    if (!b.ok()) {
      return b.status();
    }
    return ctx.outputs()->set("hash", coredcc::PropValue::ofString(id_key(topo::content_hash((*b)->complex()))));
  }
  UBERTOPO_COLUMN_READER_SLOTS(ComplexContentHash)
};

/** Registers `validate` and `contentHash`. */
template <geom::CoordType C> coredcc::Status register_complex_validate(coredcc::Runtime &rt)
{
  using coredcc::PropAccess;
  using coredcc::PropertyDef;
  const auto str = [](const char *n, const char *what) { return PropertyDef::stringProp(n).description(what); };
  const auto block = [](const char *what) {
    return PropertyDef::pointerProp("block", coredcc::StructId()).access(PropAccess::NotRemembered).description(what);
  };

  coredcc::CommandDef check(kComplexValidateCommand);
  check.uiName("Validate")
      .description("Checks a whole complex: links between elements, some region links and the geometry of each element "
                   "first, then intersections and whether the regions match the faces. Edits check only what they "
                   "touch, so run this after building or editing. A later stage runs only if the earlier ones found "
                   "nothing, so run it again after a fix. Changes nothing")
      .flags(coredcc::CommandFlags::NoUndo)
      .input(block("The complex to check"))
      .output(PropertyDef::boolProp("valid").description("True if no fault was found"))
      .output(PropertyDef::intProp("issueCount")
                  .description("How many faults were found, including those past the 256 that issues lists"))
      .output(PropertyDef::listProp(
                  "issues",
                  PropertyDef::structProp(
                      "issue", {str("code", "The fault's name, such as FaceIntersection"),
                                str("message", "What is wrong and what to do, in words, for faults an edit can cause; "
                                               "empty for the others"),
                                str("domain", "What key names: verts, edges or faces; empty if no element can be named"),
                                str("key", "The key of the faulty element, 32 hex digits; empty if none can be named"),
                                str("face", "The key of a second face involved, such as the other face of an "
                                            "intersection; empty if there is none")}))
                  .description("The first 256 faults, an intersection once for each pair of faces; empty if there are "
                               "none"));
  CDCC_TRY(coredcc::addNativeCommand<ComplexValidate<C>>(rt, std::move(check)).status());

  coredcc::CommandDef hash(kComplexContentHashCommand);
  hash.uiName("Content Hash")
      .description("Gives a hash of everything a complex stores, to tell whether anything in it changed. It isn't a "
                   "test for equal shapes: the same shape reached by other edits can have another hash. Changes nothing")
      .flags(coredcc::CommandFlags::NoUndo)
      .input(block("The complex to hash"))
      .output(str("hash",
                  "32 hex digits. Equal: the same elements with the same keys, in the same order, with the same "
                  "positions, columns, UV layouts and occupancy. The object's place, its name and its materials aren't "
                  "included. Different: something stored differs, which can be only the keys (they come from seed, by "
                  "default the name), the order, regions left out of date by setPositions, or what earlier edits left "
                  "behind; the shapes may still be the same"));
  return coredcc::addNativeCommand<ComplexContentHash<C>>(rt, std::move(hash)).status();
}

} // namespace ubertopo::dcc
