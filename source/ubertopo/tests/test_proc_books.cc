/* The books of values (IdBook) on random ways through ops and nested groups, compared after each step with a plain version
 * of the rule (support/proc_listed.h, and Crossed here). Then what the evaluator uses to stay fast: lists of pairs
 * (proc/run/pair_lists.h), and the hash of many levels. test_proc_ids has the rule case by case. */

#include "support/proc_listed.h"

#include "ubertopo/proc/run/pair_lists.h"
#include "ubertopo/proc/value/bytes.h"

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using namespace ubertopo::test::listed;

namespace {

const RuleSwitches rule;

std::string book_text(const Datum &v)
{
  const IdBook &b = v.book();
  return outcome_text(true, "", {b.others.begin(), b.others.end()}, {b.pairs.begin(), b.pairs.end()}, v.has_ids());
}

/** As Datum hashes a value, one number at a time. */
Hash128 plain_hash(const Datum &v)
{
  if (!v.has_ids()) {
    return v.content_hash();
  }
  const IdBook &b = v.book();
  Hasher128 h(ident::tag::ProcLevels);
  h.h128(v.content_hash()).i32(b.depth).u64(b.others.size());
  for (const Level &l : b.others) {
    h.h128(l.id).i32(l.level);
  }
  return h.finish();
}

/** A list with one entry has it inside, and a longer one has a block of just its size. */
int64_t plain_bytes(const Datum &v)
{
  const Datum empty(table(), kListed, v.shared_object(), IdBook(), true);
  const auto block = [](size_t count, size_t size) { return count > 1 ? kBlockBytes + int64_t(count * size) : 0; };
  return empty.own_bytes() + block(v.book().others.size(), sizeof(Level)) + block(v.book().pairs.size(), sizeof(Pair));
}

std::set<PersistentId> ids_of(const Content &content)
{
  std::set<PersistentId> out(content.elements.begin(), content.elements.end());
  out.insert(content.mentions.begin(), content.mentions.end());
  out.erase(ident::kNoId);
  return out;
}

/** Leaving or entering a group as proc/run/ids.h says it, with maps. */
struct Crossed {
  Content content;
  std::string text;

  Crossed(const Content &from, const IdBook &book, int64_t node, bool leaving)
  {
    std::map<PersistentId, Pair> old, pairs;
    for (const Pair &p : book.pairs) {
      old[p.id] = p;
    }
    const int depth = book.depth + (leaving ? -1 : 1);
    std::map<PersistentId, PersistentId> now;
    std::map<PersistentId, int> levels;
    std::set<PersistentId> twice;
    for (const PersistentId &one : ids_of(from)) {
      PersistentId next = one;
      int level = book.level(one);
      const auto pair = old.find(one);
      if (leaving && level == book.depth) {
        next = complete_id(node, one);
        level = depth;
        pairs[next] = Pair{next, node, one};
      }
      else if (!leaving && level == book.depth && pair != old.end() && pair->second.node == node) {
        next = pair->second.inner;
        level = depth;
      }
      now[one] = next;
      if (!levels.emplace(next, level).second) {
        twice.insert(next);
      }
    }
    if (!twice.empty()) {
      text = with_id("two elements get the id ", *twice.begin());
      return;
    }
    for (const auto &[before, after] : now) {
      for (auto p = old.find(leaving ? before : after); p != old.end(); p = old.find(p->second.inner)) {
        pairs.insert(*p);
      }
    }
    std::vector<Level> others;
    std::vector<Pair> all;
    for (const auto &[one, level] : levels) {
      if (level != depth) {
        others.push_back(Level{one, level});
      }
    }
    for (const auto &p : pairs) {
      all.push_back(p.second);
    }
    text = outcome_text(true, "", others, all, !now.empty());
    content = from;
    for (Ids *ids : {&content.elements, &content.mentions}) {
      for (PersistentId &one : *ids) {
        one = one == ident::kNoId ? one : now[one];
      }
    }
  }
};

/* ---- Random ways through groups ---- */

struct Counts {
  int steps = 0, two_levels = 0, two_elements = 0, long_chains = 0, shared = 0, filtered = 0;
};

class Walk {
public:
  Walk(uint64_t seed, int size, Counts &counts) : rng_(seed), size_(size), counts_(counts) {}

  void go(int steps)
  {
    for (int depth = 0; depth <= kDeepest; depth++) {
      call_op(depth);
    }
    for (int i = 0; i < steps; i++) {
      const int depth = rng_.below(kDeepest + 1);
      const int what = rng_.below(5);
      if (what < 2) {
        call_op(depth);
      }
      else if (known_[depth].size() > 0 && depth != (what < 4 ? 0 : kDeepest)) {
        cross(pick(depth), what < 4);
      }
    }
  }

private:
  static constexpr int kDeepest = 3;
  struct Known {
    Content content;
    /* The same value, with its ids in each of kWays. */
    std::vector<Datum> values;
    /* False if it was made from a value with a book that doesn't fit. */
    bool sound = true;

    const IdBook &book() const
    {
      return values[0].book();
    }
  };

  const Known &pick(int depth)
  {
    /* mostly one of the last, or no way would get long */
    const std::vector<Known> &all = known_[depth];
    const int last = int(all.size()) - 1;
    return all[size_t(rng_.below(4) ? last - rng_.below(std::min(last + 1, 3)) : rng_.below(last + 1))];
  }

  /* The values that one step gave have to be what the plain version says. */
  void add(Content content, std::vector<Datum> values, const std::string &text, bool sound)
  {
    counts_.steps++;
    for (const Datum &v : values) {
      UT_CHECK(is_text(book_text(v), text.c_str()));
      UT_CHECK(v.hash() == values[0].hash() && v.hash() == plain_hash(v));
      UT_CHECK(v.own_bytes() == plain_bytes(v));
      std::array<Ids, 2> have = content_of(*v.object());
      std::array<Ids, 2> want = {content.elements, content.mentions};
      for (const size_t i : {0, 1}) {
        std::sort(have[i].begin(), have[i].end());
        std::sort(want[i].begin(), want[i].end());
        UT_CHECK(have[i] == want[i]);
      }
      bool has_ids = false;
      string why;
      UT_CHECK(!sound || check_book(table(), kListed, *v.object(), v.book(), has_ids, why));
    }
    const IdBook &book = values[0].book();
    for (const Pair &p : book.pairs) {
      const Pair *second = book.pair(p.inner);
      counts_.long_chains += second && book.pair(second->inner);
    }
    known_[book.depth].push_back(Known{std::move(content), std::move(values), sound});
  }

  void cross(const Known &from, bool leaving)
  {
    const int64_t node = 1 + rng_.below(2);
    const Crossed want(from.content, from.book(), node, leaving);
    std::vector<Datum> values;
    for (const Datum &v : from.values) {
      Datum out;
      RenameCount count;
      string why;
      const auto run = leaving ? leave_group : enter_group;
      if (run(table(), rule, v, node, out, count, why)) {
        values.push_back(out);
      }
      else {
        UT_CHECK(is_text(why.c_str(), want.text.c_str()));
      }
    }
    if (values.empty()) {
      counts_.two_elements++;
      return;
    }
    UT_CHECK(values.size() == from.values.size());
    const bool sound = from.sound;
    add(want.content, std::move(values), want.text, sound);
  }

  /* The same value with another book, which no op gives. */
  Known with_fault(Known v)
  {
    IdBook book = v.book();
    const int what = rng_.below(5);
    if (what < 3 && book.pairs.size() > 0) {
      Pair &p = book.pairs[rng_.below(int(book.pairs.size()))];
      if (what == 0) {
        p.inner = id(next_id_++);
      }
      else if (what == 1) {
        p.node = 1 + p.node % 3;
      }
      else {
        book.pairs.remove_at(rng_.below(int(book.pairs.size())));
      }
    }
    else if (book.others.size() > 0) {
      const int at = rng_.below(int(book.others.size()));
      if (what == 3) {
        book.others[at].level = rng_.below(book.depth + 1) - 1;
      }
      else {
        book.others.remove_at(at);
      }
    }
    for (Datum &one : v.values) {
      one = Datum(table(), kListed, one.shared_object(), book, one.has_ids());
    }
    v.sound = false;
    return v;
  }

  void call_op(int depth)
  {
    std::vector<Known> inputs;
    for (int n = known_[depth].empty() ? 0 : rng_.below(4); n > 0; n--) {
      inputs.push_back(rng_.below(3) == 0 && !inputs.empty() ? inputs.back() : pick(depth));
      if (rng_.below(12) == 0) {
        inputs.back() = with_fault(inputs.back());
      }
    }
    Case c;
    c.depth = depth;
    bool sound = true;
    Ids all;
    for (const Known &in : inputs) {
      c.inputs.push_back(Given{in.content, in.book()});
      sound = sound && in.sound;
      const std::set<PersistentId> ids = ids_of(in.content);
      all.insert(all.end(), ids.begin(), ids.end());
    }
    const auto some_id = [&] { return all.empty() || rng_.below(20) ? id(next_id_++) : all[size_t(rng_.below(int(all.size())))]; };
    if (inputs.empty() || rng_.below(3) == 0) {
      for (int n = 1 + rng_.below(size_); n > 0; n--) {
        c.made.push_back(some_id());
      }
    }
    if (rng_.below(4) == 0) {
      c.document.push_back(some_id());
    }
    for (int n = 1 + rng_.below(2); n > 0; n--) {
      c.outputs.push_back(make_output(c));
    }
    call(c, inputs, sound);
  }

  Content make_output(const Case &c)
  {
    Content out;
    const int count = int(c.inputs.size());
    const int kind = count == 0 ? 4 : rng_.below(5);
    if (kind < 3) {
      const int input = rng_.below(count);
      out = c.inputs[size_t(input)].content;
      if (kind == 0) {
        out.input = input;
        counts_.shared++;
      }
      else if (kind == 1) {
        const int part = 2 + rng_.below(3);
        for (Ids *ids : {&out.elements, &out.mentions}) {
          std::erase_if(*ids, [&](const PersistentId &) { return rng_.below(part) == 0; });
        }
        counts_.filtered++;
      }
      return out;
    }
    /* everything there is, or what was made and names something else */
    std::set<PersistentId> once(c.made.begin(), c.made.end());
    once.insert(c.document.begin(), c.document.end());
    for (const Given &in : c.inputs) {
      for (const PersistentId &one : in.content.elements) {
        if (kind == 3) {
          once.insert(one);
        }
        else {
          out.mentions.push_back(one);
        }
      }
    }
    out.elements.assign(once.begin(), once.end());
    return out;
  }

  void call(const Case &c, const std::vector<Known> &inputs, bool sound)
  {
    const PlainBook plain(c);
    std::vector<std::vector<Datum>> got(c.outputs.size());
    std::vector<std::string> want;
    for (const Content &content : c.outputs) {
      want.push_back(plain.give(content));
      counts_.two_levels += want.back().compare(0, 26, "it came in with two levels") == 0;
    }
    Vector<PersistentId> made, document;
    for (const PersistentId &one : c.made) {
      made.append(one);
    }
    for (const PersistentId &one : c.document) {
      document.append(one);
    }
    for (size_t way = 0; way < std::size(kWays); way++) {
      Vector<Datum, 4> values;
      for (const Known &in : inputs) {
        values.append(in.values[way]);
      }
      OutputBook book(table(), rule, c.depth, values, made, document);
      for (size_t i = 0; i < c.outputs.size(); i++) {
        const Content &content = c.outputs[i];
        ObjectPtr object =
            content.input >= 0 ? values[content.input].shared_object() : value_of(content, kWays[way]);
        Datum v;
        string why;
        if (book.give(kListed, std::move(object), 1 << 20, v, why)) {
          got[i].push_back(v);
        }
        else {
          UT_CHECK(is_text(why.c_str(), want[i].c_str()));
        }
      }
    }
    for (size_t i = 0; i < got.size(); i++) {
      UT_CHECK(got[i].empty() || got[i].size() == std::size(kWays));
      if (!got[i].empty()) {
        Content content = c.outputs[i];
        content.input = -1;
        add(std::move(content), std::move(got[i]), want[i], sound);
      }
    }
  }

  Random rng_;
  int size_;
  int next_id_ = 0;
  Counts &counts_;
  std::vector<Known> known_[kDeepest + 1];
};

void test_walks()
{
  Counts counts;
  const auto walk = [&](uint64_t seed, int size, int steps) {
    const int failed = failures();
    Walk(seed, size, counts).go(steps);
    if (failures() > failed) {
      fprintf(stderr, "  walk %d with up to %d ids\n", int(seed), size);
    }
    return failures() == failed;
  };
  for (uint64_t seed = 0; seed < 400; seed++) {
    if (!walk(seed, 6, 60)) {
      return;
    }
  }
  /* so many that sorting and searching go by the first bits of an id */
  for (uint64_t seed = 0; seed < 6; seed++) {
    if (!walk(1000 + seed, 700, 30)) {
      return;
    }
  }
  UT_CHECK(counts.steps > 10000 && counts.two_levels > 100 && counts.two_elements > 0);
  UT_CHECK(counts.long_chains > 1000 && counts.shared > 1000 && counts.filtered > 1000);
}

/** An element that a group completed comes back beside the one inside it, through another group. Both would get one id. */
void test_two_elements()
{
  const PersistentId inside = id(0), outside = complete_id(7, inside);
  const Content content{{inside, id(1), outside}, {}};
  const IdBook book = book_of(1, {{outside, 0}}, {{outside, 7, inside}});
  for (const Way way : kWays) {
    const Datum v(table(), kListed, value_of(content, way), book, true);
    Datum left;
    RenameCount count;
    string why;
    UT_CHECK(!leave_group(table(), rule, v, 7, left, count, why));
    UT_CHECK(is_text(why.c_str(), with_id("two elements get the id ", outside).c_str()));
    UT_CHECK(leave_group(table(), rule, v, 8, left, count, why));
    UT_CHECK(is_text(book_text(left), Crossed(content, book, 8, true).text.c_str()));
  }
}

/* ---- Lists of pairs ---- */

/** Pairs of some of @p ids. Each inner id is one of those before it, so there are chains, or no id that has a pair. */
Vector<Pair, 1> random_pairs(Random &rng, const Ids &ids, int one_in)
{
  std::vector<Pair> out;
  for (int i = 1; i < int(ids.size()); i++) {
    if (rng.below(one_in) == 0) {
      const PersistentId inner = rng.below(2) ? ids[size_t(rng.below(i))] : id(1'000'000 + i);
      out.push_back(Pair{ids[size_t(i)], 1 + rng.below(3), inner});
    }
  }
  return book_of(0, {}, out).pairs;
}

std::string pairs_text(const std::vector<Pair> &pairs)
{
  return outcome_text(true, "", {}, pairs, true);
}

void test_pair_lists()
{
  Random rng(3);
  for (int round = 0; round < 600; round++) {
    const int counts[] = {2, 3, 20, 100, 1000};
    const int count = counts[round % 5];
    /* hashes; small numbers; and hashes that all begin alike */
    Ids ids;
    for (int i = 0; i < count; i++) {
      const PersistentId one = id(i);
      const int kind = round / 5 % 3;
      ids.push_back(kind == 0 ? one : kind == 1 ? PersistentId{uint64_t(i + 1), 0} : PersistentId{one.lo, one.hi >> 50});
    }
    Vector<Pair, 1> lists[3];
    std::map<PersistentId, Pair> first;
    PairLists all;
    const int used = 1 + rng.below(3);
    for (int n = 0; n < used; n++) {
      lists[n] = n > 0 && rng.below(3) == 0 ? lists[0] : random_pairs(rng, ids, 1 + rng.below(4));
      all.add(lists[n]);
      for (const Pair &p : lists[n]) {
        first.insert({p.id, p});
      }
    }
    std::set<PersistentId> asked = {id(-1)};
    const int one_in = 1 + rng.below(4);
    for (const PersistentId &one : ids) {
      if (rng.below(one_in) == 0) {
        asked.insert(one);
      }
    }
    std::map<PersistentId, Pair> want;
    for (const PersistentId &one : asked) {
      for (auto p = first.find(one); p != first.end(); p = first.find(p->second.inner)) {
        want.insert(*p);
      }
    }
    std::vector<Pair> sorted;
    for (const auto &p : want) {
      sorted.push_back(p.second);
    }
    Vector<Pair, 1> got;
    const Ids asked_ids(asked.begin(), asked.end());
    all.collect(std::span<const PersistentId>(asked_ids.data(), asked_ids.size()), got);
    UT_CHECK(is_text(pairs_text({got.begin(), got.end()}), pairs_text(sorted).c_str()));

    /* two lists as one */
    std::map<PersistentId, Pair> both;
    for (const Vector<Pair, 1> *list : {&lists[0], &lists[used - 1]}) {
      for (const Pair &p : *list) {
        both.insert({p.id, p});
      }
    }
    sorted.clear();
    for (const auto &p : both) {
      sorted.push_back(p.second);
    }
    const Vector<Pair, 1> merged = merge_pairs(lists[0], lists[used - 1]);
    UT_CHECK(is_text(pairs_text({merged.begin(), merged.end()}), pairs_text(sorted).c_str()));
  }
  Vector<Pair, 1> none;
  const PersistentId one = id(0);
  PairLists().collect(std::span<const PersistentId>(&one, 1), none);
  UT_CHECK(none.size() == 0);
}

/* ---- The hash of levels ---- */

void test_hash()
{
  for (const int count : {0, 1, 2, 63, 64, 65, 127, 128, 129, 1000}) {
    Content content;
    std::vector<Level> others;
    for (int i = 0; i < count; i++) {
      content.elements.push_back(id(i));
      others.push_back(Level{id(i), i % 4 - 1});
    }
    const Datum v(table(), kListed, value_of(content, Way::OneList), book_of(3, others), true);
    UT_CHECK(v.hash() == plain_hash(v) && !(v.hash() == v.content_hash()));
  }
}

} // namespace

int main()
{
  test_walks();
  test_two_elements();
  test_pair_lists();
  test_hash();
  return ut_test_end();
}
