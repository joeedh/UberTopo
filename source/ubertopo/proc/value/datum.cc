#include "ubertopo/proc/value/datum.h"

#include "ubertopo/proc/value/bytes.h"
#include "ubertopo/proc/value/grid.h"

#include <cstring>

namespace ubertopo::proc {

static Hash128 hash_value(const TypeDef &type, const Value &v)
{
  Hasher128 h(ident::tag::ProcValue);
  h.str(view(type.name));
  int numbers = 0;
  switch (type.kind) {
  case TypeKind::Bool:
    h.boolean(v.b);
    break;
  case TypeKind::Int:
    h.i64(v.i);
    break;
  case TypeKind::Enum:
    /* the name, as the index depends on the table */
    h.str(view(type.items[int(v.i)]));
    break;
  case TypeKind::String:
    h.str(view(v.s));
    break;
  case TypeKind::Float:
    numbers = 1;
    break;
  case TypeKind::Vec2:
    numbers = 2;
    break;
  case TypeKind::Vec3:
    numbers = 3;
    break;
  case TypeKind::Vec4:
    numbers = 4;
    break;
  case TypeKind::Snapshot:
    h.u64(v.rows.size());
    for (const SnapshotRow &row : v.rows) {
      h.h128(row.id);
      for (int c = 0; c < type.columns; c++) {
        h.f64_bits(row.v[c]);
      }
    }
    break;
  case TypeKind::List: {
    /* as list_fns() hashes one that a node gave */
    const List *list = as_list(v.object.get());
    h.h128(list ? list->hash() : type.list->empty_hash);
    break;
  }
  case TypeKind::Grid:
    /* with the size, though the hash covers the right one: a text with a wrong size must not find the
     * results for the right one in the cache */
    h.h128(grid_hash(v)).i64(v.grid.rows).i64(v.grid.columns);
    break;
  default:
    break;
  }
  for (int c = 0; c < numbers; c++) {
    h.f64_bits(v.f[c]);
  }
  return h.finish();
}

Datum::Datum(const OpTable &table, const Value &v)
{
  if (v.is_none()) {
    return;
  }
  Data *d = litestl::alloc::New<Data>("proc datum");
  d->type = v.type;
  d->value = v;
  d->content = hash_value(*table.type(v.type), v);
  d->hash = d->content;
  d_ = Shared<const Data>(d);
}

/* The bytes of several levels, which are hashed together, as that is faster than one number at a time. */
struct LevelBytes {
  /* an id and a level with their tags; 64 of them, so that the hash gets whole words */
  static constexpr size_t kLevel = 22;
  uint8_t bytes[64 * kLevel];
  size_t size = 0;
  void put(const void *data, size_t n)
  {
    memcpy(bytes + size, data, n);
    size += n;
  }
};

static void hash_levels(const Vector<IdBook::Level, 1> &all, Hasher128 &h)
{
  LevelBytes some;
  for (const IdBook::Level &l : all) {
    litestl::hash::canonical::h128(some, l.id);
    litestl::hash::canonical::i32(some, l.level);
    if (some.size == sizeof(some.bytes)) {
      h.raw_bytes(some.bytes, some.size);
      some.size = 0;
    }
  }
  h.raw_bytes(some.bytes, some.size);
}

Datum::Datum(const OpTable &table, TypeId type, ObjectPtr object, IdBook book, bool has_ids, bool with_levels)
{
  const TypeDef &t = *table.type(type);
  Hasher128 h(ident::tag::ProcValue);
  h.str(view(t.name));
  t.fns.hash(*object, h);
  Data *d = litestl::alloc::New<Data>("proc datum");
  d->type = type;
  d->object = std::move(object);
  d->book = std::move(book);
  d->book.others.contract();
  d->book.pairs.contract();
  d->has_ids = has_ids;
  d->content = h.finish();
  d->hash = d->content;
  if (has_ids && with_levels) {
    Hasher128 levels(ident::tag::ProcLevels);
    levels.h128(d->content).i32(d->book.depth).u64(d->book.others.size());
    hash_levels(d->book.others, levels);
    d->hash = levels.finish();
  }
  d_ = Shared<const Data>(d);
}

const Value &Datum::value() const
{
  static const Value none;
  return d_ ? d_->value : none;
}

int64_t Datum::data_bytes(const Object &data)
{
  const Data &d = static_cast<const Data &>(data);
  return kBlockBytes + int64_t(sizeof(Data)) + heap_bytes(d.value.s) + heap_bytes(d.value.rows) +
         exact_bytes(d.book.others) + exact_bytes(d.book.pairs);
}

int64_t Datum::own_bytes() const
{
  return d_ ? data_bytes(*d_) : 0;
}

const IdBook &Datum::book() const
{
  static const IdBook none;
  return d_ ? d_->book : none;
}

} // namespace ubertopo::proc
