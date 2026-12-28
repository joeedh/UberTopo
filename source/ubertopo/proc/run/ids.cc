#include "ubertopo/proc/run/ids.h"

#include "ubertopo/proc/value/sort_ids.h"

#include <algorithm>
#include <cstring>

namespace ubertopo::proc {

namespace {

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
  SortedIds ids;
  if (!list_ids(type.fns, *v.object(), ids, why)) {
    return false;
  }

  auto old_pair = [&](PersistentId id) { return old.pair(id); };
  Vector<Level> now;
  IdMap map;
  size_t other = 0; /* both lists are in the order of ids */
  for (const PersistentId &id : ids.all()) {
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
      same = ids.all()[i] == now[i].id;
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

/* The level of an id that has the levels @p a and then @p b. */
static int both_levels(int a, int b)
{
  if (a == -1 || b == -1) {
    /* the document has a copy of an element that the graph made: the same element, so the graph's
     * level counts, which goes with the pair */
    return std::max(a, b);
  }
  return a == b ? a : kTwoLevels;
}

/* Finds ids in a source, each greater than the one before. */
class OutputBook::Reader {
public:
  explicit Reader(const Source &source)
      : at_(source.ids.all().data()), end_(at_ + source.ids.size()), level_(source.level)
  {
    if (source.book) {
      other_ = source.book->others.data();
      others_end_ = other_ + source.book->others.size();
    }
  }
  bool find(const PersistentId &id, int &level)
  {
    while (at_ != end_ && *at_ < id) {
      at_++;
    }
    if (at_ == end_ || !(*at_ == id)) {
      return false;
    }
    while (other_ != others_end_ && other_->id < id) {
      other_++;
    }
    level = other_ != others_end_ && other_->id == id ? other_->level : level_;
    return true;
  }

private:
  const PersistentId *at_, *end_;
  const Level *other_ = nullptr, *others_end_ = nullptr;
  int level_;
};

OutputBook::OutputBook(const OpTable &table, const RuleSwitches &rule, int depth, const Vector<Datum, 4> &inputs,
                       const Vector<PersistentId> &made, const Vector<PersistentId> &document)
    : table_(table), rule_(rule), depth_(depth), made_(made)
{
  for (const Datum &in : inputs) {
    if (in.has_ids()) {
      add_input(in);
    }
  }
  made_source_.level = depth;
  document_.level = -1;
  Vector<PersistentId> sorted = document;
  sort_ids_once(sorted);
  document_.ids.take(std::move(sorted));
}

void OutputBook::add_input(const Datum &in)
{
  const IdBook &book = in.book();
  if (book.pairs.size() > 0) {
    books_with_pairs_.append(&book);
  }
  Source source;
  string why;
  if (!list_ids(table_.type(in.type())->fns, *in.object(), source.ids, why)) {
    return;
  }
  source.level = book.depth;
  source.book = &book;
  if (inputs_.size() > 0) {
    /* a table and its columns often have one list, and saying the same twice changes nothing */
    const Source &last = inputs_.last();
    const bool same_levels = last.book == &book || (last.level == source.level && last.book->others.size() == 0 &&
                                                    book.others.size() == 0);
    if (same_levels && last.ids.size() == source.ids.size() && last.ids.all().data() == source.ids.all().data()) {
      return;
    }
  }
  inputs_.append(std::move(source));
}

/* Most ops that make rows make an id for each and nothing else, so the output has the sorted list already. */
void OutputBook::sort_made(const IdList &output, const ObjectPtr &object)
{
  if (made_is_sorted_) {
    return;
  }
  made_is_sorted_ = true;
  if (made_.size() == 0) {
    return;
  }
  for (const IdList::Ready &ready : output.ready_elements) {
    if (ready.as_made.size() == made_.size() &&
        !memcmp(ready.as_made.data(), made_.data(), made_.size() * sizeof(PersistentId))) {
      made_source_.ids.lend(ready.sorted);
      made_holder_ = object;
      return;
    }
  }
  Vector<PersistentId> sorted = made_;
  sort_ids_once(sorted);
  made_source_.ids.take(std::move(sorted));
}

bool OutputBook::give(TypeId type, ObjectPtr object, int64_t max_ids, Datum &out, string &why)
{
  IdList list;
  table_.type(type)->fns.ids(*object, list);
  sort_made(list, object);
  SortedIds ids;
  if (!sort_ids(list, ids, why)) {
    return false;
  }
  if (int64_t(ids.size()) > max_ids) {
    why = "the value has too many ids";
    return false;
  }
  IdBook book;
  book.depth = depth_;
  auto find = [&](PersistentId id) -> const Pair * {
    for (const IdBook *in : books_with_pairs_) {
      if (const Pair *p = in->pair(id)) {
        return p;
      }
    }
    return nullptr;
  };
  /* what the document says comes last */
  Vector<Reader, 6> readers;
  for (const Source &source : inputs_) {
    readers.append(Reader(source));
  }
  readers.append(Reader(made_source_));
  readers.append(Reader(document_));
  for (const PersistentId &id : ids.all()) {
    bool known = false;
    int level = 0, here = 0;
    for (Reader &reader : readers) {
      if (reader.find(id, here)) {
        level = known ? both_levels(level, here) : here;
        known = true;
      }
    }
    if (!known || level == kTwoLevels) {
      why = known ? "it came in with two levels of the graph: "
                  : "the op gave an id that it neither got nor made: ";
      append_hash(why, id);
      return false;
    }
    if (level != depth_) {
      book.others.append(Level{id, level});
    }
    if (books_with_pairs_.size() > 0) {
      follow_pairs(id, find, book.pairs);
    }
  }
  sort_pairs(book.pairs);
  out = Datum(table_, type, std::move(object), std::move(book), ids.size() > 0, rule_.levels_in_hash);
  return true;
}

bool check_book(const OpTable &table, TypeId type, const Object &object, const IdBook &book, bool &has_ids,
                string &why)
{
  SortedIds listed_ids;
  if (!list_ids(table.type(type)->fns, object, listed_ids, why)) {
    return false;
  }
  const std::span<const PersistentId> ids = listed_ids.all();
  has_ids = ids.size() > 0;
  auto listed = [&](PersistentId id) { return std::binary_search(ids.begin(), ids.end(), id); };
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
