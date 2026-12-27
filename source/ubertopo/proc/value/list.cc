#include "ubertopo/proc/value/list.h"

#include "ubertopo/proc/run/op_call.h"
#include "ubertopo/proc/value/bytes.h"

#include "litestl/util/map.h"

#include <cmath>

namespace ubertopo::proc {

/* ---- List ---- */

Value List::value(int entry, int field) const
{
  const ListType::Field &f = type_->fields[field];
  Value v;
  v.type = f.type;
  if (f.kind == TypeKind::String) {
    v.s = text(entry, field);
  }
  else if (const int count = components(f.kind)) {
    for (int c = 0; c < count; c++) {
      v.f[c] = number(entry, field, c);
    }
  }
  else {
    v.i = whole(entry, field);
    v.b = f.kind == TypeKind::Bool && v.i != 0;
    v.i = f.kind == TypeKind::Bool ? 0 : v.i;
  }
  return v;
}

bool List::has_key(int entry) const
{
  const int key = type_->key;
  if (key < 0) {
    return false;
  }
  return type_->fields[key].kind == TypeKind::Int ? whole(entry, key) != 0 : text(entry, key).size() > 0;
}

int64_t List::bytes() const
{
  int64_t sum = kBlockBytes + int64_t(sizeof(List)) + heap_bytes(wholes_) + heap_bytes(floats_) + heap_bytes(strings_);
  for (const string &s : strings_) {
    sum += heap_bytes(s);
  }
  return sum;
}

static Hasher128 start_hash(const ListType &type, int entries)
{
  Hasher128 h(ident::tag::ProcList);
  h.str(view(type.name)).u64(type.fields.size());
  for (const ListType::Field &f : type.fields) {
    h.str(view(f.name));
  }
  h.u64(uint64_t(entries));
  return h;
}

/* ---- ListBuilder ---- */

bool ListBuilder::full()
{
  if (list_.size_ < kMaxListEntries) {
    return false;
  }
  fault(ValueFault::TooLarge);
  return true;
}

void ListBuilder::append(const Value *values)
{
  if (full()) {
    return;
  }
  const ListType &type = *list_.type_;
  for (size_t i = 0; i < type.fields.size(); i++) {
    const ListType::Field &f = type.fields[i];
    const Value &v = values[i];
    const bool fits = v.type == f.type &&
                      (f.kind != TypeKind::Enum || (v.i >= 0 && size_t(v.i) < f.items.size()));
    if (!fits) {
      fault(ValueFault::WrongType);
    }
    if (f.kind == TypeKind::String) {
      list_.strings_.append(fits ? v.s : string());
    }
    else if (const int count = components(f.kind)) {
      for (int c = 0; c < count; c++) {
        const double x = fits ? v.f[c] : 0;
        if (!std::isfinite(x)) {
          fault(ValueFault::NotFinite);
        }
        list_.floats_.append(x);
      }
    }
    else {
      list_.wholes_.append(!fits ? 0 : f.kind == TypeKind::Bool ? int64_t(v.b) : v.i);
    }
  }
  list_.size_++;
}

void ListBuilder::append(const List &list)
{
  if (list.type_.get() != list_.type_.get()) {
    return fault(ValueFault::WrongType);
  }
  if (list.fault_ != ValueFault::Ok) {
    fault(list.fault_);
  }
  if (list.size_ > kMaxListEntries - list_.size_) {
    return fault(ValueFault::TooLarge);
  }
  list_.wholes_.concat(list.wholes_);
  list_.floats_.concat(list.floats_);
  list_.strings_.concat(list.strings_);
  list_.size_ += list.size_;
}

ListPtr ListBuilder::finish()
{
  const ListType &type = *list_.type_;
  Hasher128 h = start_hash(type, list_.size_);
  for (int e = 0; e < list_.size_; e++) {
    for (int i = 0; i < int(type.fields.size()); i++) {
      const ListType::Field &f = type.fields[i];
      if (f.kind == TypeKind::String) {
        h.str(view(list_.text(e, i)));
      }
      else if (const int count = components(f.kind)) {
        for (int c = 0; c < count; c++) {
          h.f64_bits(list_.number(e, i, c));
        }
      }
      else if (f.kind == TypeKind::Enum) {
        /* the name, as the index depends on the table */
        h.str(view(f.items[int(list_.whole(e, i))]));
      }
      else if (f.kind == TypeKind::Bool) {
        h.boolean(list_.boolean(e, i));
      }
      else {
        h.i64(list_.whole(e, i));
      }
    }
  }
  list_.hash_ = h.finish();
  return ListPtr(litestl::alloc::New<List>("proc list", std::move(list_)));
}

/* ---- Keys and places ---- */

const char *list_fault_text(ValueFault fault)
{
  static_assert(kMaxListEntries == 65536);
  switch (fault) {
  case ValueFault::Ok:
    break;
  case ValueFault::WrongType:
    return "the list has another type, or a value that isn't of its field's type";
  case ValueFault::NotFinite:
    return "a number in the list isn't finite";
  case ValueFault::TooLarge:
    return "a list can't have more than 65536 entries";
  }
  return "";
}

bool name_entries(const List &list, Vector<PersistentId> &out, string &why)
{
  const ListType &type = list.type();
  out.clear();
  why = string();
  if (list.fault() != ValueFault::Ok) {
    why = list_fault_text(list.fault());
    return false;
  }
  litestl::util::Map<PersistentId, int> keys;
  for (int e = 0; e < list.size(); e++) {
    if (!list.has_key(e)) {
      out.append(ident::derive(ident::tag::ProcEntry, std::string_view("place"), int64_t(e)));
      continue;
    }
    const bool whole = type.fields[type.key].kind == TypeKind::Int;
    constexpr std::string_view word = "key";
    const PersistentId name = whole
                                  ? ident::derive(ident::tag::ProcEntry, word, list.whole(e, type.key))
                                  : ident::derive(ident::tag::ProcEntry, word, view(list.text(e, type.key)));
    if (const int *first = keys.lookup_ptr(name)) {
      append(why, "entries ");
      append_int(why, *first);
      append(why, " and ");
      append_int(why, e);
      append(why, " have the key ");
      if (whole) {
        append_int(why, list.whole(e, type.key));
      }
      else {
        append_excerpt(why, view(list.text(e, type.key)));
      }
      return false;
    }
    keys.insert(name, e);
    out.append(name);
  }
  return true;
}

/* ---- The type ---- */

void finish_list_type(ListType &type)
{
  type.wholes = type.floats = type.strings = 0;
  for (ListType::Field &f : type.fields) {
    const int count = components(f.kind);
    int &used = f.kind == TypeKind::String ? type.strings : count > 0 ? type.floats : type.wholes;
    f.at = used;
    used += count > 0 ? count : 1;
  }
  type.empty_hash = start_hash(type, 0).finish();
}

TypeFns list_fns()
{
  TypeFns f;
  f.hash = [](const Object &v, Hasher128 &h) { h.h128(as_list(&v)->hash()); };
  f.ids = [](const Object &, IdList &) {};
  f.rename = [](const Object &v, const IdMap &, string &) { return ObjectPtr(&v); };
  f.write = [](const Object &, string &) {};
  f.read = [](const ReadContext &, std::string_view, string &why) {
    why = "a list has no form as bytes";
    return ObjectPtr();
  };
  f.bytes = [](const Object &v) { return as_list(&v)->bytes(); };
  return f;
}

/* ---- What ops do with lists ---- */

/* The entries of input `before`, and then those of @p own. */
static ListPtr join(const ListTypePtr &type, const List *before, const List *own)
{
  if (before && !(own && own->size() > 0) && &before->type() == type.get()) {
    return ListPtr(before);
  }
  if (own && !(before && before->size() > 0) && &own->type() == type.get()) {
    return ListPtr(own);
  }
  ListBuilder b(type);
  for (const List *list : {before, own}) {
    if (list) {
      b.append(*list);
    }
  }
  return b.finish();
}

Records OpCall::join_records(const ListTypePtr &type, const List *own, int before)
{
  const List *first = before >= 0 && given(before) ? as_list(inputs_[before].object()) : nullptr;
  Records out;
  out.list = join(type, first, own);
  string why;
  if (!name_entries(*out.list, out.names, why)) {
    if (first && first->size() > 0) {
      append(why, " (the first ");
      append_int(why, first->size());
      append(why, " are those of ");
      append(why, view(op_->inputs[before].name));
      append(why, ")");
    }
    fail(std::move(why), first ? before : -1);
    return Records();
  }
  return out;
}

Records OpCall::records(int param, int before)
{
  const TypeId type = op_->params[param].type;
  if (before >= 0 && op_->inputs[before].type != type) {
    fail("the op joins lists of two types", before);
    return Records();
  }
  return join_records(table_->type(type)->list, as_list(params_[param]->object.get()), before);
}

void add_list_entry(OpCall &call)
{
  const ListTypePtr type = call.table().type(call.op().outputs[0].type)->list;
  Vector<Value> values;
  int input = 1, param = 0;
  for (const ListType::Field &f : type->fields) {
    values.append(f.kind == TypeKind::Enum ? call.param(param++) : call.input(input++).value());
  }
  ListBuilder b(type);
  b.append(values.data());
  const ListPtr entry = b.finish();
  if (const Records r = call.join_records(type, entry.get(), 0)) {
    call.give(0, r.list);
  }
}

} // namespace ubertopo::proc
