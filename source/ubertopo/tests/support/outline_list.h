#pragma once

/* The list of profile.pick, which has the corners of many outlines, for tests. */

#include "proc_prototypes.h"

#include "ubertopo/shape/profile/profile.h"

namespace ubertopo::test {

struct OutlineEntry {
  std::string outline, corner;
  double x = 0, y = 0;
  int64_t ring = 0;
  /** Its key in the list. It may be empty. */
  std::string key = "";
};

inline Value outline_entries(const std::vector<OutlineEntry> &entries, const OpTable &table)
{
  const TypeId type = table.find_type(shape::kOutlineCornerType);
  ListBuilder b(table.type(type)->list);
  for (const OutlineEntry &e : entries) {
    const Value v[6] = {text_value(e.key.c_str()), text_value(e.outline.c_str()), text_value(e.corner.c_str()),
                        number(e.x), number(e.y), whole(e.ring)};
    b.append(v);
  }
  return list_value(type, b.finish());
}

} // namespace ubertopo::test
