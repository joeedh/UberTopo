#pragma once

/** \file
 * A complex's attribute columns, for scripts (forgedcc's script geometry plan
 * §3.6): `ubertopo.complex.listColumns`, `addColumn`, `setColumn` and
 * `readColumn`.
 *
 * - A domain is `verts`, `edges` or `faces`. `readColumn` also reads
 *   `coedges`, `loops` and `regions`, whole only, as their elements have no
 *   keys.
 * - Values are Bytes, little-endian, one value a row, of the size the column's
 *   type gives: `f32x3` is 12 bytes, `bool` one byte, 0 or 1.
 * - A script adds columns of the types in kAddableTypes. It writes only the
 *   columns it could have added: never a builtin (`pos` moves by
 *   setPositions), a topology column, a UV layout's (`uv.*`, whose charts and
 *   pins an unwrap keeps consistent) or one that UberTopo flags for itself.
 *   listColumns says which columns are `writable`.
 * - addColumn is its own undo step, as every column change is (a barrier). A
 *   column already there with that type is refused with AlreadyExists, so a
 *   run that would change nothing leaves no step. setColumn is one undo step, or
 *   none when every element has its value already, to the last bit.
 * - Every input is NotRemembered: a script's run would otherwise fill one it
 *   doesn't give from the last run's.
 *
 * Only C = double is registered, as the rest of the datapath.
 */

#include "ubertopo/dcc/complex_elements.h"
#include "ubertopo/dcc/edit_command.h"
#include "ubertopo/topo/edit/column_edit.h"
#include "ubertopo/topo/edit/same_values.h"
#include "ubertopo/uv/layout.h"

#include "litestl/attr/registry.h"

#include <bit>
#include <string>
#include <string_view>
#include <vector>

namespace ubertopo::dcc {

inline constexpr const char *kComplexListColumnsCommand = "ubertopo.complex.listColumns";
inline constexpr const char *kComplexAddColumnCommand = "ubertopo.complex.addColumn";
inline constexpr const char *kComplexSetColumnCommand = "ubertopo.complex.setColumn";
inline constexpr const char *kComplexReadColumnCommand = "ubertopo.complex.readColumn";

/** The value types addColumn makes (the plan's D2): litestl's type keys. */
inline constexpr std::string_view kAddableTypes[] = {"f32",   "f64",   "i32",   "u32", "f32x2",
                                                     "f32x3", "f64x2", "f64x3", "bool"};

namespace columns_detail {

static_assert(std::endian::native == std::endian::little, "column values cross as little-endian bytes");

using elements_detail::refused;
using coredcc::StatusCode;

struct Domain {
  std::string_view name;
  topo::Grp g;
  /** Its elements have keys, so addColumn and setColumn take it. */
  bool keyed;
};

inline constexpr Domain kDomains[] = {{"verts", topo::Grp::Verts, true},     {"edges", topo::Grp::Edges, true},
                                      {"coedges", topo::Grp::Coedges, false}, {"loops", topo::Grp::Loops, false},
                                      {"faces", topo::Grp::Faces, true},     {"regions", topo::Grp::Regions, false}};

inline std::string string_input(const coredcc::PropertyBag &in, const char *name)
{
  const coredcc::PropValue *v = in.get(name);
  return v && !v->isUndefined() ? std::string(v->asString().c_str()) : std::string();
}

/** The `domain` input; @p keyed_only for the commands that write. */
inline coredcc::Result<const Domain *> domain_input(const char *who, const coredcc::PropertyBag &in, bool keyed_only)
{
  const std::string name = string_input(in, "domain");
  for (const Domain &d : kDomains) {
    if (d.name != name) {
      continue;
    }
    if (keyed_only && !d.keyed) {
      return refused(who, StatusCode::InvalidArgument,
                     name + " columns are read only: verts, edges and faces can be written");
    }
    return &d;
  }
  return refused(who, StatusCode::InvalidArgument,
                 "no domain \"" + name + "\": one of verts, edges, faces" +
                     (keyed_only ? "" : ", coedges, loops, regions"));
}

/** The decoded layout and role of UberTopo's UV column @p name; false if it is
 * no layout's, or the layout's name holds a NUL, which a coredcc string can't. */
inline bool uv_layout_of(std::string_view name, std::string &layout, std::string &role)
{
  if (name.substr(0, 3) != "uv.") {
    return false;
  }
  const size_t dot = name.rfind('.'); /* an encoded name has no '.' */
  if (dot <= 2) {
    return false;
  }
  const std::string_view r = name.substr(dot + 1);
  litestl::util::string out;
  if (uv::UvFamily::index_of(r) == uv::UvFamily::npos || !uv::UvFamily::decode(name.substr(3, dot - 3), out)) {
    return false;
  }
  const std::string_view o(out);
  if (o.find('\0') != std::string_view::npos) {
    return false;
  }
  layout = std::string(o);
  role = std::string(r);
  return true;
}

/** Why setColumn may not write column @p i of @p g, or null. */
inline const char *unwritable(const litestl::attr::AttrGroup &g, uint32_t i, topo::Grp grp)
{
  const std::string_view name = g.name(i);
  const litestl::attr::ColumnBase &c = g.column(i);
  if (i < g.builtin_count()) {
    return grp == topo::Grp::Verts && name == "pos" ? "it is builtin: move vertices with setPositions"
                                                    : "it is builtin";
  }
  if (name.substr(0, 1) == ".") {
    return "it is topology";
  }
  if (name.substr(0, 3) == "uv.") {
    return "it is a UV layout's, read only: an unwrap keeps its charts and pins consistent";
  }
  if (c.holds_refs()) {
    return "it holds geometry references";
  }
  if (c.flags() != litestl::attr::ColumnFlags::None) {
    return "UberTopo keeps it for itself";
  }
  return nullptr;
}

inline bool builtin_name(const litestl::attr::AttrGroup &g, std::string_view name)
{
  for (uint32_t i = 0; i < g.builtin_count(); i++) {
    if (g.name(i) == name) {
      return true;
    }
  }
  return false;
}

/** InvalidArgument naming the first byte of @p v that isn't 0 or 1. */
inline coredcc::Status check_bools(const char *who, const char *what, std::span<const uint8_t> v)
{
  for (size_t i = 0; i < v.size(); i++) {
    if (v[i] > 1) {
      return refused(who, StatusCode::InvalidArgument,
                     std::string(what) + "[" + std::to_string(i) + "] is " + std::to_string(v[i]) +
                         ": a bool is 0 or 1");
    }
  }
  return coredcc::Status();
}

/** The values of rows @p rows of @p c back to back, or of every row in row
 * order, dead rows too, when @p rows is null; refused past @p cap bytes. */
inline coredcc::Result<std::vector<uint8_t>> column_bytes(const char *who,
                                                          const litestl::attr::ColumnBase &c,
                                                          const std::vector<uint32_t> *rows,
                                                          size_t cap = coredcc::kBytesMaxSize)
{
  const uint64_t n = rows ? rows->size() : c.size(), e = c.elem_size();
  if (n * e > cap) {
    return refused(who, StatusCode::OutOfRange,
                   std::to_string(n) + " values of " + std::to_string(e) + " bytes are more than the " +
                       std::to_string(cap) + " bytes an output holds; read fewer elements at a time");
  }
  std::vector<uint8_t> out(size_t(n * e));
  for (uint64_t i = 0; i < n; i++) {
    c.get_bytes(rows ? (*rows)[i] : uint32_t(i), out.data() + i * e);
  }
  return out;
}

/** The complex block the `block` input names, for the commands that only read. */
template <geom::CoordType C>
coredcc::Result<const ComplexBlock<C> *> read_block(const char *who, coredcc::Context &ctx)
{
  if (!ctx.library()) {
    return refused(who, StatusCode::FailedPrecondition, "no library");
  }
  const coredcc::PropValue *v = ctx.inputs() ? ctx.inputs()->get("block") : nullptr;
  const coredcc::StableRef *ref = v ? v->tryPointer() : nullptr;
  const bool is_block = ref && ref->owner.kind == coredcc::OwnerKey::Kind::Block;
  const coredcc::BlockHandle h = is_block ? ctx.library()->find(ref->owner.block) : coredcc::BlockHandle();
  if (!h) {
    return refused(who, StatusCode::FailedPrecondition, "block: no such block");
  }
  const coredcc::Datablock *d = ctx.library()->get(h);
  if (!d || d->type() != complex_type<C>()) {
    return refused(who, StatusCode::TypeMismatch, "the target isn't a complex block");
  }
  const ComplexBlock<C> *b = complex_block<C>(*ctx.library(), h);
  if (!b) {
    return refused(who, StatusCode::FailedPrecondition, "the complex block isn't live");
  }
  return b;
}

/** The column `name` of the domain's group, or NotFound. */
inline coredcc::Result<uint32_t> column_input(const char *who,
                                              const coredcc::PropertyBag &in,
                                              const litestl::attr::AttrGroup &g,
                                              const Domain &d)
{
  const std::string name = string_input(in, "name");
  const int i = name.empty() ? -1 : g.index_of(name);
  if (i < 0) {
    return refused(who, StatusCode::NotFound, std::string(d.name) + " have no column \"" + name + "\"");
  }
  return uint32_t(i);
}

/* coredcc wants these of every command; NoUndo keeps the readers out of the
 * history. Also for the readers of complex_validate.h. */
#define UBERTOPO_COLUMN_READER_SLOTS(Self)                                                 \
  void undo(coredcc::Context &)                                                            \
  {                                                                                        \
  }                                                                                        \
  uint64_t byteSize() const                                                                \
  {                                                                                        \
    return sizeof(*this);                                                                  \
  }                                                                                        \
  void discard()                                                                           \
  {                                                                                        \
  }                                                                                        \
  static coredcc::lbt::Struct<Self> *defineBindings()                                      \
  {                                                                                        \
    auto *st = new coredcc::lbt::Struct<Self>("ubertopo::dcc::" #Self, sizeof(Self));      \
    BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));                                          \
    BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));                                            \
    BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));                                            \
    BIND_STRUCT_METHOD(st, byteSize, MARGS());                                             \
    BIND_STRUCT_METHOD(st, discard, MARGS());                                              \
    return st;                                                                             \
  }

} // namespace columns_detail

/** Every column of the six domains, builtins too, as parallel lists. Changes
 * nothing. */
template <geom::CoordType C> struct ComplexListColumns {
  static constexpr const char *kLabel = kComplexListColumnsCommand;

  coredcc::Status canRun(coredcc::Context &ctx) const
  {
    return columns_detail::read_block<C>(kLabel, ctx).status();
  }
  coredcc::Status exec(coredcc::Context &ctx)
  {
    using coredcc::PropValue;
    const coredcc::Result<const ComplexBlock<C> *> b = columns_detail::read_block<C>(kLabel, ctx);
    if (!b.ok()) {
      return b.status();
    }
    const topo::Complex<C> &k = (*b)->complex();
    litestl::util::Vector<PropValue> domains, names, types, sizes, writable, layouts, roles;
    for (const columns_detail::Domain &d : columns_detail::kDomains) {
      const litestl::attr::AttrGroup &g = topo::group_of(k, d.g);
      for (uint32_t i = 0; i < g.column_count(); i++) {
        const litestl::attr::ColumnBase &c = g.column(i);
        std::string layout, role;
        columns_detail::uv_layout_of(g.name(i), layout, role);
        domains.append(PropValue::ofString(d.name));
        names.append(PropValue::ofString(g.name(i)));
        types.append(PropValue::ofString(c.type().key));
        sizes.append(PropValue::ofInt(int64_t(c.elem_size())));
        writable.append(PropValue::ofBool(d.keyed && !columns_detail::unwritable(g, i, d.g)));
        layouts.append(PropValue::ofString(layout));
        roles.append(PropValue::ofString(role));
      }
    }
    CDCC_TRY(ctx.outputs()->set("domains", PropValue::ofList(std::move(domains))));
    CDCC_TRY(ctx.outputs()->set("names", PropValue::ofList(std::move(names))));
    CDCC_TRY(ctx.outputs()->set("types", PropValue::ofList(std::move(types))));
    CDCC_TRY(ctx.outputs()->set("sizes", PropValue::ofList(std::move(sizes))));
    CDCC_TRY(ctx.outputs()->set("writable", PropValue::ofList(std::move(writable))));
    CDCC_TRY(ctx.outputs()->set("layouts", PropValue::ofList(std::move(layouts))));
    return ctx.outputs()->set("roles", PropValue::ofList(std::move(roles)));
  }
  UBERTOPO_COLUMN_READER_SLOTS(ComplexListColumns)
};

/** A column's values, whole or of the elements given, with the version they
 * are of. Changes nothing. */
template <geom::CoordType C> struct ComplexReadColumn {
  static constexpr const char *kLabel = kComplexReadColumnCommand;

  coredcc::Status canRun(coredcc::Context &ctx) const
  {
    return read(ctx).status();
  }
  coredcc::Status exec(coredcc::Context &ctx)
  {
    using coredcc::PropValue;
    coredcc::Result<Read> r = read(ctx);
    if (!r.ok()) {
      return r.status();
    }
    const litestl::attr::ColumnBase &c = *r->column;
    const coredcc::Result<std::vector<uint8_t>> v =
        columns_detail::column_bytes(kLabel, c, r->whole ? nullptr : &r->rows);
    if (!v.ok()) {
      return v.status();
    }
    CDCC_TRY(ctx.outputs()->set("version", PropValue::ofInt(int64_t(r->version))));
    CDCC_TRY(ctx.outputs()->set("type", PropValue::ofString(c.type().key)));
    return ctx.outputs()->set("values", PropValue::ofBytes(std::span<const uint8_t>(v->data(), v->size())));
  }
  UBERTOPO_COLUMN_READER_SLOTS(ComplexReadColumn)

private:
  struct Read {
    const litestl::attr::ColumnBase *column = nullptr;
    bool whole = true;
    std::vector<uint32_t> rows;
    uint64_t version = 0;
  };
  /** The column and the rows to read, or the refusal. */
  static coredcc::Result<Read> read(coredcc::Context &ctx)
  {
    using coredcc::StatusCode;
    using elements_detail::refused;
    const coredcc::Result<const ComplexBlock<C> *> b = columns_detail::read_block<C>(kLabel, ctx);
    if (!b.ok()) {
      return b.status();
    }
    const coredcc::PropertyBag &in = *ctx.inputs();
    const topo::Complex<C> &k = (*b)->complex();
    CDCC_TRY(check_version(kLabel, in, k.version()));
    const coredcc::Result<const columns_detail::Domain *> d = columns_detail::domain_input(kLabel, in, false);
    if (!d.ok()) {
      return d.status();
    }
    const litestl::attr::AttrGroup &g = topo::group_of(k, (*d)->g);
    const coredcc::Result<uint32_t> i = columns_detail::column_input(kLabel, in, g, **d);
    if (!i.ok()) {
      return i.status();
    }
    Read r;
    r.column = &g.column(*i);
    r.version = k.version();
    if (r.column->holds_refs()) {
      return refused(kLabel, StatusCode::InvalidArgument,
                     "the column holds geometry references, which mean nothing outside the complex");
    }
    const coredcc::PropValue *keys = in.get("keys"), *ids = in.get("ids");
    r.whole = !(keys && !keys->isUndefined()) && !(ids && !ids->isUndefined());
    if (!r.whole) {
      if (!(*d)->keyed) {
        return refused(kLabel, StatusCode::InvalidArgument,
                       std::string((*d)->name) + " have no keys: read the column whole");
      }
      coredcc::Result<std::vector<uint32_t>> rows = read_elements(kLabel, in, **b, (*d)->g);
      if (!rows.ok()) {
        return rows.status();
      }
      r.rows = std::move(*rows);
    }
    return r;
  }
};

/** Adds a column to verts, edges or faces, as its own undo step. */
template <geom::CoordType C> struct ComplexAddColumn : EditCommand<C, ComplexAddColumn<C>> {
  using Base = EditCommand<C, ComplexAddColumn<C>>;
  static constexpr const char *kLabel = kComplexAddColumnCommand;

  coredcc::Result<coredcc::BlockHandle> target(coredcc::Context &ctx) const
  {
    return Base::block_input(ctx);
  }
  coredcc::Status canRun(coredcc::Context &ctx) const
  {
    CDCC_TRY(Base::canRun(ctx));
    topo::ColumnEdit e;
    return read(ctx, e);
  }
  coredcc::Status edit(EditSession<C> &s, coredcc::Context &ctx)
  {
    topo::ColumnEdit e;
    CDCC_TRY(read(ctx, e));
    return s.edit_columns(std::span<const topo::ColumnEdit>(&e, 1));
  }

  static coredcc::lbt::Struct<ComplexAddColumn> *defineBindings()
  {
    auto *st = new coredcc::lbt::Struct<ComplexAddColumn>("ubertopo::dcc::ComplexAddColumn", sizeof(ComplexAddColumn));
    UBERTOPO_BIND_EDIT_COMMAND(st);
    return st;
  }

private:
  /** The column to add, or the refusal. */
  coredcc::Status read(coredcc::Context &ctx, topo::ColumnEdit &e) const
  {
    using coredcc::StatusCode;
    using elements_detail::refused;
    const coredcc::PropertyBag &in = *ctx.inputs();
    const ComplexBlock<C> &b = *complex_block<C>(*ctx.library(), *target(ctx));
    const coredcc::Result<const columns_detail::Domain *> d = columns_detail::domain_input(kLabel, in, true);
    if (!d.ok()) {
      return d.status();
    }
    const std::string name = columns_detail::string_input(in, "name");
    const std::string type = columns_detail::string_input(in, "type");
    const std::string where = std::string((*d)->name);
    if (name.empty()) {
      return refused(kLabel, StatusCode::InvalidArgument, "a column needs a name");
    }
    if (name[0] == '.') {
      return refused(kLabel, StatusCode::InvalidArgument, "names that start with '.' are topology's");
    }
    if (name.substr(0, 3) == "uv.") {
      return refused(kLabel, StatusCode::InvalidArgument,
                     "names that start with \"uv.\" are UV layouts', which an unwrap makes");
    }
    bool addable = false;
    for (const std::string_view t : kAddableTypes) {
      addable = addable || t == type;
    }
    if (!addable) {
      return refused(kLabel, StatusCode::InvalidArgument,
                     "no type \"" + type + "\": one of f32, f64, i32, u32, f32x2, f32x3, f64x2, f64x3, bool");
    }
    const litestl::attr::ColumnType *t = litestl::attr::ColumnTypeRegistry::global().find(type);
    if (!t) {
      return refused(kLabel, StatusCode::Internal, "the type " + type + " isn't registered");
    }
    const litestl::attr::AttrGroup &g = topo::group_of(b.complex(), (*d)->g);
    if (columns_detail::builtin_name(g, name)) {
      return refused(kLabel, StatusCode::InvalidArgument, name + " is a builtin column of " + where);
    }
    if (const litestl::attr::ColumnBase *c = g.find_any(name)) {
      const std::string has(c->type().key);
      if (has == type) {
        return refused(kLabel, StatusCode::AlreadyExists, where + " have a column " + name + " already");
      }
      return refused(kLabel, StatusCode::InvalidArgument,
                     where + " have a column " + name + " already, of type " + has + ", not " + type);
    }
    e = topo::ColumnEdit();
    e.group = (*d)->g;
    e.name = name;
    e.type = t;
    e.def.assign(t->value_size, 0);
    const coredcc::PropValue *def = in.get("default");
    if (def && !def->isUndefined()) {
      const std::span<const uint8_t> v = def->asBytes();
      if (v.size() != t->value_size) {
        return refused(kLabel, StatusCode::InvalidArgument,
                       "default has " + std::to_string(v.size()) + " bytes, not the " +
                           std::to_string(t->value_size) + " of one " + type);
      }
      if (type == "bool") {
        CDCC_TRY(columns_detail::check_bools(kLabel, "default", v));
      }
      e.def.assign(v.begin(), v.end());
    }
    return coredcc::Status();
  }
};

/** Writes a column of verts, edges or faces on the elements given, as one undo
 * step. When all of them have these bytes already, it writes nothing and is no
 * step. */
template <geom::CoordType C> struct ComplexSetColumn : EditCommand<C, ComplexSetColumn<C>> {
  using Base = EditCommand<C, ComplexSetColumn<C>>;
  static constexpr const char *kLabel = kComplexSetColumnCommand;

  coredcc::Result<coredcc::BlockHandle> target(coredcc::Context &ctx) const
  {
    return Base::block_input(ctx);
  }
  coredcc::Status canRun(coredcc::Context &ctx) const
  {
    CDCC_TRY(Base::canRun(ctx));
    Write w;
    return read(ctx, w);
  }
  coredcc::Status edit(EditSession<C> &s, coredcc::Context &ctx)
  {
    Write w;
    CDCC_TRY(read(ctx, w));
    CDCC_TRY(s.txn("set column", [&](topo::Editor<C> &ed) {
      const std::span<const uint32_t> rows(w.rows.data(), w.rows.size());
      const litestl::attr::ColumnBase &column = topo::group_of(ed.complex(), w.g).column(w.column);
      return topo::same_values(column, rows, w.values) ? topo::EditCode::Ok :
                                                        ed.set_attr_bulk(w.g, w.column, rows, w.values);
    }));
    ctx.setChangedNothing(s.changed_nothing());
    return ctx.outputs()->set("version", coredcc::PropValue::ofInt(int64_t(s.complex().version())));
  }

  static coredcc::lbt::Struct<ComplexSetColumn> *defineBindings()
  {
    auto *st = new coredcc::lbt::Struct<ComplexSetColumn>("ubertopo::dcc::ComplexSetColumn", sizeof(ComplexSetColumn));
    UBERTOPO_BIND_EDIT_COMMAND(st);
    return st;
  }

private:
  struct Write {
    topo::Grp g = topo::Grp::Verts;
    uint32_t column = 0;
    std::vector<uint32_t> rows;
    std::span<const uint8_t> values; /* the input's bytes */
  };
  /** What to write, or the refusal. */
  coredcc::Status read(coredcc::Context &ctx, Write &w) const
  {
    using coredcc::StatusCode;
    using elements_detail::refused;
    const coredcc::PropertyBag &in = *ctx.inputs();
    const ComplexBlock<C> &b = *complex_block<C>(*ctx.library(), *target(ctx));
    CDCC_TRY(check_version(kLabel, in, b.complex().version()));
    const coredcc::Result<const columns_detail::Domain *> d = columns_detail::domain_input(kLabel, in, true);
    if (!d.ok()) {
      return d.status();
    }
    const litestl::attr::AttrGroup &g = topo::group_of(b.complex(), (*d)->g);
    const coredcc::Result<uint32_t> i = columns_detail::column_input(kLabel, in, g, **d);
    if (!i.ok()) {
      return i.status();
    }
    if (const char *why = columns_detail::unwritable(g, *i, (*d)->g)) {
      return refused(kLabel, StatusCode::InvalidArgument,
                     "the column " + std::string(g.name(*i)) + " of " + std::string((*d)->name) +
                         " can't be written: " + why);
    }
    coredcc::Result<std::vector<uint32_t>> rows = read_elements(kLabel, in, b, (*d)->g);
    if (!rows.ok()) {
      return rows.status();
    }
    if (rows->empty()) {
      return refused(kLabel, StatusCode::InvalidArgument, "no elements given");
    }
    const litestl::attr::ColumnBase &c = g.column(*i);
    const std::span<const uint8_t> v = in.get("values")->asBytes();
    if (uint64_t(v.size()) != uint64_t(rows->size()) * c.elem_size()) {
      return refused(kLabel, StatusCode::InvalidArgument,
                     "values has " + std::to_string(v.size()) + " bytes, not " + std::to_string(c.elem_size()) +
                         " for each of " + std::to_string(rows->size()) + " elements");
    }
    if (c.type().key == "bool") {
      CDCC_TRY(columns_detail::check_bools(kLabel, "values", v));
    }
    w.g = (*d)->g;
    w.column = *i;
    w.rows = std::move(*rows);
    w.values = v;
    return coredcc::Status();
  }
};

/** Registers the four column commands. */
template <geom::CoordType C> coredcc::Status register_complex_columns(coredcc::Runtime &rt)
{
  using coredcc::PropAccess;
  using coredcc::PropertyDef;
  const auto block = [] {
    return PropertyDef::pointerProp("block", coredcc::StructId()).access(PropAccess::NotRemembered);
  };
  const auto str = [](const char *n, const char *what) {
    return PropertyDef::stringProp(n).access(PropAccess::NotRemembered).description(what);
  };
  const char *kDomainWords = "verts, edges or faces";
  const auto list = [](const char *n, PropertyDef item) { return PropertyDef::listProp(n, std::move(item)); };

  CDCC_TRY(coredcc::addNativeCommand<ComplexListColumns<C>>(
               rt,
               coredcc::CommandDef(kComplexListColumnsCommand)
                   .uiName("List Columns")
                   .description("Gives every column of a complex, builtins too, as parallel lists: its domain, "
                                "name, type key, value size, whether setColumn can write it, and a UV layout "
                                "column's decoded layout and role (empty for others). Changes nothing")
                   .flags(coredcc::CommandFlags::NoUndo)
                   .input(block())
                   .output(list("domains", PropertyDef::stringProp("item")))
                   .output(list("names", PropertyDef::stringProp("item")))
                   .output(list("types", PropertyDef::stringProp("item")))
                   .output(list("sizes", PropertyDef::intProp("item")))
                   .output(list("writable", PropertyDef::boolProp("item")))
                   .output(list("layouts", PropertyDef::stringProp("item")))
                   .output(list("roles", PropertyDef::stringProp("item"))))
               .status());
  CDCC_TRY(coredcc::addNativeCommand<ComplexAddColumn<C>>(
               rt,
               coredcc::CommandDef(kComplexAddColumnCommand)
                   .uiName("Add Column")
                   .description("Adds a column to a complex's verts, edges or faces, as its own undo step. "
                                "Refused with AlreadyExists if there is one of that name and type")
                   .input(block())
                   .input(str("domain", kDomainWords))
                   .input(str("name", "Not starting with '.' or \"uv.\", nor a builtin's"))
                   .input(str("type", "f32, f64, i32, u32, f32x2, f32x3, f64x2, f64x3 or bool"))
                   .input(PropertyDef::bytesProp("default")
                              .access(PropAccess::Optional)
                              .access(PropAccess::NotRemembered)
                              .description("One value, little-endian; zero by default")))
               .status());
  coredcc::CommandDef set(kComplexSetColumnCommand);
  set.uiName("Set Column")
      .description("Writes a column of a complex's verts, edges or faces on the elements given, as one undo step, or "
                   "none when they all have these values already. "
                   "values holds one value a element, little-endian, in input order")
      .input(block())
      .input(str("domain", kDomainWords))
      .input(str("name", "A column listColumns gives as writable"));
  add_element_inputs(set);
  set.input(PropertyDef::bytesProp("values").access(PropAccess::NotRemembered));
  add_version_input(set);
  set.output(PropertyDef::intProp("version"));
  CDCC_TRY(coredcc::addNativeCommand<ComplexSetColumn<C>>(rt, std::move(set)).status());

  coredcc::CommandDef rd(kComplexReadColumnCommand);
  rd.uiName("Read Column")
      .description("Reads a column of a complex: of the elements given, in input order, or whole, in row order with "
                   "dead rows, as a view's columns are. Coedge, loop and region columns are read whole. Changes "
                   "nothing")
      .flags(coredcc::CommandFlags::NoUndo)
      .input(block())
      .input(str("domain", "verts, edges, faces, coedges, loops or regions"))
      .input(str("name", "Any column listColumns gives"));
  add_element_inputs(rd);
  add_version_input(rd);
  rd.output(PropertyDef::intProp("version"))
      .output(PropertyDef::stringProp("type"))
      .output(PropertyDef::bytesProp("values"));
  return coredcc::addNativeCommand<ComplexReadColumn<C>>(rt, std::move(rd)).status();
}

} // namespace ubertopo::dcc
