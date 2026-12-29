#include "ubertopo/dcc/proc/generated_row_keys.h"

#include "ubertopo/proc/value/sort_ids.h"

#include "litestl/util/map.h"

#include <algorithm>
#include <functional>

namespace ubertopo::dcc {

using ident::PersistentId;
using proc::string;

GeneratedRowKeys::GeneratedRowKeys(std::span<const shape::PlacedBody> bodies, const proc::CopyRowKeys &copies)
{
  litestl::util::Map<PersistentId, int> places; /* in parts_ */
  litestl::util::Map<string, int> known;
  const auto place_of = [&](const string &key) {
    if (const int *old = known.lookup_ptr(key)) {
      return *old;
    }
    const int place = int(texts_.size());
    known.add(key, place);
    texts_.append(key);
    return place;
  };
  for (const shape::PlacedBody &body : bodies) {
    const string *copy_row = copies.find(body.id);
    const bool wires = body.content().k.faces.capacity() == 0; /* only a face can be asked for its keys */
    if (wires || (body.row_key.size() == 0 && !copy_row)) {
      continue;
    }
    const int *old = places.lookup_ptr(body.id);
    const int place = old ? *old : int(parts_.size());
    if (!old) {
      places.add(body.id, place);
      parts_.append(Part{body.id});
    }
    Part &part = parts_[place];
    if (part.row < 0 && body.row_key.size() > 0) {
      part.row = place_of(body.row_key);
    }
    if (part.copy_row < 0 && copy_row) {
      part.copy_row = place_of(*copy_row);
    }
  }
  proc::sort_by_id(parts_, &Part::placement);
}

std::string_view GeneratedRowKeys::text(PersistentId placement, int Part::*which) const
{
  const Part *end = parts_.data() + parts_.size();
  const Part *at = std::ranges::lower_bound(parts_.data(), end, placement, std::less<>(), &Part::placement);
  const int place = at != end && at->placement == placement ? at->*which : -1;
  return place < 0 ? std::string_view() : proc::view(texts_[place]);
}

std::string_view GeneratedRowKeys::row_key(PersistentId placement) const
{
  return text(placement, &Part::row);
}

std::string_view GeneratedRowKeys::copy_row_key(PersistentId placement) const
{
  return text(placement, &Part::copy_row);
}

int64_t GeneratedRowKeys::bytes() const
{
  int64_t sum = int64_t(sizeof(*this) + parts_.size() * sizeof(Part));
  for (const string &one : texts_) {
    sum += int64_t(sizeof(string) + one.size());
  }
  return sum;
}

} // namespace ubertopo::dcc
