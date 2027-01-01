#include "ubertopo/gen/road/gap_rows.h"

#include "ubertopo/proc/nodes/columns/column_call.h"

#include <algorithm>

namespace ubertopo::road {

using namespace proc;

bool read_gaps(OpCall &call, int input, Vector<GapRow> &out)
{
  const Collection &items = call.object<Collection>(input);
  const Cells *from = number_column(call, input, "from");
  const Cells *to = from ? number_column(call, input, "to") : nullptr;
  if (!to) {
    return false;
  }
  const bool has_keys = items.find("key") != nullptr;
  const Cells *keys = has_keys ? typed_column(call, input, "key", CellType::String) : nullptr;
  if (has_keys && !keys) {
    return false;
  }
  const auto refuse = [&](int row, std::string_view what) {
    fail_row(call, *items.ids(), row, what, input);
    return false;
  };
  Vector<int> by_key;
  for (int row = 0; row < items.size(); row++) {
    const double begin = from->as_float(row), end = to->as_float(row);
    if (!std::isfinite(begin) || !std::isfinite(end)) {
      return refuse(row, "has a gap without a beginning or an end");
    }
    const std::string_view key = keys ? keys->text(row) : std::string_view();
    if (keys && key.empty()) {
      return refuse(row, "has an empty `key`");
    }
    by_key.append(row);
    out.append(GapRow{make_string(key), begin, end});
  }
  if (keys) {
    std::sort(by_key.begin(), by_key.end(), [&](int a, int b) {
      return keys->text(a) != keys->text(b) ? keys->text(a) < keys->text(b) : a < b;
    });
    for (int i = 1; i < int(by_key.size()); i++) {
      const std::string_view key = keys->text(by_key[i]);
      if (key == keys->text(by_key[i - 1])) {
        string what = "has the `key` ";
        append_excerpt(what, key);
        append(what, ", which another gap has too");
        return refuse(by_key[i], view(what));
      }
    }
  }
  std::sort(out.begin(), out.end(), [](const GapRow &a, const GapRow &b) {
    return a.from != b.from ? a.from < b.from : a.to != b.to ? a.to < b.to : view(a.key) < view(b.key);
  });
  for (int i = 0; !keys && i < int(out.size()); i++) {
    append_int(out[i].key, i + 1);
  }
  return true;
}

} // namespace ubertopo::road
