#pragma once

/* ColumnEdit: one change to a complex's dynamic columns, for
 * Editor::edit_columns (plan 2026-12-21-uv-layout-commands). */

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "litestl/attr/column.h"
#include "ubertopo/topo/edit/edit_types.h"

namespace ubertopo::topo {

struct ColumnEdit {
  enum class Kind : uint8_t { Add, Remove, Rename };
  Kind kind = Kind::Add;
  Grp group = Grp::Verts;
  std::string name;
  /** Rename: the new name. */
  std::string to;
  /** Add: the column's type, default (type->value_size bytes) and flags. */
  const litestl::attr::ColumnType *type = nullptr;
  std::vector<uint8_t> def;
  litestl::attr::ColumnFlags flags{};

  template <typename Col>
  static ColumnEdit add(Grp g,
                        std::string_view name,
                        const typename Col::value_type &def = {},
                        litestl::attr::ColumnFlags flags = {})
  {
    const uint8_t *d = reinterpret_cast<const uint8_t *>(&def);
    ColumnEdit e;
    e.group = g;
    e.name = name;
    e.type = &Col::static_type();
    e.def.assign(d, d + sizeof(def));
    e.flags = flags;
    return e;
  }
  static ColumnEdit remove(Grp g, std::string_view name)
  {
    ColumnEdit e;
    e.kind = Kind::Remove;
    e.group = g;
    e.name = name;
    return e;
  }
  static ColumnEdit rename(Grp g, std::string_view from, std::string_view to)
  {
    ColumnEdit e;
    e.kind = Kind::Rename;
    e.group = g;
    e.name = from;
    e.to = to;
    return e;
  }
};

} // namespace ubertopo::topo
