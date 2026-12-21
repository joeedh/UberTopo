#pragma once

/* Editor: column edits as one barrier (plan 2026-12-21-uv-layout-commands).
 * Included by editor.cc only.
 *
 * The OpKind::EditColumns record:
 *  - u: per group, the schema stamp the edits produced (lo, hi; 0 until they
 *    ran, and for a group without one); then six words per edit: kind | group
 *    << 8, flags, and the lengths of its name, new name, type key and default;
 *  - bytes: those four strings, edit after edit. */

#include <set>
#include <string>
#include <utility>

#include "litestl/attr/registry.h"
#include "ubertopo/topo/edit/editor.h"

namespace ubertopo::topo {

namespace edit_detail {

inline constexpr uint32_t kColumnStampWords = 2 * kGroupCount;
inline constexpr uint32_t kColumnEditWords = 6;

/** @p e's column exists with the type, default and flags it asks for. */
inline bool column_as_asked(const litestl::attr::ColumnBase &c, const ColumnEdit &e)
{
  std::vector<uint8_t> cur(c.elem_size());
  c.default_bytes(cur.data());
  return &c.type() == e.type && c.flags() == e.flags && cur == e.def;
}

inline bool is_builtin(const litestl::attr::AttrGroup &g, std::string_view name)
{
  for (uint32_t i = 0; i < g.builtin_count(); i++) {
    if (g.name(i) == name) {
      return true;
    }
  }
  return false;
}

} // namespace edit_detail

template <geom::CoordType C>
EditCode Editor<C>::check_columns(std::span<const ColumnEdit> edits, const char **why) const
{
  const auto bad = [why](const char *what) {
    if (why) {
      *why = what;
    }
    return EditCode::BadArgument;
  };
  std::set<std::pair<uint8_t, std::string>> names; /* each may be in one edit only */
  for (const ColumnEdit &e : edits) {
    if (uint32_t(e.group) >= kGroupCount) {
      return bad("a column edit on no group");
    }
    /* litestl's names end at a NUL */
    if (e.name.empty() || e.name.find('\0') != std::string::npos) {
      return bad("a column edit without a usable name");
    }
    if (!names.insert({uint8_t(e.group), e.name}).second) {
      return bad("two column edits of one name");
    }
    const litestl::attr::AttrGroup &g = group_of(k_, e.group);
    const litestl::attr::ColumnBase *col = g.find_any(e.name);
    if (e.kind == ColumnEdit::Kind::Add) {
      if (!e.type || e.def.size() != e.type->value_size) {
        return bad("a column's default doesn't have its type's size");
      }
      if (col && !edit_detail::column_as_asked(*col, e)) {
        return bad("the name holds a column of another type, default or flags");
      }
      continue;
    }
    if (!col) {
      return bad("no such column");
    }
    if (edit_detail::is_builtin(g, e.name)) {
      return bad("a builtin column can't be removed or renamed");
    }
    if (col->holds_refs()) {
      return bad("a column that holds geometry references can't be removed or renamed");
    }
    if (e.kind == ColumnEdit::Kind::Rename) {
      if (e.to.empty() || e.to.find('\0') != std::string::npos) {
        return bad("a column edit without a usable name");
      }
      if (!names.insert({uint8_t(e.group), e.to}).second) {
        return bad("two column edits of one name");
      }
      if (g.find_any(e.to)) {
        return bad("the new name is taken");
      }
    }
  }
  return EditCode::Ok;
}

template <geom::CoordType C> EditCode Editor<C>::edit_columns(std::span<const ColumnEdit> edits, uint64_t *id)
{
  rep_ = EditReport{};
  if (id) {
    *id = 0;
  }
  const char *why = nullptr;
  if (check_columns(edits, &why) != EditCode::Ok) {
    rep_.code = EditCode::BadArgument;
    rep_.detail = why;
    return rep_.code;
  }
  OpRecord<C> op;
  op.kind = OpKind::EditColumns;
  for (uint32_t i = 0; i < edit_detail::kColumnStampWords; i++) {
    op.u.append(0u);
  }
  bool any = false;
  for (const ColumnEdit &e : edits) {
    if (e.kind == ColumnEdit::Kind::Add && group_of(k_, e.group).find_any(e.name)) {
      continue; /* there, as asked */
    }
    any = true;
    const std::string_view key = e.type ? std::string_view(e.type->key) : std::string_view();
    for (uint32_t w : {uint32_t(e.kind) | uint32_t(e.group) << 8, uint32_t(e.flags), uint32_t(e.name.size()),
                       uint32_t(e.to.size()), uint32_t(key.size()), uint32_t(e.def.size())})
    {
      op.u.append(w);
    }
    op.bytes.insert(op.bytes.end(), e.name.begin(), e.name.end());
    op.bytes.insert(op.bytes.end(), e.to.begin(), e.to.end());
    op.bytes.insert(op.bytes.end(), key.begin(), key.end());
    op.bytes.insert(op.bytes.end(), e.def.begin(), e.def.end());
  }
  return any ? run_barrier(OpKind::EditColumns, id, &op) : EditCode::Ok;
}

template <geom::CoordType C>
EditCode Editor<C>::add_column(Grp g,
                               std::string_view name,
                               const litestl::attr::ColumnType &type,
                               std::span<const uint8_t> def,
                               litestl::attr::ColumnFlags flags,
                               uint64_t *id)
{
  ColumnEdit e;
  e.group = g;
  e.name = name;
  e.type = &type;
  e.def.assign(def.begin(), def.end());
  e.flags = flags;
  return edit_columns({&e, 1}, id);
}

/* Makes the edits @p op records. The first run records the schema stamps they
 * produced in @p op; a redo restores those. A failure leaves the rest to the
 * barrier's rollback. */
template <geom::CoordType C> EditCode Editor<C>::apply_edit_columns(OpRecord<C> &op)
{
  namespace attr = litestl::attr;
  bool touched[kGroupCount] = {};
  size_t at = 0;
  const auto take = [&](uint32_t n) {
    const std::string_view s(reinterpret_cast<const char *>(op.bytes.data()) + at, n);
    at += n;
    return s;
  };
  for (uint32_t i = edit_detail::kColumnStampWords; i < uint32_t(op.u.size()); i += edit_detail::kColumnEditWords) {
    const ColumnEdit::Kind kind = ColumnEdit::Kind(op.u[i] & 0xFF);
    const uint32_t g = op.u[i] >> 8;
    const std::string_view name = take(op.u[i + 2]), to = take(op.u[i + 3]), key = take(op.u[i + 4]),
                           def = take(op.u[i + 5]);
    attr::AttrGroup &gr = group_of(k_, Grp(g));
    touched[g] = true;
    bool ok = false;
    switch (kind) {
      case ColumnEdit::Kind::Add: {
        const attr::ColumnType *type = attr::ColumnTypeRegistry::global().find(key);
        ok = type && gr.ensure_any(name, *type, reinterpret_cast<const uint8_t *>(def.data()), attr::ColumnFlags(op.u[i + 1]));
        break;
      }
      case ColumnEdit::Kind::Remove:
        ok = gr.remove(name);
        break;
      case ColumnEdit::Kind::Rename:
        ok = gr.rename(name, to);
        break;
    }
    if (!ok) {
      return EditCode::BadArgument;
    }
  }
  for (uint32_t g = 0; g < kGroupCount; g++) {
    if (!touched[g]) {
      continue;
    }
    attr::AttrGroup &gr = group_of(k_, Grp(g));
    const uint64_t recorded = uint64_t(op.u[2 * g]) | (uint64_t(op.u[2 * g + 1]) << 32);
    if (recorded != 0) {
      gr.restore_schema_version(recorded);
    }
    else {
      op.u[2 * g] = uint32_t(gr.schema_version());
      op.u[2 * g + 1] = uint32_t(gr.schema_version() >> 32);
    }
  }
  return EditCode::Ok;
}

} // namespace ubertopo::topo
