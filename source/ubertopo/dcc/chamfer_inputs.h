#pragma once

/** \file
 * What `ubertopo.complex.chamfer` and its query share (docs/plans/2026-12-30-chamfers/stage-4.md): the inputs, the bytes that
 * name a way, and what a refusal says. The operator is ops/chamfer/chamfer.h. */

#include "ubertopo/dcc/complex_columns.h"
#include "ubertopo/dcc/complex_ops.h"
#include "ubertopo/ops/chamfer/chamfer.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

namespace ubertopo::dcc {

namespace chamfer_detail {

using coredcc::StatusCode;
using elements_detail::refused;
using ident::ElemKind;
using ident::PersistentId;

/* ---- A way as bytes: 1 for the format, then for each pair of planes two times 16 bytes of id and one for the kind ---- */

inline constexpr uint8_t kWayFormat = 1;
inline constexpr size_t kWayPlaneBytes = 17;

/** The kind that each number stands for. Scripts can store ways, so a number never changes its meaning. */
inline constexpr ops::CornerPlaneKind kWayKinds[] = {
    ops::CornerPlaneKind::Face,         ops::CornerPlaneKind::Chamfer,      ops::CornerPlaneKind::EndLikeFace,
    ops::CornerPlaneKind::EndAgainstFace, ops::CornerPlaneKind::EndAlongEdge, ops::CornerPlaneKind::EndAgainstEdge,
    ops::CornerPlaneKind::Patch, /* never in a name, so it is refused */
    ops::CornerPlaneKind::Rim};

inline std::vector<uint8_t> way_bytes(const ops::CornerWayName &way)
{
  std::vector<uint8_t> b = {kWayFormat};
  b.reserve(1 + 2 * kWayPlaneBytes * way.size());
  for (const ops::CornerPlanePair &pair : way) {
    for (const ops::CornerPlane &p : {pair.a, pair.b}) {
      b.resize(b.size() + 16);
      views_detail::put_id(b.data() + b.size() - 16, p.id);
      b.push_back(uint8_t(std::find(std::begin(kWayKinds), std::end(kWayKinds), p.kind) - std::begin(kWayKinds)));
    }
  }
  return b;
}

/** Reads what way_bytes() writes, with the planes and pairs in any order. Returns what is wrong, or an empty string. */
inline std::string read_way(std::span<const uint8_t> b, ops::CornerWayName &out)
{
  if (b.empty()) {
    return "is empty: a way has at least one byte. Leave it out to let the chamfer choose";
  }
  if (b[0] != kWayFormat) {
    return "starts with " + std::to_string(b[0]) + ": the only format is " + std::to_string(kWayFormat);
  }
  if ((b.size() - 1) % (2 * kWayPlaneBytes) != 0) {
    return "has " + std::to_string(b.size()) + " bytes: a way has 1, and 34 for each pair of planes";
  }
  std::vector<ops::CornerPlanePair> pairs;
  for (size_t at = 1; at < b.size(); at += 2 * kWayPlaneBytes) {
    ops::CornerPlane p[2];
    for (size_t i = 0; i < 2; i++) {
      const uint8_t *d = b.data() + at + i * kWayPlaneBytes;
      p[i].id.hi = elements_detail::get_u64_be(d);
      p[i].id.lo = elements_detail::get_u64_be(d + 8);
      if (d[16] >= std::size(kWayKinds) || kWayKinds[d[16]] == ops::CornerPlaneKind::Patch) {
        return "has a plane of the kind " + std::to_string(d[16]) + ", which doesn't exist";
      }
      p[i].kind = kWayKinds[d[16]];
    }
    pairs.push_back({std::min(p[0], p[1]), std::max(p[0], p[1])});
  }
  std::sort(pairs.begin(), pairs.end());
  for (const ops::CornerPlanePair &pair : pairs) {
    out.append(pair);
  }
  return {};
}

/* ---- Refusals ---- */

inline StatusCode status_code(ops::ChamferRefusal r)
{
  using R = ops::ChamferRefusal;
  switch (r) {
    case R::None:
      return StatusCode::Ok;
    case R::NoEdges:
    case R::EdgeTwice:
    case R::BadDistance:
    case R::NotASide:
    case R::BadChoice:
    case R::ValueSize:
    case R::CustomWithoutColumn:
    case R::BadOverride:
      return StatusCode::InvalidArgument;
    case R::DeadEdge:
    case R::NoColumn:
      return StatusCode::NotFound;
    case R::ColumnGroup:
    case R::BadColumn:
    case R::CurvedEdge:
    case R::SurfacedFace:
    case R::BentFace:
    case R::WireEdge:
    case R::ManyFaces:
    case R::VirtualFace:
    case R::FlatEdge:
    case R::FoldedFaces:
    case R::FacesCross:
    case R::EdgesInLine:
    case R::OpenEdge:
    case R::NoWay:
    case R::TooManyPlanes:
    case R::BadCorner:
    case R::TooLong:
    case R::IdTaken:
    case R::Edit:
      return StatusCode::FailedPrecondition;
  }
  return StatusCode::Internal;
}

/** "ubertopo.complex.chamfer: CurvedEdge at edge 91c0…: @p text". Without an id, " at …" is left out. */
inline coredcc::Status refusal(const char *who, ops::ChamferRefusal r, ElemKind kind, PersistentId id, const std::string &text,
                               ElemKind other_kind = ElemKind::Face, PersistentId other = ident::kNoId)
{
  std::string msg = ops::chamfer_refusal_name(r);
  if (id != ident::kNoId) {
    msg += std::string(" at ") + ops_detail::kind_word(kind) + " " + id_key(id);
  }
  if (other != ident::kNoId) {
    msg += std::string(", with ") + ops_detail::kind_word(other_kind) + " " + id_key(other);
  }
  return refused(who, status_code(r), msg + ": " + text);
}

/** @p x > 0 with 3 digits, never rounded up. */
inline std::string rounded_down(double x)
{
  std::string s = short_number(x);
  if (std::strtod(s.c_str(), nullptr) > x) {
    const double step = std::pow(10.0, std::floor(std::log10(x)) - 2);
    s = short_number((std::floor(x / step) + 0.01) * step); /* a little more, so that it isn't rounded to the digit below */
  }
  return s;
}

/** The Status for what ops::chamfer() refused, or ops::chamfer_corners(). @p crossing: the edit was refused because faces
 * would cross. */
inline coredcc::Status refusal(const char *who, const ops::ChamferResult &r, bool crossing = false)
{
  std::string text = r.message;
  if (crossing) {
    text += ". Use a smaller distance.";
  }
  else if (r.refusal == ops::ChamferRefusal::TooLong && r.scale > 0) {
    text += ". The edges are long enough for at most " + rounded_down(r.scale) + " times these distances.";
  }
  return refusal(who, r.refusal, r.issue.kind, r.issue.id, text, r.other_kind, r.other);
}

/* ---- Enums ---- */

inline coredcc::PropertyDef style_items(coredcc::PropertyDef d, bool automatic)
{
  using S = ops::ChamferCornerStyle;
  if (automatic) {
    d.item("AUTOMATIC", int64_t(S::Automatic), "Automatic",
           "Flat where both convex and concave edges are chamfered, otherwise Point");
  }
  d.item("POINT", int64_t(S::Point), "Point", "The chamfers are extended until they meet each other");
  d.item("FLAT", int64_t(S::Flat), "Flat", "A small face through the points where the chamfers' borders meet");
  d.item("SQUARE", int64_t(S::Square), "Square",
         "Each chamfer ends square to its edge, and small faces fill what is left between them");
  return d;
}

inline coredcc::PropertyDef material_items(coredcc::PropertyDef d)
{
  using From = ops::ChamferMaterial::From;
  d.item("AUTOMATIC", int64_t(From::Automatic), "Automatic",
         "From the face on the larger side. At a corner: what most of its chamfers have");
  d.item("SIDE_A", int64_t(From::SideA), "Side A", "From the face on side A");
  d.item("SIDE_B", int64_t(From::SideB), "Side B", "From the face on side B");
  d.item("CUSTOM", int64_t(From::Custom), "Custom", "As Automatic, but with materialValue in the column materialColumn");
  return d;
}

/** Why a corner hasn't the style that was asked for. */
inline coredcc::PropertyDef misfit_items(coredcc::PropertyDef d)
{
  using M = ops::CornerMisfit;
  d.item("NONE", int64_t(M::None), "None", "No style was refused");
  d.item("FACES_CROSS", int64_t(M::FacesCross), "Faces Cross", "Two faces or chamfers would cross or touch each other");
  d.item("FACE_NOT_SIMPLE", int64_t(M::FaceNotSimple), "Face Not Simple",
         "A face or a chamfer would cross or touch itself");
  d.item("PATCH_CROSSES", int64_t(M::PatchCrosses), "Patch Crosses",
         "The small faces at the corner would cross or touch something, or have no area");
  d.item("NO_FAN", int64_t(M::NoFan), "No Fan", "The faces at a new corner wouldn't follow each other around it");
  return d;
}

} // namespace chamfer_detail

/** The inputs of a chamfer, read from a command's bag. It owns what input() points to. */
template <geom::CoordType C> class ChamferInputs {
public:
  ChamferInputs() = default;
  ChamferInputs(const ChamferInputs &) = delete;
  ChamferInputs &operator=(const ChamferInputs &) = delete;

  /** Refuses what can be told without planning. @p who starts each message. Call it once. */
  coredcc::Status read(const char *who, const coredcc::PropertyBag &in, const ComplexBlock<C> &b)
  {
    who_ = who, in_ = &in, b_ = &b;
    if (b.complex().frozen()) {
      return refused(who, StatusCode::FailedPrecondition, "the complex is frozen");
    }
    CDCC_TRY(check_version(who, in, b.complex().version()));
    const coredcc::Result<std::vector<uint32_t>> rows = read_elements(who, in, b, topo::Grp::Edges);
    CDCC_TRY(rows.status());
    if (rows->empty()) {
      return refusal(who, Refusal::NoEdges, ElemKind::Edge, ident::kNoId, "no edges to chamfer");
    }
    for (const uint32_t e : *rows) {
      edges_.push_back({topo::EdgeRef(e), {0, 0}, {}, {}});
    }
    CDCC_TRY(read_distances());
    CDCC_TRY(read_sides());
    column_name_ = ops_detail::optional_string(in, "materialColumn");
    seed_ = ops_detail::optional_string(in, "seed");
    style_ = ops::ChamferCornerStyle(in.get("style")->asEnum());
    std::optional<ops::ChamferMaterial> material;
    CDCC_TRY(read_material("", given(in, "material"), given(in, "materialValue"), material));
    material_ = material.value_or(ops::ChamferMaterial());
    CDCC_TRY(read_edge_materials());
    return read_corners();
  }

  /** What the operator takes. It is valid as long as this object. */
  ops::ChamferInput input() const
  {
    ops::ChamferInput out;
    out.edges = edges_;
    out.corner_style = style_;
    out.choices = choices_;
    out.seed = seed_;
    out.material_column = column_name_;
    out.material = material_;
    out.corner_materials = corner_materials_;
    return out;
  }

private:
  using PropValue = coredcc::PropValue;
  using StatusCode = coredcc::StatusCode;
  using ElemKind = ident::ElemKind;
  using Refusal = ops::ChamferRefusal;

  static coredcc::Status refused(const char *who, StatusCode code, const std::string &what)
  {
    return elements_detail::refused(who, code, what);
  }
  static coredcc::Status refusal(const char *who, Refusal r, ElemKind kind, ident::PersistentId id, const std::string &text)
  {
    return chamfer_detail::refusal(who, r, kind, id, text);
  }
  coredcc::Status wrong(const std::string &what) const
  {
    return refused(who_, StatusCode::InvalidArgument, what);
  }
  ident::PersistentId edge_id(size_t i) const
  {
    return b_->complex().edge_id(edges_[i].edge);
  }

  static std::optional<PropValue> given(const coredcc::PropertyBag &in, const char *name)
  {
    const PropValue *v = in.get(name);
    return v && !v->isUndefined() ? std::optional<PropValue>(*v) : std::nullopt;
  }

  /* Calls fn(i, item) for each item, until one is refused. */
  template <typename F> static coredcc::Status each(const PropValue &list, F &&fn)
  {
    coredcc::Status st;
    list.listEach([&](size_t i, const PropValue &item) {
      st = fn(i, item);
      return st.ok();
    });
    return st;
  }

  coredcc::Status read_distances()
  {
    const std::optional<PropValue> all = given(*in_, "distance"), b = given(*in_, "distanceB"), list = given(*in_, "distances");
    if (all.has_value() == list.has_value()) {
      return wrong(list ? "give distance or distances, not both" :
                          "no distance given: give distance, or distances with two numbers for each edge");
    }
    if (b && !all) {
      return wrong("distanceB is only for use with distance: distances has both sides of each edge");
    }
    const auto check = [&](double d, const std::string &name, ident::PersistentId edge) {
      return std::isfinite(d) && d > 0 ?
                 coredcc::Status() :
                 refusal(who_, Refusal::BadDistance, ElemKind::Edge, edge,
                         name + " is " + short_number(d) + ": a distance has to be larger than 0, and finite");
    };
    if (all) {
      const double d[2] = {all->asFloat(), b ? b->asFloat() : all->asFloat()};
      CDCC_TRY(check(d[0], "distance", ident::kNoId));
      CDCC_TRY(check(d[1], "distanceB", ident::kNoId));
      for (ops::ChamferEdge &e : edges_) {
        e.distance[0] = d[0], e.distance[1] = d[1];
      }
      return coredcc::Status();
    }
    if (list->listSize() != 2 * edges_.size()) {
      return wrong("distances has " + std::to_string(list->listSize()) + " numbers, but it takes " +
                   std::to_string(2 * edges_.size()) + ": for each edge the distance on side A, then on side B");
    }
    return each(*list, [&](size_t i, const PropValue &item) {
      edges_[i / 2].distance[i % 2] = item.asFloat();
      return check(item.asFloat(), "distances[" + std::to_string(i) + "]", edge_id(i / 2));
    });
  }

  /* The row of the element with this id. @p where names the input. */
  coredcc::Status find(topo::Grp g, ident::PersistentId id, const std::string &where, uint32_t &row) const
  {
    const topo::IdLookup l = b_->editor().find_id(g, id);
    if (l.count == 1) {
      row = l.row;
      return coredcc::Status();
    }
    return l.count == 0 ? refused(who_, StatusCode::NotFound,
                                  where + ": no " + elements_detail::group_word(g) + " has the key " + id_key(id)) :
                          refused(who_, StatusCode::FailedPrecondition,
                                  where + ": ambiguous persistent ID " + id_key(id) + ": " + std::to_string(l.count) +
                                      " live elements hold it");
  }
  coredcc::Status find_key(topo::Grp g, const char *key, const std::string &where, uint32_t &row) const
  {
    ident::PersistentId id;
    return parse_id_key(key, &id) ? find(g, id, where, row) :
                                    wrong(where + " isn't a key: a key is 32 lowercase hex digits");
  }

  coredcc::Status read_sides()
  {
    const std::optional<PropValue> keys = given(*in_, "sideKeys"), ids = given(*in_, "sideIds");
    if (keys && ids) {
      return wrong("give sideKeys or sideIds, not both");
    }
    const auto count = [&](size_t n, const char *name) {
      return wrong(std::string(name) + " has " + std::to_string(n) + " faces, but " + std::to_string(edges_.size()) +
                   (edges_.size() == 1 ? " edge is given" : " edges are given"));
    };
    if (keys) {
      if (keys->listSize() != edges_.size()) {
        return count(keys->listSize(), "sideKeys");
      }
      return each(*keys, [&](size_t i, const PropValue &item) {
        const char *key = item.asString().c_str();
        return *key ? find_key(topo::Grp::Faces, key, "sideKeys[" + std::to_string(i) + "]", edges_[i].side_a.i) :
                      coredcc::Status();
      });
    }
    if (ids) {
      const std::span<const uint8_t> b = ids->asBytes();
      if (b.size() % 16 != 0) {
        return wrong("sideIds has " + std::to_string(b.size()) + " bytes, not a multiple of 16");
      }
      if (b.size() / 16 != edges_.size()) {
        return count(b.size() / 16, "sideIds");
      }
      for (size_t i = 0; i < edges_.size(); i++) {
        ident::PersistentId id;
        id.hi = elements_detail::get_u64_be(b.data() + 16 * i);
        id.lo = elements_detail::get_u64_be(b.data() + 16 * i + 8);
        if (id != ident::kNoId) {
          CDCC_TRY(find(topo::Grp::Faces, id, "sideIds[" + std::to_string(i) + "]", edges_[i].side_a.i));
        }
      }
    }
    return coredcc::Status();
  }

  /* @p where: "" or a place such as "corners[2]." */
  coredcc::Status read_material(const std::string &where, const std::optional<PropValue> &from,
                                const std::optional<PropValue> &value, std::optional<ops::ChamferMaterial> &out)
  {
    using From = ops::ChamferMaterial::From;
    const From f = from ? From(from->asEnum()) : From::Automatic;
    if (value && f != From::Custom) {
      return wrong(where + "materialValue is only for the material CUSTOM");
    }
    if (f == From::Custom && !value) {
      return wrong(where + "material is CUSTOM, but there is no materialValue");
    }
    if (!from) {
      return coredcc::Status();
    }
    out.emplace();
    out->from = f;
    if (value) {
      const std::span<const uint8_t> b = value->asBytes();
      const litestl::attr::AttrGroup &g = topo::group_of(b_->complex(), topo::Grp::Faces);
      const int column = column_name_.empty() ? -1 : g.index_of(column_name_);
      if (column >= 0 && std::string_view(g.column(uint32_t(column)).type().key) == "bool") {
        CDCC_TRY(columns_detail::check_bools(who_, (where + "materialValue").c_str(), b));
      }
      out->value = values_.emplace_back(b.begin(), b.end());
    }
    return coredcc::Status();
  }

  coredcc::Status read_edge_materials()
  {
    const std::optional<PropValue> list = given(*in_, "edgeMaterials");
    if (!list) {
      return coredcc::Status();
    }
    std::map<uint32_t, size_t> at;
    for (size_t i = 0; i < edges_.size(); i++) {
      at[edges_[i].edge.i] = i;
    }
    return each(*list, [&](size_t i, const PropValue &item) -> coredcc::Status {
      const std::string place = "edgeMaterials[" + std::to_string(i) + "]";
      uint32_t row = 0;
      CDCC_TRY(find_key(topo::Grp::Edges, item.field("key")->asString().c_str(), place + ".key", row));
      const auto it = at.find(row);
      if (it == at.end()) {
        return refusal(who_, Refusal::BadOverride, ElemKind::Edge, b_->complex().edge_id(topo::EdgeRef(row)),
                       place + " is for an edge that isn't chamfered");
      }
      if (edges_[it->second].material) {
        return refusal(who_, Refusal::BadOverride, ElemKind::Edge, edge_id(it->second),
                       place + " is the second one for this edge");
      }
      return read_material(place + ".", item.field("material"), item.field("materialValue"), edges_[it->second].material);
    });
  }

  coredcc::Status read_corners()
  {
    const std::optional<PropValue> list = given(*in_, "corners");
    if (!list) {
      return coredcc::Status();
    }
    std::set<uint32_t> seen;
    return each(*list, [&](size_t i, const PropValue &item) -> coredcc::Status {
      const std::string place = "corners[" + std::to_string(i) + "]";
      /* also if the entry says nothing else, so that the operator refuses a vertex where no chamfer ends */
      ops::ChamferCornerChoice &c = choices_.emplace_back();
      CDCC_TRY(find_key(topo::Grp::Verts, item.field("key")->asString().c_str(), place + ".key", c.vertex.i));
      const ident::PersistentId id = b_->complex().vert_id(c.vertex);
      if (!seen.insert(c.vertex.i).second) {
        return refusal(who_, Refusal::BadChoice, ElemKind::Vertex, id, place + " is the second one for this vertex");
      }
      if (const std::optional<PropValue> style = item.field("style")) {
        c.style = ops::ChamferCornerStyle(style->asEnum());
      }
      if (const std::optional<PropValue> way = item.field("way")) {
        if (const std::string bad = chamfer_detail::read_way(way->asBytes(), c.way.emplace()); !bad.empty()) {
          return refusal(who_, Refusal::BadChoice, ElemKind::Vertex, id, place + ".way " + bad);
        }
      }
      std::optional<ops::ChamferMaterial> material;
      CDCC_TRY(read_material(place + ".", item.field("material"), item.field("materialValue"), material));
      if (material) {
        corner_materials_.push_back({c.vertex, *material});
      }
      return coredcc::Status();
    });
  }

  const char *who_ = nullptr;
  const coredcc::PropertyBag *in_ = nullptr;
  const ComplexBlock<C> *b_ = nullptr;
  std::vector<ops::ChamferEdge> edges_;
  ops::ChamferCornerStyle style_ = ops::ChamferCornerStyle::Automatic;
  std::vector<ops::ChamferCornerChoice> choices_;
  std::vector<ops::ChamferCornerMaterial> corner_materials_;
  ops::ChamferMaterial material_;
  std::string column_name_, seed_;
  std::deque<std::vector<uint8_t>> values_; /* what the materials' spans point to; a deque's elements don't move */
};

/** Adds all inputs of a chamfer but `block`. */
inline void add_chamfer_inputs(coredcc::CommandDef &def)
{
  using coredcc::PropAccess;
  using coredcc::PropertyDef;
  using namespace chamfer_detail;
  const auto optional = [](PropertyDef p, const char *what) {
    return p.access(PropAccess::Optional).access(PropAccess::NotRemembered).description(what);
  };
  const auto with_default = [](PropertyDef p, const char *what) {
    return p.defaultValue(coredcc::PropValue::ofEnum(0)).access(PropAccess::NotRemembered).description(what);
  };
  const auto field = [](PropertyDef p, const char *what) { return p.access(PropAccess::Optional).description(what); };
  add_element_inputs(def, "The edges to chamfer");
  def.input(optional(PropertyDef::floatProp("distance"),
                     "The distance for all edges, on both sides. It is measured on the face, from the edge to the line where "
                     "the chamfer begins, in the mesh's own units. So it isn't the chamfer's width: on a square edge with "
                     "the distance 1 on both sides, the chamfer is 1.41 wide"));
  def.input(optional(PropertyDef::floatProp("distanceB"),
                     "The distance on side B, if it differs. Then distance is for side A. Give sideKeys or sideIds too, to say "
                     "which side is which"));
  def.input(optional(PropertyDef::listProp("distances", PropertyDef::floatProp("item")),
                     "Instead of distance: two numbers for each edge, the distance on side A, then on side B, in the order of "
                     "the edges"));
  const std::string side =
      "An edge without one gets the face on its left, walking along the edge from the end with the smaller key, seen from "
      "outside. That is hard to guess, so give the sides if the two distances differ or a material comes from a side. Edges in "
      "one straight line share side A: without one of its own, an edge takes it from the chamfered edge of that line with the "
      "smallest key that has one";
  def.input(optional(PropertyDef::listProp("sideKeys", PropertyDef::stringProp("item")),
                     ("The face that is side A of each edge, by its key, in the order of the edges. Empty strings are allowed. " +
                      side)
                         .c_str()));
  def.input(optional(PropertyDef::bytesProp("sideIds"),
                     ("The same as sideKeys as bytes, 16 for each edge. 16 zeros stand for no face. " + side).c_str()));
  def.input(with_default(style_items(PropertyDef::enumProp("style"), true),
                         "How the chamfers meet at all corners. Where FLAT or SQUARE doesn't fit, a corner gets POINT"));
  def.input(with_default(material_items(PropertyDef::enumProp("material")),
                         "Where all chamfers have their material and UVs from. The small faces at corners follow the chamfers "
                         "beside them"));
  def.input(optional(PropertyDef::stringProp("materialColumn"),
                     "The column of the faces that holds the material. CUSTOM writes to it, and the small faces at corners get "
                     "what most chamfers there have in it"));
  def.input(optional(PropertyDef::bytesProp("materialValue"),
                     "For the material CUSTOM: one value of that column, little-endian, as in ubertopo.complex.setColumn"));
  def.input(optional(
      PropertyDef::listProp(
          "edgeMaterials",
          PropertyDef::structProp(
              "edge", {PropertyDef::stringProp("key").description("The edge, one of those that are chamfered"),
                       material_items(PropertyDef::enumProp("material")).description("Instead of the input material"),
                       field(PropertyDef::bytesProp("materialValue"), "For CUSTOM, as the input materialValue")})),
      "Another material for the chamfers of single edges"));
  def.input(optional(
      PropertyDef::listProp(
          "corners",
          PropertyDef::structProp(
              "corner",
              {PropertyDef::stringProp("key").description("The vertex, an end of a chamfered edge"),
               field(style_items(PropertyDef::enumProp("style"), true),
                     "Instead of the input style. If groups of faces touch only at the vertex, it is for all of them"),
               field(PropertyDef::bytesProp("way"),
                     "One of the ways to make the style POINT here, as the output way gives it. Only with POINT or without a "
                     "style, which then means POINT. If groups of faces touch only at the vertex, it goes to the one whose faces "
                     "it names. The others then get POINT with their best way, whatever their style was"),
               field(material_items(PropertyDef::enumProp("material")),
                     "Where the small faces at this corner have their material from. SIDE_A and SIDE_B mean the sides of the "
                     "chamfers there"),
               field(PropertyDef::bytesProp("materialValue"), "For CUSTOM, as the input materialValue")})),
      "What is different at single corners"));
  def.input(optional(PropertyDef::stringProp("seed"),
                     "Part of all new keys. The same seed and edges give the same keys. Use another one if a key is taken"));
  add_version_input(def);
}

} // namespace ubertopo::dcc
