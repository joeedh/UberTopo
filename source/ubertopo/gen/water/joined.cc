/* Which waters are one. */

#include "ubertopo/gen/water/joined.h"

#include <algorithm>

namespace ubertopo::water {

JoinedWaters joined_waters(const Vector<WaterSource> &sources, const Vector<uint16_t> &marks, int fine_columns)
{
  JoinedWaters out;
  const int count = int(sources.size());
  /* lakes in the order of their levels, so that those with one level lie together */
  Vector<int> order;
  for (int i = 0; i < count; i++) {
    out.water.append(i);
    out.is_level.append(uint8_t(sources[i].kind == WaterKind::Lake));
    out.has_rivers = out.has_rivers || sources[i].kind == WaterKind::River;
    if (sources[i].kind == WaterKind::Lake) {
      order.append(i);
    }
  }
  std::sort(order.begin(), order.end(), [&](int a, int b) {
    return sources[a].level != sources[b].level ? sources[a].level < sources[b].level : a < b;
  });
  for (int i = 1; i < int(order.size()); i++) {
    if (sources[order[i]].level == sources[order[i - 1]].level) {
      out.water[order[i]] = out.water[order[i - 1]];
    }
  }
  if (!out.has_rivers) {
    return out;
  }
  const auto first_of = [&](int source) {
    while (out.water[source] != source) {
      source = out.water[source];
    }
    return source;
  };
  const auto join = [&](int a, int b) {
    if (a == 0 || b == 0 || a == b || sources[a - 1].kind == sources[b - 1].kind) {
      return;
    }
    const bool swap = sources[a - 1].kind == WaterKind::Lake;
    const JoinedWaters::Contact contact{swap ? b : a, swap ? a : b};
    if (out.contacts.size() > 0 && out.contacts.last() == contact) {
      return;
    }
    out.contacts.append(contact);
    const int one = first_of(a - 1), other = first_of(b - 1);
    out.water[std::max(one, other)] = std::min(one, other);
  };
  const int rows = int(marks.size()) / fine_columns;
  for (int row = 0; row < rows; row++) {
    const uint16_t *here = marks.data() + size_t(row) * size_t(fine_columns);
    const uint16_t *next = row + 1 < rows ? here + fine_columns : nullptr;
    for (int c = 0; c < fine_columns; c++) {
      const bool more = c + 1 < fine_columns;
      if (more) {
        join(here[c], here[c + 1]);
      }
      if (next) {
        join(here[c], next[c]);
        if (more) {
          join(here[c], next[c + 1]);
          join(here[c + 1], next[c]);
        }
      }
    }
  }
  std::sort(out.contacts.begin(), out.contacts.end(), [](const auto &a, const auto &b) {
    return a.river != b.river ? a.river < b.river : a.lake < b.lake;
  });
  out.contacts.resize(size_t(std::unique(out.contacts.begin(), out.contacts.end()) - out.contacts.begin()));
  /* the first source of each water is before the others */
  Vector<uint8_t> falls;
  falls.resize(size_t(count));
  std::fill(falls.begin(), falls.end(), uint8_t(0));
  for (int i = 0; i < count; i++) {
    out.water[i] = first_of(i);
    falls[out.water[i]] |= uint8_t(sources[i].kind == WaterKind::River);
  }
  for (int i = 0; i < count; i++) {
    out.is_level[i] = uint8_t(!falls[out.water[i]]);
  }
  return out;
}

} // namespace ubertopo::water
