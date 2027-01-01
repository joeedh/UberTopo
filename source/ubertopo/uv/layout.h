#pragma once

/* UV layouts (plan 2026-12-02-uv-generation §4.2, D4, P7).
 *
 * A layout is a named set of dynamic columns, one per role of UvFamily,
 * named "uv.<escaped layout name>.<role>":
 *
 *   coord  coedge  float2    UV of the face corner at the coedge's start vertex;
 *                            unset (the canonical quiet NaN) by default
 *   seam   edge    bool      input seam
 *   pin    coedge  bool      input pin; the target is the coedge's coord
 *   chart  face    uint32    output chart index; NONE until a solve sets it
 *   page   face    uint32    output atlas page (non-UDIM modes)
 *
 * A layout exists when its coord column does. Any non-empty byte string is a
 * layout name ("UVMap.001" is stored as "uv.UVMap%2E001.coord"); only
 * UvFamily::encode and decode escape names. The core has no active or
 * default layout: every call names one (P7).
 *
 * Unset UVs: a corner without a UV holds unset_uv(), the canonical quiet NaN
 * (bits 0x7FC00000) in both components. It is coord's default, so columns
 * that ensure or create_layout make, and corners an editor makes with no
 * source (make_face, add_hole, a closed imprint, the inner vertices of an
 * open imprint), are unset. NaN never compares equal, so unset corners never
 * join islands, and interpolating from an unset corner gives unset: the Interp
 * mix canonicalises NaN results, so a new corner next to an unset one gets
 * exactly these bits on every platform. Any other non-finite UV is a fault.
 *
 * Reading (LayoutView): uv_state() tells Set, Unset and Fault apart; readers
 * treat a fault as unset, and the metrics report it. A missing seam or pin
 * column reads as all false; a pin whose target is not set is ignored and
 * counted (resolve_pin).
 *
 * Writing outside an editor (create_layout(k, ...), ensure, column writes)
 * is an outside write: it moves k.version() and clears an editor's journal
 * (P5). create_layout(Editor&, ...) adds the columns as one barrier
 * transaction instead. */

#include <bit>
#include <cmath>
#include <cstdint>
#include <span>
#include <string_view>
#include <string>
#include <type_traits>
#include <vector>

#include "litestl/attr/bool_column.h"
#include "litestl/attr/schema.h"
#include "litestl/math/vector.h"
#include "litestl/util/string.h"
#include "litestl/util/vector.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/topo/edit/editor.h"
#include "ubertopo/topo/edit/propagate.h"

namespace ubertopo::uv {

namespace attr = litestl::attr;
using litestl::math::double2;
using litestl::math::float2;
using litestl::util::StrLiteral;

/** The bits of each component of an unset UV: the canonical quiet NaN, the
 * one the attribute mixes produce (litestl attr/value_ops.h). */
inline constexpr uint32_t kUnsetUvBits = 0x7FC00000u;

/** An unset UV: kUnsetUvBits in both components. */
inline float2 unset_uv()
{
  const float c = std::bit_cast<float>(kUnsetUvBits);
  return float2(c, c);
}

/** True only for unset_uv(), compared bit for bit. */
inline bool is_unset_uv(const float2 &v)
{
  return std::bit_cast<uint32_t>(v[0]) == kUnsetUvBits && std::bit_cast<uint32_t>(v[1]) == kUnsetUvBits;
}

/** True if both components are finite: the UV is set. */
inline bool finite_uv(const float2 &v)
{
  return std::isfinite(v[0]) && std::isfinite(v[1]);
}

enum class UvState : uint8_t {
  Set,   /* both components finite */
  Unset, /* unset_uv() */
  Fault, /* any other non-finite value: read as unset, and reported */
};

inline UvState uv_state(const float2 &v)
{
  return finite_uv(v) ? UvState::Set : (is_unset_uv(v) ? UvState::Unset : UvState::Fault);
}

/** uv.L.coord: unset until something writes the corner. */
struct CoordRole : attr::Role<"coord", attr::Column<float2>, topo::CoedgeSchema> {
  static float2 default_value()
  {
    return unset_uv();
  }
};

/** uv.L.chart: NONE until a solve assigns the face a chart. */
struct ChartRole : attr::Role<"chart", attr::Column<uint32_t>, topo::FaceSchema> {
  static uint32_t default_value()
  {
    return topo::NONE;
  }
};

/** The UV family. A role's tag is the schema of the domain it lives on. */
using UvFamily = attr::AttrFamily<"uv",
                                  CoordRole,
                                  attr::Role<"seam", attr::BoolColumn, topo::EdgeSchema>,
                                  attr::Role<"pin", attr::BoolColumn, topo::CoedgeSchema>,
                                  ChartRole,
                                  attr::Role<"page", attr::Column<uint32_t>, topo::FaceSchema>>;

template <StrLiteral R> using RoleDef = UvFamily::role<R>;
template <StrLiteral R> using RoleColumn = typename RoleDef<R>::column_type;

/** The editor group of role R's domain. */
template <StrLiteral R> constexpr topo::Grp role_grp()
{
  using Tag = typename RoleDef<R>::tag;
  if constexpr (std::is_same_v<Tag, topo::CoedgeSchema>) {
    return topo::Grp::Coedges;
  }
  else if constexpr (std::is_same_v<Tag, topo::EdgeSchema>) {
    return topo::Grp::Edges;
  }
  else {
    static_assert(std::is_same_v<Tag, topo::FaceSchema>, "uv: a role on an unknown domain");
    return topo::Grp::Faces;
  }
}

/** The attribute group role R lives on. */
template <StrLiteral R> attr::AttrGroup &role_group(topo::ComplexBase &k)
{
  constexpr topo::Grp g = role_grp<R>();
  if constexpr (g == topo::Grp::Coedges) {
    return k.coedges.group();
  }
  else if constexpr (g == topo::Grp::Edges) {
    return k.edges.group();
  }
  else {
    return k.faces.group();
  }
}
template <StrLiteral R> const attr::AttrGroup &role_group(const topo::ComplexBase &k)
{
  return role_group<R>(const_cast<topo::ComplexBase &>(k));
}

/** Role R's column of layout @p layout, created with the role's default if
 * missing. Null for an empty name, or if the name holds another column. */
template <StrLiteral R> RoleColumn<R> *ensure(topo::ComplexBase &k, std::string_view layout)
{
  return UvFamily::ensure<R>(role_group<R>(k), layout);
}
/** Role R's column of layout @p layout; null if missing or of another type. */
template <StrLiteral R> RoleColumn<R> *find(topo::ComplexBase &k, std::string_view layout)
{
  return UvFamily::find<R>(role_group<R>(k), layout);
}
template <StrLiteral R> const RoleColumn<R> *find(const topo::ComplexBase &k, std::string_view layout)
{
  return UvFamily::find<R>(role_group<R>(k), layout);
}

/* The same on a domain the caller already holds: a role used on a domain it
 * doesn't live on is a compile error. */
template <StrLiteral R, typename S> RoleColumn<R> *ensure(topo::Domain<S> &d, std::string_view layout)
{
  static_assert(std::is_same_v<typename RoleDef<R>::tag, S>, "uv: this role lives on another domain");
  return UvFamily::ensure<R>(d.group(), layout);
}
template <StrLiteral R, typename S> RoleColumn<R> *find(topo::Domain<S> &d, std::string_view layout)
{
  static_assert(std::is_same_v<typename RoleDef<R>::tag, S>, "uv: this role lives on another domain");
  return UvFamily::find<R>(d.group(), layout);
}
template <StrLiteral R, typename S> const RoleColumn<R> *find(const topo::Domain<S> &d, std::string_view layout)
{
  static_assert(std::is_same_v<typename RoleDef<R>::tag, S>, "uv: this role lives on another domain");
  return UvFamily::find<R>(d.group(), layout);
}

/** Decoded names of the layouts on @p k, in byte order. */
litestl::util::Vector<litestl::util::string> layouts(const topo::ComplexBase &k);
bool has_layout(const topo::ComplexBase &k, std::string_view name);
/** Creates layout @p name's input columns (coord, seam, pin); columns that
 * exist are kept. False, with nothing added, for an empty name or when a
 * name it needs holds a column of another type, default or flags. chart and
 * page are made by ensure<"chart"> / ensure<"page"> when a solve writes them. */
bool create_layout(topo::ComplexBase &k, std::string_view name);
/** Whether every column of layout @p name is missing or has its role's type,
 * default and flags, so that no ensure_column for the layout is refused. */
bool layout_columns_ok(const topo::ComplexBase &k, std::string_view name);
/** Removes every column of layout @p name on the coedge, edge and face
 * groups, whatever its role or type. Returns how many were removed. */
uint32_t remove_layout(topo::ComplexBase &k, std::string_view name);

namespace detail {
template <StrLiteral R>
void want_column(const topo::ComplexBase &k,
                 std::string_view name,
                 bool wanted,
                 std::vector<topo::ColumnEdit> &edits,
                 uint32_t &missing)
{
  using D = RoleDef<R>;
  if (wanted) {
    const litestl::util::string col = UvFamily::column_name<R>(name);
    missing += role_group<R>(k).find_any(std::string_view(col)) ? 0 : 1;
    edits.push_back(topo::ColumnEdit::add<typename D::column_type>(role_grp<R>(), std::string_view(col),
                                                                   D::default_value(), D::flags));
  }
}
} // namespace detail

/** Role R's column of @p layout through Editor::ensure_column: added as a
 * barrier transaction (undo removes it), or Ok with no transaction if it
 * exists. BadArgument for an empty name or a conflicting column,
 * OpenTransaction inside a transaction. */
template <StrLiteral R, geom::CoordType C> topo::EditCode ensure_column(topo::Editor<C> &ed, std::string_view layout)
{
  using D = RoleDef<R>;
  if (layout.empty()) {
    return topo::EditCode::BadArgument;
  }
  const litestl::util::string col = UvFamily::column_name<R>(layout);
  return ed.template ensure_column<typename D::column_type>(role_grp<R>(), std::string_view(col), D::default_value(),
                                                            D::flags);
}
/** Some of a layout's columns. */
struct LayoutColumns {
  bool coord = false, seam = false, pin = false, chart = false, page = false;
};
/** Adds those of @p which that layout @p name lacks, all in one barrier
 * transaction (@p id; 0 if none was missing). @p added counts them.
 * BadArgument, with nothing added, for an empty name or a conflicting column;
 * OpenTransaction inside a transaction. */
template <geom::CoordType C>
topo::EditCode ensure_columns(topo::Editor<C> &ed,
                              std::string_view name,
                              const LayoutColumns &which,
                              uint64_t *id = nullptr,
                              uint32_t *added = nullptr)
{
  if (id) {
    *id = 0;
  }
  if (added) {
    *added = 0;
  }
  if (name.empty()) {
    return topo::EditCode::BadArgument;
  }
  std::vector<topo::ColumnEdit> edits;
  uint32_t missing = 0;
  const topo::ComplexBase &k = ed.complex();
  detail::want_column<"coord">(k, name, which.coord, edits, missing);
  detail::want_column<"seam">(k, name, which.seam, edits, missing);
  detail::want_column<"pin">(k, name, which.pin, edits, missing);
  detail::want_column<"chart">(k, name, which.chart, edits, missing);
  detail::want_column<"page">(k, name, which.page, edits, missing);
  const topo::EditCode c = ed.edit_columns(edits, id);
  if (added && c == topo::EditCode::Ok) {
    *added = missing;
  }
  return c;
}
/** create_layout through an editor: coord, seam and pin in one barrier
 * transaction. */
template <geom::CoordType C> topo::EditCode create_layout(topo::Editor<C> &ed, std::string_view name)
{
  return ensure_columns(ed, name, {.coord = true, .seam = true, .pin = true});
}

/** The edits that remove layout @p name: every column under its name, in any
 * group and of any role. Empty if there is none. */
template <geom::CoordType C>
std::vector<topo::ColumnEdit> remove_edits(const topo::Complex<C> &k, std::string_view name)
{
  std::vector<topo::ColumnEdit> out;
  for (uint32_t g = 0; g < topo::kGroupCount; g++) {
    for (const litestl::util::string &c : UvFamily::instance_columns(topo::group_of(k, topo::Grp(g)), name)) {
      out.push_back(topo::ColumnEdit::remove(topo::Grp(g), std::string_view(c)));
    }
  }
  return out;
}
/** The edits that rename the same columns to layout @p to, which must not be
 * empty. The editor refuses them if a new name is taken. */
template <geom::CoordType C>
std::vector<topo::ColumnEdit> rename_edits(const topo::Complex<C> &k, std::string_view name, std::string_view to)
{
  const litestl::util::string from_prefix = UvFamily::prefix(name), to_prefix = UvFamily::prefix(to);
  std::vector<topo::ColumnEdit> out = remove_edits(k, name);
  for (topo::ColumnEdit &e : out) {
    e = topo::ColumnEdit::rename(e.group, e.name,
                                 std::string(std::string_view(to_prefix)) + e.name.substr(size_t(from_prefix.size())));
  }
  return out;
}

/** Adds layout @p name's propagation rules (§4.2) after those already in
 * @p rules, so a caller's own rule for the same column wins (find() returns
 * the first match). The rules, for the editor and for CSG:
 *  - coord: Split and Reverse copy; a corner at a new vertex (Interp)
 *    interpolates its neighbours (float2's default, made explicit);
 *  - seam: Split copies, so both halves of a split seam stay seams. Merge is
 *    an OR over the sources (MixPolicy::Custom with a CustomMixFn), so an edge
 *    that join_edge or weld makes is a seam if any of its parts was;
 *  - pin: Split, Merge and Reverse copy, so a corner that moves to another
 *    coedge keeps its pin; Interp sets the default, so a corner at a new
 *    vertex is never pinned;
 *  - chart and page: Split and Merge copy. */
void add_propagation_rules(topo::PropagationRules &rules, std::string_view name);
topo::PropagationRules propagation_rules(std::string_view name);

/** A corner's pin, with the state of its target (UvState). Only Pinned
 * counts; the other pinned states are ignored and reported (§4.2). */
enum class PinState : uint8_t {
  Unpinned,
  Pinned, /* pinned, with a set target */
  Unset,  /* pinned, but the target is unset */
  Fault,  /* pinned, but the target is a fault */
};

/** Read access to one layout. Short-lived: column pointers don't survive
 * adding or removing columns, or undoing an editor barrier. */
struct LayoutView {
  const attr::Column<float2> *coord = nullptr;
  const attr::BoolColumn *seam = nullptr;
  const attr::BoolColumn *pin = nullptr;

  /** Empty (false) if @p name has no coord column. */
  static LayoutView of(const topo::ComplexBase &k, std::string_view name);

  explicit operator bool() const
  {
    return coord != nullptr;
  }
  const float2 &uv(uint32_t c) const
  {
    return (*coord)[c];
  }
  UvState uv_state(uint32_t c) const
  {
    return uv::uv_state((*coord)[c]);
  }
  /** Returns true for a set, finite UV, and false for an unset or faulty one. */
  bool has_uv(uint32_t c) const
  {
    return finite_uv((*coord)[c]);
  }
  bool is_seam(uint32_t e) const
  {
    return seam && attr::get_bool(*seam, e);
  }
  bool is_pinned(uint32_t c) const
  {
    return pin && attr::get_bool(*pin, c);
  }
  PinState pin_state(uint32_t c) const
  {
    if (!is_pinned(c)) {
      return PinState::Unpinned;
    }
    switch (uv_state(c)) {
      case UvState::Set:
        return PinState::Pinned;
      case UvState::Unset:
        return PinState::Unset;
      case UvState::Fault:
        break;
    }
    return PinState::Fault;
  }
};

/** The pin of one UV vertex (§4.2), from the coedges that share it. */
struct PinTarget {
  enum class Kind : uint8_t {
    None, /* no coedge pinned with a set target */
    Hard, /* every pinned coedge has the same target */
    Soft, /* the targets disagree: a soft target at their mean (a conflict) */
  };
  Kind kind = Kind::None;
  double2 target = double2(0.0, 0.0);
  uint32_t pinned = 0;  /* coedges pinned with a set target */
  uint32_t ignored = 0; /* coedges pinned with an unset target or a fault */
};

/** Pins of @p coedges, which share one UV vertex. Targets agree if they
 * compare equal as floats; a soft target is their mean, summed in double in
 * the order given. */
PinTarget resolve_pin(const LayoutView &v, std::span<const uint32_t> coedges);

} // namespace ubertopo::uv
