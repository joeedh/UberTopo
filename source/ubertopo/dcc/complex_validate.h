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
 * - Open edges (topo/query/open_edges.h) aren't faults. Their loops need sound
 *   links, so they are given only for a valid complex.
 * - Nor are faces that cross with permission (topo/may_cross.h). They are listed
 *   for a valid complex, since a pair that is meant to cross and one that
 *   crosses by accident look alike to the check. Finding them takes exact tests,
 *   only in a mesh that has marks and only until the list is full.
 *
 * contentHash hashes the complex as it is, also when its regions are out of
 * date: that is a change since the last hash, and it is what a save writes.
 *
 * Only C = double is registered, as the rest of the datapath.
 */

#include "ubertopo/dcc/complex_columns.h"
#include "ubertopo/dcc/complex_occupancy.h"
#include "ubertopo/dcc/crossing_text.h"
#include "ubertopo/topo/io.h"
#include "ubertopo/topo/may_cross.h"
#include "ubertopo/topo/query/joined_faces.h"
#include "ubertopo/topo/query/open_edges.h"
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
      /* RegionsStale names no region, because the code applies to all regions */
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

/** An issue's message. Of crossing faces it says how they can be allowed, unless the regions couldn't be built, @p stale:
 * then it isn't known which faces bound a solid. */
inline std::string issue_text(const topo::ValidationIssue &i, const Named &n, bool stale)
{
  if (i.code != topo::ValidateCode::FaceIntersection || stale) {
    return topo::validate_code_text(i.code);
  }
  return crossing_text(i.crossing, "face " + n.key, "face " + n.face);
}

/** How many faces of @p k have the mark face_flags::MayCross. */
template <geom::CoordType C> int64_t count_marked(const topo::Complex<C> &k)
{
  int64_t n = 0;
  k.faces.for_each_live([&](uint32_t f) { n += (k.face_flags(topo::FaceRef(f)) & topo::face_flags::MayCross) != 0; });
  return n;
}

/** What crossingsJoinedNote says if there are such pairs. */
inline constexpr const char *kJoinedNote =
    "Faces cross that edges join to each other, directly or through other faces. That is fine for a curled leaf or a fold "
    "of cloth. But if this mesh is meant to enclose something, it may look closed and still enclose nothing: a sheet that "
    "is joined to a wall and also passes through it connects the inside with the outside.";

/** Sets the outputs about faces that cross with permission. @p marked: how many faces have the mark. @p allowed: the
 * pairs, if @p valid. */
template <geom::CoordType C>
coredcc::Status write_crossings(coredcc::PropertyBag &out, const topo::Complex<C> &k, int64_t marked,
                                const topo::AllowedCrossings &allowed, bool valid)
{
  using coredcc::PropValue;
  int64_t unused = 0;
  if (marked && !k.regions_dirty) {
    k.faces.for_each_live([&](uint32_t f) {
      const topo::FaceRef face(f);
      unused += (k.face_flags(face) & topo::face_flags::MayCross) && !topo::bounds_nothing<C>(k, face);
    });
  }
  litestl::util::Vector<PropValue> all, joined;
  if (valid && !allowed.pairs.empty()) {
    const std::vector<uint32_t> part = topo::joined_faces(k);
    for (const auto &[f, g] : allowed.pairs) {
      const auto pair = [&, f = f, g = g] {
        litestl::util::Vector<PropValue::Field> v;
        v.append({"key", PropValue::ofString(face_key(k, f))});
        v.append({"face", PropValue::ofString(face_key(k, g))});
        return PropValue::ofStruct(std::move(v));
      };
      all.append(pair());
      if (part[f] == part[g]) {
        joined.append(pair());
      }
    }
  }
  const char *note = joined.size() ? kJoinedNote : "";
  CDCC_TRY(out.set("crossingFaces", PropValue::ofInt(marked)));
  CDCC_TRY(out.set("crossingUnused", PropValue::ofInt(unused)));
  CDCC_TRY(out.set("crossings", PropValue::ofList(std::move(all))));
  CDCC_TRY(out.set("crossingsMore", PropValue::ofBool(valid && allowed.more)));
  CDCC_TRY(out.set("crossingsJoined", PropValue::ofList(std::move(joined))));
  return out.set("crossingsJoinedNote", PropValue::ofString(note));
}

/** The most open edges, and corners of open loops, that validate lists: what a client has to read at once. */
inline constexpr size_t kMostOpenEdges = 64, kMostLoopCorners = 400;

/** Sets the outputs about open edges; the loops only if the complex is @p valid. */
template <geom::CoordType C> coredcc::Status write_open(coredcc::PropertyBag &out, const topo::Complex<C> &k, bool valid)
{
  using coredcc::PropValue;
  const std::vector<uint32_t> open = topo::open_edges(k);
  std::vector<std::vector<uint32_t>> loops;
  if (valid) {
    loops = topo::open_loops(k, std::span<const uint32_t>(open.data(), open.size()));
  }
  litestl::util::Vector<PropValue> edges, listed;
  for (size_t i = 0; i < std::min(open.size(), kMostOpenEdges); i++) {
    edges.append(PropValue::ofString(id_key(k.edge_id(topo::EdgeRef(open[i])))));
  }
  size_t corners = 0;
  for (const std::vector<uint32_t> &l : loops) {
    corners += l.size();
    if (corners > kMostLoopCorners) {
      break; /* the ones after it are as long or longer */
    }
    litestl::util::Vector<PropValue> keys;
    for (const uint32_t v : l) {
      keys.append(PropValue::ofString(id_key(k.vert_id(topo::VertRef(v)))));
    }
    litestl::util::Vector<PropValue::Field> f;
    f.append({"vertKeys", PropValue::ofList(std::move(keys))});
    listed.append(PropValue::ofStruct(std::move(f)));
  }
  CDCC_TRY(out.set("openEdgeCount", PropValue::ofInt(int64_t(open.size()))));
  CDCC_TRY(out.set("openEdges", PropValue::ofList(std::move(edges))));
  CDCC_TRY(out.set("openLoopCount", PropValue::ofInt(int64_t(loops.size()))));
  return out.set("openLoops", PropValue::ofList(std::move(listed)));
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
    Crossings x;
    x.marked = validate_detail::count_marked(k);
    topo::AllowedCrossings *const wanted = x.marked ? &x.allowed : nullptr;
    if (!k.regions_dirty) {
      rep = topo::validate(k, ValidateLevel::Global, topo::CrossingRule::Marked, wanted);
    }
    else if (rep = topo::validate(k, ValidateLevel::Combinatorial); rep.ok()) {
      topo::Complex<C> scratch(k);
      topo::RegionReport rr;
      if (topo::build_regions(scratch, rr)) {
        rep = topo::validate(scratch, ValidateLevel::Global, topo::CrossingRule::Marked, wanted);
        return write(ctx, scratch, rep, not_rebuilt, x);
      }
      not_rebuilt = occupancy_detail::regions_why(rr) +
                    ", so whether they match the faces wasn't checked. Fix any other fault listed and run this again";
      rep = topo::validate(k, ValidateLevel::Global);
    }
    return write(ctx, k, rep, not_rebuilt, x);
  }
  UBERTOPO_COLUMN_READER_SLOTS(ComplexValidate)

private:
  /** How many faces have the mark, and the pairs that cross with it. */
  struct Crossings {
    int64_t marked = 0;
    topo::AllowedCrossings allowed;
  };

  static coredcc::Status write(coredcc::Context &ctx,
                               const topo::Complex<C> &k,
                               const topo::ValidationReport &rep,
                               const std::string &not_rebuilt,
                               const Crossings &x)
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
      const validate_detail::Named n = validate_detail::name_of(k, i);
      issues.append(validate_detail::issue_value(i.code, validate_detail::issue_text(i, n, !not_rebuilt.empty()), n));
    }
    const int64_t count = int64_t(rep.total) + (not_rebuilt.empty() ? 0 : 1);
    CDCC_TRY(ctx.outputs()->set("valid", PropValue::ofBool(count == 0)));
    CDCC_TRY(ctx.outputs()->set("issueCount", PropValue::ofInt(count)));
    CDCC_TRY(ctx.outputs()->set("issues", PropValue::ofList(std::move(issues))));
    CDCC_TRY(validate_detail::write_crossings(*ctx.outputs(), k, x.marked, x.allowed, count == 0));
    return validate_detail::write_open(*ctx.outputs(), k, count == 0);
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
  /* a list of pairs of faces */
  const auto pairs = [&](const char *name, const char *what) {
    return PropertyDef::listProp(name, PropertyDef::structProp("pair", {str("key", "The key of one of the two faces"),
                                                                        str("face", "The key of the other")}))
        .description(what);
  };
  const auto block = [](const char *what) {
    return PropertyDef::pointerProp("block", coredcc::StructId()).access(PropAccess::NotRemembered).description(what);
  };

  coredcc::CommandDef check(kComplexValidateCommand);
  check.uiName("Validate")
      .description("Checks a whole complex: links between elements, some region links and the geometry of each element "
                   "first, then intersections and whether the regions match the faces. Edits check only what they "
                   "touch, so run this after building or editing. A later stage runs only if the earlier ones found "
                   "nothing, so run it again after a fix. A mesh with holes in it is valid: openEdgeCount tells whether it is "
                   "closed. So is one whose sheets cross with permission (ubertopo.complex.setCrossing): crossings lists "
                   "them. Changes nothing")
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
                               "none"))
      .output(PropertyDef::intProp("openEdgeCount")
                  .description("How many edges only one face uses. 0 for a closed solid. More: faces are missing, or "
                               "faces that should share an edge each have their own. A face missing where all its edges "
                               "are used by two others leaves none"))
      .output(PropertyDef::listProp("openEdges", PropertyDef::stringProp("key"))
                  .description("The keys of the first 64 of them"))
      .output(PropertyDef::intProp("openLoopCount")
                  .description("How many closed outlines the open edges form, also those that openLoops leaves out. 0 if "
                               "valid is false. Open edges can be in no outline: those of a face joined to no other, "
                               "and those of a gap that has two edges or more where other faces meet"))
      .output(PropertyDef::listProp("openLoops",
                                    PropertyDef::structProp("loop", {PropertyDef::listProp("vertKeys",
                                                                                           PropertyDef::stringProp("key"))
                                                                         .description("The keys of its corners in "
                                                                                      "order. ubertopo.complex.addFace "
                                                                                      "takes them as keys")}))
                  .description("Those outlines, the shortest first, up to 400 corners in all. Each is a hole, or the "
                               "outside of a sheet, and it may not be flat"))
      .output(PropertyDef::intProp("crossingFaces")
                  .description("How many faces may cross others: those with the mark that ubertopo.complex.setCrossing "
                               "sets"))
      .output(PropertyDef::intProp("crossingUnused")
                  .description("How many of them bound a solid, so that the mark does nothing. 0 also if the faces' "
                               "regions couldn't be built"))
      .output(pairs("crossings",
                    "The faces that cross, touch or lie on each other with permission, each pair once, up to 256. Empty "
                    "if valid is false"))
      .output(PropertyDef::boolProp("crossingsMore")
                  .description("True if there are more pairs than crossings lists. The search stopped there"))
      .output(pairs("crossingsJoined",
                    "Those of the pairs in crossings whose faces are joined by edges: a path leads from one to the other "
                    "from face to face over shared edges, through any faces. A shared corner doesn't join"))
      .output(str("crossingsJoinedNote",
                  "What that can mean, if crossingsJoined has any: such a mesh may look closed and still enclose "
                  "nothing. Otherwise empty"));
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
