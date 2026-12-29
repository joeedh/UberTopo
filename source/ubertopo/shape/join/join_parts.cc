#include "ubertopo/shape/join/join_parts.h"

#include "ubertopo/csg/evaluate.h"
#include "ubertopo/topo/validate.h"

#include "litestl/util/map.h"

#include <algorithm>

namespace ubertopo::shape {

using ident::kNoId;
using ident::PersistentId;
using litestl::util::Map;
using topo::Occupancy;

/* ---- The texts ---- */

string body_fault_text(const BodyFault &fault)
{
  switch (fault.kind) {
  case BodyFault::Kind::None:
    break;
  case BodyFault::Kind::Face:
    return string("a face ") + fault.text;
  case BodyFault::Kind::Overlap:
    return "faces that meet at an edge lie on each other";
  case BodyFault::Kind::Touching:
    return "faces touch or cross where they share no edge";
  case BodyFault::Kind::Open:
  case BodyFault::Kind::NoSpace:
  case BodyFault::Kind::OneRoom:
  case BodyFault::Kind::TwoRooms:
    return "the faces enclose other spaces than they should";
  case BodyFault::Kind::Other:
    return fault.text;
  }
  return string();
}

string issue_text(const topo::ValidationReport &report)
{
  const topo::ValidateCode code = report.issues[0].code;
  const std::string_view text = topo::validate_code_text(code);
  return proc::make_string(text.size() > 0 ? text : std::string_view(topo::validate_code_name(code)));
}

static const char *union_fault_text(csg::CsgCode code)
{
  switch (code) {
  case csg::CsgCode::OutOfRange:
    return "together they reach too far";
  case csg::CsgCode::RoundingFailed:
    return "what comes out isn't valid once its points are rounded to the grid";
  default:
    return "the union fails";
  }
}

/* ---- The operands ---- */

/* An operand's faces have their place as the draw key, which the union copies to the faces that it makes of them. */
static PersistentId place_as_key(size_t part, size_t face)
{
  PersistentId key;
  key.lo = part;
  key.hi = face;
  return key;
}

/* Adds the part @p i of the list to the tree. */
static bool add_operand(const PartToJoin &part, size_t i, PersistentId top, csg::OperandStore &store,
                        csg::CsgTree &tree, string &why)
{
  BodyParts parts = placed_parts(*part.part);
  for (size_t face = 0; face < parts.faces.size(); face++) {
    parts.faces[face].draw_key = place_as_key(i, face);
  }
  Body body;
  uint32_t bent = 0;
  BodyFault fault;
  if (!build_body(std::move(parts), body, bent, fault)) {
    why = body_fault_text(fault);
    return false;
  }
  csg::CsgLeaf leaf;
  leaf.thin = part.part->own->thin;
  leaf.rules = csg::occupancy_rules(body.k);
  leaf.operand = store.add(std::move(body.k));
  tree.add_leaf(part.id, top, leaf);
  return true;
}

/* ---- The result ---- */

/* What is in a region of the result. The union calls an unknown space solid, so the operand is asked. */
static Occupancy inside_of(const csg::BoolReport &report, const csg::CsgTree &tree, const csg::OperandStore &store,
                           uint32_t region)
{
  const uint32_t solid = report.output.regions[region].solid;
  if (solid == csg::kVoid) {
    return Occupancy::Empty;
  }
  const csg::LabelSource &from = report.label_source[solid];
  return topo::occupancy(*store.find(tree.leaf(report.leaf_ids[from.leaf])->operand), topo::RegionRef(from.region));
}

/* One side of a face. It belongs to one region, so the smallest one around a region tells it from all others. */
struct RegionFace {
  PersistentId id;
  int side = 0;

  bool operator<(const RegionFace &b) const
  {
    return id == b.id ? side < b.side : id < b.id;
  }
};

/* Gives each region an id and says what is in it. The union has no name for the gaps between parts. Two pieces of a
 * space have one name if they share the face that they would be told apart by, so then the second gets another one. */
static void name_spaces(const Body &body, const csg::BoolReport &report, const csg::CsgTree &tree,
                        const csg::OperandStore &store, JoinedParts &out)
{
  constexpr uint32_t kOutside = 0;
  struct Region {
    PersistentId id;
    RegionFace first;
    bool seen = false;
  };
  Vector<Region> regions;
  regions.resize(body.k.regions.capacity());
  Vector<uint32_t> region_of; /* by face and side */
  body.k.faces.for_each_live([&](uint32_t i) {
    const BodyParts::Face &face = out.parts.faces[region_of.size() / 2];
    for (int side = 0; side < 2; side++) {
      const uint32_t number = body.k.region(topo::FaceRef(i), side).i;
      region_of.append(number);
      Region &region = regions[number];
      const RegionFace here{face.id, side};
      if (!region.seen || here < region.first) {
        region.first = here;
      }
      region.seen = true;
      region.id = face.side[side];
    }
  });
  Vector<uint32_t> order;
  for (uint32_t i = 0; i < regions.size(); i++) {
    if (regions[i].seen && i != kOutside) {
      order.append(i);
    }
  }
  std::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) {
    return regions[a].id == regions[b].id ? regions[a].first < regions[b].first : regions[a].id < regions[b].id;
  });
  out.parts.inside.clear();
  regions[kOutside].id = kNoId;
  PersistentId last = kNoId;
  for (const uint32_t number : order) {
    Region &region = regions[number];
    const bool gap = region.id == kNoId, again = region.id == last;
    last = region.id;
    if (gap || again) {
      region.id = ident::derive(ident::tag::BoolRegion, gap ? "gap" : "piece", region.id, region.first.id,
                                region.first.side);
    }
    const Occupancy inside = inside_of(report, tree, store, number);
    if (inside != Occupancy::Unknown) {
      out.parts.inside.append({region.id, inside});
    }
    if (gap) {
      out.gaps.append(region.id);
    }
  }
  for (size_t i = 0; i < region_of.size(); i++) {
    out.parts.faces[i / 2].side[i % 2] = regions[region_of[i]].id;
  }
}

static bool comes_before(const GridPoint &a, const GridPoint &b)
{
  return std::lexicographical_compare(a.x, a.x + 3, b.x, b.x + 3);
}

/* The corners of each face, sorted by where they are. */
static Vector<Vector<GridPoint>> sorted_corners(const BodyParts &parts)
{
  Vector<Vector<GridPoint>> out;
  size_t corner = 0, loop = 0;
  for (const BodyParts::Face &face : parts.faces) {
    Vector<GridPoint> points;
    for (const size_t end = loop + face.loops; loop < end; loop++) {
      for (const size_t last = corner + parts.loop_sizes[loop]; corner < last; corner++) {
        const auto p = geom::to_double3<geom::Lattice>(parts.vertices[parts.corners[corner]].at);
        points.append(GridPoint{{int64_t(p[0]), int64_t(p[1]), int64_t(p[2])}});
      }
    }
    std::sort(points.begin(), points.end(), comes_before);
    out.append(std::move(points));
  }
  return out;
}

/* Finds the face that each one was, and numbers the pieces of those that were cut. */
static void find_sources(std::span<const PartToJoin> list, JoinedParts &out)
{
  const Vector<Vector<GridPoint>> corners = sorted_corners(out.parts);
  Vector<uint32_t> order;
  for (uint32_t i = 0; i < out.parts.faces.size(); i++) {
    order.append(i);
    const PersistentId key = out.parts.faces[i].draw_key;
    out.from.append(FaceFrom{uint32_t(key.lo), uint32_t(key.hi), 0});
  }
  std::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) {
    const FaceFrom &x = out.from[a], &y = out.from[b];
    if (x.part != y.part || x.face != y.face) {
      return x.part != y.part ? x.part < y.part : x.face < y.face;
    }
    return std::lexicographical_compare(corners[a].begin(), corners[a].end(), corners[b].begin(), corners[b].end(),
                                        comes_before);
  });
  for (size_t i = 1; i < order.size(); i++) {
    const FaceFrom &before = out.from[order[i - 1]];
    FaceFrom &face = out.from[order[i]];
    face.piece = before.part == face.part && before.face == face.face ? before.piece + 1 : 0;
  }
  for (size_t i = 0; i < out.from.size(); i++) {
    out.from[i].part = list[out.from[i].part].number;
    out.parts.faces[i].draw_key = kNoId;
    out.parts.faces[i].thickness = 0;
  }
}

/* ---- Joining ---- */

static void blame_all(std::span<const PartToJoin> list, JoinFault &fault)
{
  for (const PartToJoin &part : list) {
    fault.parts.append(part.number);
  }
}

bool join_parts(std::span<const PartToJoin> list, JoinedParts &out, JoinFault &fault)
{
  csg::OperandStore store;
  csg::CsgTree tree;
  /* the id of the union isn't in any name */
  const PersistentId top = ident::derive(ident::tag::BoolTree, "body.realize", list[0].id);
  tree.add_op(top, kNoId, csg::Op::Union);
  for (size_t i = 0; i < list.size(); i++) {
    if (!add_operand(list[i], i, top, store, tree, fault.text)) {
      fault.parts.append(list[i].number);
      return false;
    }
  }
  Body body;
  body.classes.append(string());
  body.materials.append(string());
  const csg::BoolOptions options; /* it checks the result, and repairs one that rounding has made invalid */
  csg::BoolReport report;
  const csg::CsgCode code = csg::evaluate(tree, store, options, body.k, report);
  if (code == csg::CsgCode::BadOperand) {
    for (const PartToJoin &part : list) {
      if (part.id == report.node) {
        const auto &k = *store.find(tree.leaf(part.id)->operand);
        const topo::ValidationReport found = topo::validate(k, topo::ValidateLevel::Global, topo::CrossingRule::Never);
        fault.parts.append(part.number);
        fault.text = found.ok() ? string(union_fault_text(code)) : issue_text(found);
        return false;
      }
    }
  }
  if (code != csg::CsgCode::Ok || !parts_of(body, out.parts)) {
    blame_all(list, fault);
    fault.text = union_fault_text(code);
    return false;
  }
  name_spaces(body, report, tree, store, out);
  find_sources(list, out);
  return true;
}

} // namespace ubertopo::shape
