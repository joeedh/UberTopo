#include "ubertopo/proc/run/ids.h"

#include <algorithm>
#include <functional>

namespace ubertopo::proc {

namespace {

/* Sorts by the id that @p id_of finds in an item. Checking first costs little: a list that isn't in order
 * shows that after a few items. Plain pointers, as Vector's own sort is slower. */
template <typename V, typename IdOf> void sort_by_id(V &items, IdOf id_of)
{
  auto *begin = items.data(), *end = begin + items.size();
  if (!std::ranges::is_sorted(begin, end, std::less<>(), id_of)) {
    std::ranges::sort(begin, end, std::less<>(), id_of);
  }
}

template <typename V> const typename V::value_type *find_by_id(const V &items, PersistentId id)
{
  int lo = 0, hi = int(items.size());
  while (lo < hi) {
    const int mid = lo + (hi - lo) / 2;
    if (items[mid].id < id) {
      lo = mid + 1;
    }
    else {
      hi = mid;
    }
  }
  return lo < int(items.size()) && items[lo].id == id ? &items[lo] : nullptr;
}

/* Every id of a value once, in order. */
bool list_ids(const TypeFns &fns, const Object &object, Vector<PersistentId> &out, string &why)
{
  IdList list;
  fns.ids(object, list);
  sort_by_id(list.elements, std::identity());
  for (size_t i = 0; i < list.elements.size(); i++) {
    if (list.elements[i] == ident::kNoId) {
      why = "an element has no id";
      return false;
    }
    if (i > 0 && list.elements[i] == list.elements[i - 1]) {
      why = "two elements have the id ";
      append_hash(why, list.elements[i]);
      return false;
    }
  }
  if (list.mentions.size() == 0) {
    out = std::move(list.elements);
    return true;
  }
  sort_by_id(list.mentions, std::identity());
  const PersistentId *a = list.elements.data(), *a_end = a + list.elements.size();
  const PersistentId *b = list.mentions.data(), *b_end = b + list.mentions.size();
  out.clear();
  while (a != a_end || b != b_end) {
    const PersistentId id = b == b_end || (a != a_end && *a < *b) ? *a++ : *b++;
    if (out.size() == 0 || !(out[out.size() - 1] == id)) {
      out.append(id);
    }
  }
  return true;
}

using Level = IdBook::Level;
using Pair = IdBook::Pair;

void sort_pairs(Vector<Pair, 1> &pairs)
{
  sort_by_id(pairs, &Pair::id);
  size_t kept = 0;
  for (size_t i = 0; i < pairs.size(); i++) {
    if (kept == 0 || !(pairs[kept - 1].id == pairs[i].id)) {
      pairs[kept++] = pairs[i];
    }
  }
  pairs.resize(kept);
}

/* Appends the pair of @p id, the pair of its inner id, and so on. */
template <typename Find> void follow_pairs(PersistentId id, Find find, Vector<Pair, 1> &out)
{
  while (const Pair *p = find(id)) {
    out.append(*p);
    id = p->inner;
  }
}

/* Leaving (@p leaving) or entering a group. */
bool cross(const OpTable &table, const RuleSwitches &rule, const Datum &v, int64_t node, bool leaving, Datum &out,
           RenameCount &count, string &why)
{
  if (!v.object()) {
    out = v;
    return true;
  }
  const TypeDef &type = *table.type(v.type());
  const IdBook &old = v.book();
  IdBook book;
  book.depth = leaving ? old.depth - 1 : old.depth + 1;
  Vector<PersistentId> ids;
  if (!list_ids(type.fns, *v.object(), ids, why)) {
    return false;
  }

  auto old_pair = [&](PersistentId id) { return old.pair(id); };
  Vector<Level> now;
  IdMap map;
  size_t other = 0; /* both lists are in the order of ids */
  for (const PersistentId &id : ids) {
    while (other < old.others.size() && old.others[other].id < id) {
      other++;
    }
    const bool elsewhere = other < old.others.size() && old.others[other].id == id;
    Level l{id, elsewhere ? old.others[other].level : old.depth};
    if (leaving && l.level == old.depth) {
      if (rule.complete) {
        l.id = complete_id(node, id);
        book.pairs.append(Pair{l.id, node, id});
        count.completed++;
      }
      l.level = book.depth;
    }
    else if (!leaving && l.level == old.depth && rule.change_back) {
      const Pair *p = old.pair(id);
      if (p && p->node == node) {
        l = Level{p->inner, book.depth};
        count.changed_back++;
      }
    }
    follow_pairs(leaving ? id : l.id, old_pair, book.pairs);
    if (!(l.id == id)) {
      map.set(id, l.id);
    }
    now.append(l);
  }
  sort_by_id(now, &Level::id);
  for (size_t i = 0; i < now.size(); i++) {
    if (i > 0 && now[i].id == now[i - 1].id) {
      why = "two elements get the id ";
      append_hash(why, now[i].id);
      return false;
    }
    if (now[i].level != book.depth) {
      book.others.append(now[i]);
    }
  }
  sort_pairs(book.pairs);

  ObjectPtr object = v.shared_object();
  if (map.size() > 0) {
    count.values++;
    object = type.fns.rename(*object, map, why);
    if (!object) {
      return false;
    }
    /* what the type gave has to have the new ids and no others, each element another one */
    bool same = list_ids(type.fns, *object, ids, why);
    if (!same) {
      return false;
    }
    same = ids.size() == now.size();
    for (size_t i = 0; same && i < now.size(); i++) {
      same = ids[i] == now[i].id;
    }
    if (!same) {
      why = string("the type ") + type.name + " didn't rename its ids as it was told";
      return false;
    }
  }
  out = Datum(table, v.type(), std::move(object), std::move(book), ids.size() > 0, rule.levels_in_hash);
  return true;
}

} // namespace

int IdBook::level(PersistentId id) const
{
  const Level *l = find_by_id(others, id);
  return l ? l->level : depth;
}

const IdBook::Pair *IdBook::pair(PersistentId id) const
{
  return find_by_id(pairs, id);
}

PersistentId complete_id(int64_t node, PersistentId id)
{
  return ident::derive(ident::tag::ProcGroup, node, id);
}

bool leave_group(const OpTable &table, const RuleSwitches &rule, const Datum &v, int64_t node, Datum &out,
                 RenameCount &count, string &why)
{
  return cross(table, rule, v, node, true, out, count, why);
}

bool enter_group(const OpTable &table, const RuleSwitches &rule, const Datum &v, int64_t node, Datum &out,
                 RenameCount &count, string &why)
{
  return cross(table, rule, v, node, false, out, count, why);
}

/* The level of an id that came in with two of the graph, which only a wrong rename can cause. */
static constexpr int kTwoLevels = INT32_MIN;

OutputBook::OutputBook(const OpTable &table, const RuleSwitches &rule, int depth, const Vector<Datum, 4> &inputs,
                       const Vector<PersistentId> &made, const Vector<PersistentId> &document)
    : table_(table), rule_(rule), depth_(depth), inputs_(inputs)
{
  Vector<PersistentId> ids;
  string why;
  for (const Datum &in : inputs) {
    if (in.has_ids() && list_ids(table.type(in.type())->fns, *in.object(), ids, why)) {
      for (const PersistentId &id : ids) {
        add(id, in.book().level(id));
      }
    }
  }
  for (const PersistentId &id : made) {
    add(id, depth);
  }
  for (const PersistentId &id : document) {
    add(id, -1);
  }
}

void OutputBook::add(PersistentId id, int level)
{
  int *known = levels_.lookup_ptr(id);
  if (!known) {
    levels_.insert(id, level);
  }
  else if (*known == -1 || level == -1) {
    /* the document has a copy of an element that the graph made: the same element, so the graph's
     * level counts, which goes with the pair */
    *known = std::max(*known, level);
  }
  else if (*known != level) {
    *known = kTwoLevels;
  }
}

bool OutputBook::give(TypeId type, ObjectPtr object, int64_t max_ids, Datum &out, string &why)
{
  Vector<PersistentId> ids;
  if (!list_ids(table_.type(type)->fns, *object, ids, why)) {
    return false;
  }
  if (int64_t(ids.size()) > max_ids) {
    why = "the value has too many ids";
    return false;
  }
  IdBook book;
  book.depth = depth_;
  auto find = [&](PersistentId id) -> const Pair * {
    for (const Datum &in : inputs_) {
      const Pair *p = in.has_ids() ? in.book().pair(id) : nullptr;
      if (p) {
        return p;
      }
    }
    return nullptr;
  };
  for (const PersistentId &id : ids) {
    const int *level = levels_.lookup_ptr(id);
    if (!level || *level == kTwoLevels) {
      why = level ? "it came in with two levels of the graph: "
                  : "the op gave an id that it neither got nor made: ";
      append_hash(why, id);
      return false;
    }
    if (*level != depth_) {
      book.others.append(Level{id, *level});
    }
    follow_pairs(id, find, book.pairs);
  }
  sort_pairs(book.pairs);
  out = Datum(table_, type, std::move(object), std::move(book), ids.size() > 0, rule_.levels_in_hash);
  return true;
}

bool check_book(const OpTable &table, TypeId type, const Object &object, const IdBook &book, bool &has_ids,
                string &why)
{
  Vector<PersistentId> ids;
  if (!list_ids(table.type(type)->fns, object, ids, why)) {
    return false;
  }
  has_ids = ids.size() > 0;
  auto listed = [&](PersistentId id) {
    return std::binary_search(ids.data(), ids.data() + ids.size(), id);
  };
  for (const Level &l : book.others) {
    if (!listed(l.id) || l.level < -1 || l.level >= book.depth) {
      why = "a level that doesn't fit the value: id ";
      append_hash(why, l.id);
      return false;
    }
  }
  bool ok = true;
  for (const Pair &p : book.pairs) {
    ok = ok && p.id == complete_id(p.node, p.inner);
  }
  Vector<Pair, 1> needed;
  for (size_t i = 0; ok && i < ids.size(); i++) {
    /* ends: an id can't be a hash of itself */
    follow_pairs(ids[i], [&](PersistentId id) { return book.pair(id); }, needed);
  }
  sort_pairs(needed);
  if (!ok || needed.size() != book.pairs.size()) {
    why = "a pair that doesn't fit the value or its id";
    return false;
  }
  return true;
}

} // namespace ubertopo::proc
