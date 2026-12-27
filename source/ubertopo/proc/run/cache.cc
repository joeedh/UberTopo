#include "ubertopo/proc/run/cache.h"

#include "ubertopo/proc/value/bytes.h"
#include "ubertopo/proc/value/grid.h"

#include <algorithm>

namespace ubertopo::proc {

/* A slot of 24 bytes and its control byte in a Map that is between 7/16 and 7/8 full. */
static constexpr int64_t kSlotBytes = 40;

void Cache::clear()
{
  const int64_t limit = limit_;
  *this = Cache();
  limit_ = limit;
}

Vector<Hash128> Cache::keys() const
{
  Vector<Hash128> out;
  for (int i = oldest_; i >= 0; i = entries_[i].newer) {
    out.append(entries_[i].key);
  }
  return out;
}

void Cache::link(int i)
{
  entries_[i].older = newest_;
  entries_[i].newer = -1;
  (newest_ >= 0 ? entries_[newest_].newer : oldest_) = i;
  newest_ = i;
}

void Cache::unlink(int i)
{
  const Entry &e = entries_[i];
  (e.older >= 0 ? entries_[e.older].newer : oldest_) = e.newer;
  (e.newer >= 0 ? entries_[e.newer].older : newest_) = e.older;
}

const Vector<Datum, 1> *Cache::find(const Hash128 &key)
{
  const int *known = index_.lookup_ptr(key);
  if (!known) {
    return nullptr;
  }
  const int i = *known;
  if (i != newest_) {
    unlink(i);
    link(i);
  }
  return &entries_[i].values;
}

void list_parts(const OpTable &table, const Datum &v, Vector<Part> &out)
{
  out.clear();
  const Object *object = v.held_object();
  const auto parts = object ? table.type(v.type())->fns.parts : nullptr;
  if (parts) {
    parts(*object, out);
  }
}

static int64_t estimate(const OpTable &table, TypeId type, const Object &object)
{
  const TypeDef &t = *table.type(type);
  return t.kind == TypeKind::Grid ? as_grid(&object)->bytes() : t.fns.bytes(object);
}

int64_t Cache::object_bytes(const OpTable &table, TypeId type, const Object &object) const
{
  const Held *held = objects_.lookup_ptr(&object);
  return held ? held->bytes : estimate(table, type, object);
}

int64_t Cache::part_bytes(const Part &part) const
{
  const Held *held = objects_.lookup_ptr(part.object);
  return held ? held->bytes : part.bytes(*part.object);
}

template <typename Bytes> void Cache::hold(const Object *object, const Bytes &bytes)
{
  if (Held *held = objects_.lookup_ptr(object)) {
    held->holders++;
    return;
  }
  const Held first{bytes(), 1};
  bytes_ += first.bytes + kSlotBytes;
  objects_.insert(object, first);
}

void Cache::let_go(const Object *object)
{
  Held *held = objects_.lookup_ptr(object);
  if (held && --held->holders == 0) {
    bytes_ -= held->bytes + kSlotBytes;
    objects_.remove(object);
  }
}

void Cache::insert(const OpTable &table, const Hash128 &key, const Vector<Datum, 1> &values)
{
  Entry e;
  e.key = key;
  e.values = values;
  e.bytes = int64_t(sizeof(Entry)) + kSlotBytes + heap_bytes(e.values);
  Vector<Part> parts;
  for (const Datum &v : e.values) {
    e.bytes += v.own_bytes();
    if (const Object *object = v.held_object()) {
      hold(object, [&] { return estimate(table, v.type(), *object); });
      list_parts(table, v, parts);
      for (const Part &part : parts) {
        hold(part.object, [&] { return part.bytes(*part.object); });
      }
    }
  }
  bytes_ += e.bytes;
  const int i = int(entries_.size());
  entries_.append(std::move(e));
  index_.insert(key, i);
  link(i);
  peak_ = std::max(peak_, entries_.size());
}

void Cache::remove_at(const OpTable &table, int i)
{
  unlink(i);
  Entry &e = entries_[i]; /* still holds the values, so their parts are there */
  Vector<Part> parts;
  for (const Datum &v : e.values) {
    if (const Object *object = v.held_object()) {
      let_go(object);
      list_parts(table, v, parts);
      for (const Part &part : parts) {
        let_go(part.object);
      }
    }
  }
  bytes_ -= e.bytes;
  index_.remove(e.key);

  /* the last entry takes the place */
  const int last = int(entries_.size()) - 1;
  if (i != last) {
    const Entry &moved = entries_[last];
    (moved.older >= 0 ? entries_[moved.older].newer : oldest_) = i;
    (moved.newer >= 0 ? entries_[moved.newer].older : newest_) = i;
    index_.add_overwrite(moved.key, i);
  }
  entries_.remove_at(i, true);
}

bool Cache::remove(const OpTable &table, const Hash128 &key)
{
  if (const int *known = index_.lookup_ptr(key)) {
    remove_at(table, *known);
    return true;
  }
  return false;
}

Cache::Thrown Cache::trim(const OpTable &table)
{
  Thrown out;
  const int64_t before = bytes_;
  while (bytes_ > limit_ && oldest_ >= 0) {
    remove_at(table, oldest_);
    out.entries++;
  }
  out.bytes = before - bytes_;
  if (entries_.size() < peak_ / 4) {
    shrink();
  }
  return out;
}

/* The tables keep their size when entries go. */
void Cache::shrink()
{
  entries_.contract();
  peak_ = entries_.size();
  litestl::util::Map<Hash128, int> index;
  index.reserve(entries_.size());
  for (int i = 0; i < int(entries_.size()); i++) {
    index.insert(entries_[i].key, i);
  }
  index_ = std::move(index);
  litestl::util::Map<const Object *, Held> objects;
  objects.reserve(objects_.size());
  for (const auto &pair : objects_) {
    objects.insert(pair.key, pair.value);
  }
  objects_ = std::move(objects);
}

} // namespace ubertopo::proc
