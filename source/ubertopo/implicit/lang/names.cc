#include "litestl/util/hash.h"
#include "ubertopo/implicit/lang/syntax.h"

namespace ubertopo::implicit::lang {

size_t Names::bucket(std::string_view text) const
{
  uint64_t hash = text.size();
  for (const char c : text) {
    hash = litestl::hash::mixHash(hash ^ uint8_t(c));
  }
  const size_t mask = buckets_.size() - 1;
  size_t i = size_t(hash) & mask;
  while (buckets_[i] != 0 && texts_[buckets_[i] - 1] != text) {
    i = (i + 1) & mask;
  }
  return i;
}

void Names::grow()
{
  const size_t size = buckets_.size() ? 2 * buckets_.size() : 64;
  buckets_.clear();
  buckets_.resize(size);
  for (size_t i = 0; i < texts_.size(); i++) {
    buckets_[bucket(texts_[i])] = int32_t(i) + 1;
  }
}

Name Names::add(std::string_view text)
{
  if (2 * (texts_.size() + 1) > buckets_.size()) {
    grow();
  }
  int32_t &place = buckets_[bucket(text)];
  if (place == 0) {
    texts_.append(text);
    place = int32_t(texts_.size());
  }
  return place - 1;
}

Name Names::find(std::string_view text) const
{
  return buckets_.size() ? buckets_[bucket(text)] - 1 : -1;
}

} // namespace ubertopo::implicit::lang
