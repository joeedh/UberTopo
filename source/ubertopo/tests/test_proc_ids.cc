/* The evaluator's check of ids (proc/run/ids.h), with values that give their ids one by one, as lists that they keep in
 * order, or both. Each case has to end in the same way for all of them, and random cases also have to end as a plain
 * version says that puts the level of each id into a map. Then the lists themselves (IdArray), and sorting. */

#include "support/proc_collections.h"
#include "support/proc_sizes.h"

#include "ubertopo/proc/value/bytes.h"
#include "ubertopo/proc/value/sort_ids.h"

#include <algorithm>
#include <array>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

using Ids = std::vector<PersistentId>;
using Level = IdBook::Level;
using Pair = IdBook::Pair;

/** The ids go up in another order than the numbers. */
PersistentId id(int i)
{
  return ident::derive(ident::tag::TestOnly, "an id", i);
}

/* ---- A type that has only ids ---- */

struct Listed : Object {
  Vector<PersistentId> elements, mentions;
  Vector<IdArrayPtr, 1> element_lists, mention_lists;
};

const Listed &as_listed(const Object &v)
{
  return static_cast<const Listed &>(v);
}

/** Every element and then every mention, however the value has them. */
std::array<Ids, 2> content_of(const Object &v)
{
  const Listed &l = as_listed(v);
  std::array<Ids, 2> out = {Ids(l.elements.begin(), l.elements.end()), Ids(l.mentions.begin(), l.mentions.end())};
  for (const IdArrayPtr &list : l.element_lists) {
    out[0].insert(out[0].end(), list->all().begin(), list->all().end());
  }
  for (const IdArrayPtr &list : l.mention_lists) {
    out[1].insert(out[1].end(), list->all().begin(), list->all().end());
  }
  return out;
}

IdArrayPtr list_of(const Ids &ids)
{
  Vector<PersistentId, 1> all;
  for (const PersistentId &one : ids) {
    all.append(one);
  }
  return make_ids(std::move(all));
}

const OpTable &table()
{
  static const OpTable out = [] {
    TypeDef type;
    type.name = "listed";
    type.fns.hash = [](const Object &v, Hasher128 &h) {
      for (Ids &ids : content_of(v)) {
        std::sort(ids.begin(), ids.end());
        h.u64(ids.size());
        for (const PersistentId &one : ids) {
          h.h128(one);
        }
      }
    };
    type.fns.ids = [](const Object &v, IdList &out) {
      const Listed &l = as_listed(v);
      for (const PersistentId &one : l.elements) {
        out.element(one);
      }
      for (const PersistentId &one : l.mentions) {
        out.mention(one);
      }
      for (const IdArrayPtr &list : l.element_lists) {
        list_elements(*list, out);
      }
      for (const IdArrayPtr &list : l.mention_lists) {
        list_mentions(*list, out);
      }
    };
    type.fns.rename = [](const Object &v, const IdMap &map, string &) {
      Listed out = as_listed(v);
      for (Vector<PersistentId> *ids : {&out.elements, &out.mentions}) {
        for (PersistentId &one : *ids) {
          one = map(one);
        }
      }
      for (Vector<IdArrayPtr, 1> *lists : {&out.element_lists, &out.mention_lists}) {
        for (IdArrayPtr &list : *lists) {
          Ids ids;
          for (const PersistentId &one : list->all()) {
            ids.push_back(map(one));
          }
          list = list_of(ids);
        }
      }
      return make_object(std::move(out));
    };
    type.fns.write = [](const Object &, string &) {};
    type.fns.read = [](const ReadContext &, std::string_view, string &) { return ObjectPtr(); };
    type.fns.bytes = [](const Object &) { return int64_t(sizeof(Listed)); };
    OpTable t;
    string why;
    UT_CHECK(t.add_type(std::move(type), why) >= 0);
    return t;
  }();
  return out;
}
const TypeId kListed = table().find_type("listed");

/** How a value gives its ids. */
enum class Way { OneByOne, OneList, ManyLists, Mixed };
constexpr Way kWays[] = {Way::OneByOne, Way::OneList, Way::ManyLists, Way::Mixed};

struct Content {
  Ids elements, mentions;
};

ObjectPtr value_of(const Content &content, Way way)
{
  Listed out;
  const auto put = [&](const Ids &ids, Vector<PersistentId> &alone, Vector<IdArrayPtr, 1> &lists) {
    /* in parts of up to three, and with both ways in turn */
    const size_t part = way == Way::OneList ? std::max(ids.size(), size_t(1)) : 3;
    for (size_t from = 0, n = 0; from < ids.size(); from += part, n++) {
      const Ids some(ids.begin() + int64_t(from), ids.begin() + int64_t(std::min(from + part, ids.size())));
      if (way == Way::OneByOne || (way == Way::Mixed && n % 2 == 0)) {
        for (const PersistentId &one : some) {
          alone.append(one);
        }
      }
      else {
        lists.append(list_of(some));
      }
    }
  };
  put(content.elements, out.elements, out.element_lists);
  put(content.mentions, out.mentions, out.mention_lists);
  return make_object(std::move(out));
}

/* ---- One call of an op ---- */

struct Given {
  Content content;
  IdBook book;
  /** The place of an earlier input whose object this one shares, or -1. */
  int same_as = -1;
};

struct Case {
  std::vector<Given> inputs;
  Ids made, document;
  int depth = 2;
  std::vector<Content> outputs;
};

IdBook book_of(int depth, std::vector<Level> others = {}, std::vector<Pair> pairs = {})
{
  std::sort(others.begin(), others.end(), [](const Level &a, const Level &b) { return a.id < b.id; });
  std::sort(pairs.begin(), pairs.end(), [](const Pair &a, const Pair &b) { return a.id < b.id; });
  IdBook out;
  out.depth = depth;
  for (const Level &l : others) {
    out.others.append(l);
  }
  for (const Pair &p : pairs) {
    out.pairs.append(p);
  }
  return out;
}

/** What happened to one output, as text. */
std::string outcome_text(bool ok, const std::string &why, const std::vector<Level> &others,
                         const std::vector<Pair> &pairs, bool has_ids)
{
  if (!ok) {
    return why;
  }
  string out = has_ids ? "has ids" : "has none";
  for (const Level &l : others) {
    append(out, "; level ");
    append_int(out, l.level);
    append(out, " of ");
    append_hash(out, l.id);
  }
  for (const Pair &p : pairs) {
    append(out, "; ");
    append_hash(out, p.id);
    append(out, " is node ");
    append_int(out, p.node);
    append(out, " of ");
    append_hash(out, p.inner);
  }
  return out.c_str();
}

using Outcomes = std::vector<std::string>;

Outcomes run(const Case &c, Way way, std::vector<Hash128> *hashes = nullptr)
{
  Vector<Datum, 4> inputs;
  for (const Given &in : c.inputs) {
    ObjectPtr object = in.same_as >= 0 ? inputs[in.same_as].shared_object() : value_of(in.content, way);
    inputs.append(Datum(table(), kListed, std::move(object), in.book, true));
  }
  inputs.append(Datum()); /* an optional input without a value */
  Vector<PersistentId> made, document;
  for (const PersistentId &one : c.made) {
    made.append(one);
  }
  for (const PersistentId &one : c.document) {
    document.append(one);
  }
  const RuleSwitches rule;
  OutputBook book(table(), rule, c.depth, inputs, made, document);
  Outcomes out;
  for (const Content &content : c.outputs) {
    /* each value goes before the next one comes, as nobody else has it */
    Datum v;
    string why;
    const bool ok = book.give(kListed, value_of(content, way), 1000, v, why);
    const IdBook &b = v.book();
    out.push_back(outcome_text(ok, why.c_str(), {b.others.begin(), b.others.end()}, {b.pairs.begin(), b.pairs.end()},
                               v.has_ids()));
    UT_CHECK(!ok || b.depth == c.depth);
    if (hashes) {
      hashes->push_back(v.hash());
    }
  }
  return out;
}

/** The rule without any lists that are in order: a map with the level of each id, filled in the order of the inputs,
 * then with what the op made, then with what the document has. */
class PlainBook {
public:
  explicit PlainBook(const Case &c) : case_(c)
  {
    for (const Given &in : c.inputs) {
      std::set<PersistentId> ids;
      std::string why;
      const Content &content = in.same_as >= 0 ? c.inputs[size_t(in.same_as)].content : in.content;
      if (list(content, ids, why)) {
        for (const PersistentId &one : ids) {
          add(one, in.book.level(one));
        }
      }
    }
    for (const PersistentId &one : c.made) {
      add(one, c.depth);
    }
    for (const PersistentId &one : c.document) {
      add(one, -1);
    }
  }

  std::string give(const Content &content) const
  {
    std::set<PersistentId> ids;
    std::string why;
    if (!list(content, ids, why)) {
      return why;
    }
    std::vector<Level> others;
    std::map<PersistentId, Pair> pairs;
    for (PersistentId one : ids) {
      const auto known = levels_.find(one);
      if (known == levels_.end() || known->second == kTwo) {
        return (known == levels_.end() ? "the op gave an id that it neither got nor made: "
                                       : "it came in with two levels of the graph: ") + text(one);
      }
      if (known->second != case_.depth) {
        others.push_back(Level{one, known->second});
      }
      while (const Pair *p = pair(one)) {
        pairs[p->id] = *p;
        one = p->inner;
      }
    }
    std::vector<Pair> sorted;
    for (const auto &p : pairs) {
      sorted.push_back(p.second);
    }
    return outcome_text(true, "", others, sorted, !ids.empty());
  }

private:
  static constexpr int kTwo = INT32_MIN;

  static std::string text(PersistentId one)
  {
    string out;
    append_hash(out, one);
    return out.c_str();
  }
  static bool list(const Content &content, std::set<PersistentId> &out, std::string &why)
  {
    std::set<PersistentId> twice;
    for (const PersistentId &one : content.elements) {
      if (!out.insert(one).second) {
        twice.insert(one);
      }
    }
    if (out.count(ident::kNoId)) {
      why = "an element has no id";
      return false;
    }
    if (!twice.empty()) {
      why = "two elements have the id " + text(*twice.begin());
      return false;
    }
    out.insert(content.mentions.begin(), content.mentions.end());
    out.erase(ident::kNoId);
    return true;
  }
  void add(PersistentId one, int level)
  {
    const auto [at, fresh] = levels_.emplace(one, level);
    if (!fresh && (at->second == -1 || level == -1)) {
      at->second = std::max(at->second, level);
    }
    else if (at->second != level) {
      at->second = kTwo;
    }
  }
  const Pair *pair(PersistentId one) const
  {
    for (const Given &in : case_.inputs) {
      for (const Pair &p : in.book.pairs) {
        if (p.id == one) {
          return &p;
        }
      }
    }
    return nullptr;
  }

  const Case &case_;
  std::map<PersistentId, int> levels_;
};

/** Every way ends as the plain rule does, and gives values with the same hash. */
Outcomes check(const Case &c)
{
  Outcomes plain;
  const PlainBook book(c);
  for (const Content &output : c.outputs) {
    plain.push_back(book.give(output));
  }
  std::vector<Hash128> hashes;
  for (const Way way : kWays) {
    std::vector<Hash128> now;
    const Outcomes got = run(c, way, &now);
    UT_CHECK(got.size() == plain.size());
    for (size_t i = 0; i < got.size() && i < plain.size(); i++) {
      UT_CHECK(is_text(got[i], plain[i].c_str()));
    }
    UT_CHECK(hashes.empty() || now == hashes);
    hashes = now;
  }
  return plain;
}

/* ---- The rule, case by case ---- */

std::string with_id(const char *text, PersistentId one)
{
  string out = text;
  append_hash(out, one);
  return out.c_str();
}

bool ends(const Case &c, const std::string &want)
{
  const Outcomes got = check(c);
  return got.size() == 1 && is_text(got[0], want.c_str());
}

void test_failures()
{
  const Given in{{{id(0), id(1), id(2), id(3)}, {id(9)}}, book_of(2)};
  Case c{{in}, {id(4), id(5)}, {}, 2, {{{id(0), id(1), id(2), id(3), id(4), id(5)}, {id(9)}}}};
  UT_CHECK(ends(c, "has ids"));

  /* two elements with one id: next to each other, and in different lists */
  for (const int place : {1, 2, 5}) {
    Case twice = c;
    twice.outputs[0].elements[size_t(place)] = id(0);
    UT_CHECK(ends(twice, with_id("two elements have the id ", id(0))));
  }
  /* it is no fault to mention an element twice, or not at all */
  Case mentions = c;
  mentions.outputs[0].mentions = {id(9), id(0), ident::kNoId, id(0), id(9), id(5), id(5)};
  UT_CHECK(ends(mentions, "has ids"));
  mentions.outputs[0].mentions = {};
  UT_CHECK(ends(mentions, "has ids"));

  /* an element without an id, also if two others have the same */
  for (const size_t place : {size_t(0), size_t(3), size_t(5)}) {
    Case none = c;
    none.outputs[0].elements[place] = ident::kNoId;
    UT_CHECK(ends(none, "an element has no id"));
    none.outputs[0].elements[(place + 1) % 6] = none.outputs[0].elements[(place + 2) % 6];
    UT_CHECK(ends(none, "an element has no id"));
  }

  /* an id that the op neither got nor made */
  const std::string stranger = with_id("the op gave an id that it neither got nor made: ", id(7));
  Case unknown = c;
  unknown.outputs[0].elements[4] = id(7);
  UT_CHECK(ends(unknown, stranger));
  unknown = c;
  unknown.outputs[0].mentions.push_back(id(7));
  UT_CHECK(ends(unknown, stranger));
  unknown = c;
  unknown.outputs[0].elements.push_back(id(7));
  UT_CHECK(ends(unknown, stranger));
  unknown.made.push_back(id(7));
  UT_CHECK(ends(unknown, "has ids"));
  unknown.made.pop_back();
  unknown.document.push_back(id(7));
  UT_CHECK(ends(unknown, with_id("has ids; level -1 of ", id(7))));

  /* an input that breaks the rule gives no ids */
  Case broken = c;
  broken.inputs[0].content.elements.push_back(id(0));
  broken.outputs[0] = {{id(4), id(0)}, {}};
  UT_CHECK(ends(broken, with_id("the op gave an id that it neither got nor made: ", id(0))));
}

void test_levels()
{
  /* several inputs with the same ids, each with levels of its own */
  const Content rows{{id(0), id(1), id(2), id(3)}, {}};
  Case c{{{rows, book_of(2, {{id(1), 0}, {id(3), -1}})}, {{{}, rows.elements}, book_of(2, {{id(1), 0}, {id(3), -1}})}},
         {},
         {},
         2,
         {{{id(1), id(2)}, {}}}};
  UT_CHECK(ends(c, with_id("has ids; level 0 of ", id(1))));
  c.outputs[0].elements = {id(3)};
  UT_CHECK(ends(c, with_id("has ids; level -1 of ", id(3))));

  /* two levels: from two inputs, from an input and the op itself, and from one object that has two books */
  const std::string two = with_id("it came in with two levels of the graph: ", id(1));
  c.outputs[0].elements = {id(1)};
  c.inputs[1].book = book_of(2, {{id(1), 1}});
  UT_CHECK(ends(c, two));
  c.inputs[1] = Given{{}, book_of(2), 0};
  UT_CHECK(ends(c, two));
  c.inputs[1] = Given{{}, book_of(1, {{id(1), 0}}), 0};
  UT_CHECK(ends(c, with_id("has ids; level 0 of ", id(1))));
  c.outputs[0].elements = {id(2)};
  UT_CHECK(ends(c, with_id("it came in with two levels of the graph: ", id(2))));
  c.inputs.pop_back();
  c.made = {id(1)};
  c.outputs[0].elements = {id(1)};
  UT_CHECK(ends(c, two));
  /* an id with two levels that no output has does no harm */
  c.outputs[0].elements = {id(2)};
  UT_CHECK(ends(c, "has ids"));

  /* the document has a copy of an element of the graph: the graph's level counts, whichever comes first */
  for (const bool swapped : {false, true}) {
    const IdBook document = book_of(2, {{id(0), -1}, {id(1), -1}, {id(2), -1}, {id(3), -1}});
    Case copy{{{rows, book_of(2, {{id(1), 1}})}, {rows, document}},
              {},
              {},
              2,
              {{{id(0), id(1)}, {}}}};
    if (swapped) {
      std::swap(copy.inputs[0], copy.inputs[1]);
    }
    UT_CHECK(ends(copy, with_id("has ids; level 1 of ", id(1))));
  }
  Case own{{}, {id(0)}, {id(0), id(1)}, 0, {{{id(0), id(1)}, {}}}};
  UT_CHECK(ends(own, with_id("has ids; level -1 of ", id(1))));

  /* After two levels of the graph, -1 makes the id good again, and the next level counts. No correct graph has this.
   * It is tested because the inputs' order counts here, so an input may be left out only right after its equal. */
  const auto input = [&](int level) { return Given{{{id(1)}, {}}, book_of(level)}; };
  Case back{{input(0), input(1)}, {}, {id(1)}, 2, {{{id(1)}, {}}}};
  UT_CHECK(ends(back, with_id("has ids; level -1 of ", id(1))));
  back.document = {};
  UT_CHECK(ends(back, two));
  back.inputs.push_back({{{id(1)}, {}}, book_of(1, {{id(1), -1}})});
  back.inputs.push_back({{}, book_of(0), 0});
  UT_CHECK(ends(back, with_id("has ids; level 0 of ", id(1))));
}

void test_pairs()
{
  /* 3 was completed twice: 3 is node 8's 2, which is node 7's 1. 5 was completed once, by another input's book. */
  const Pair outer{id(3), 8, id(2)}, inner{id(2), 7, id(1)}, other{id(5), 9, id(4)};
  Case c{{{{{id(3), id(0)}, {}}, book_of(1, {}, {outer, inner})}, {{{id(0)}, {id(5)}}, book_of(1, {}, {other})}},
         {id(6)},
         {},
         1,
         {{{id(3), id(6)}, {id(5)}}, {{id(6)}, {id(5)}}, {{id(0)}, {}}}};
  const auto text = [](std::vector<Pair> pairs) {
    std::sort(pairs.begin(), pairs.end(), [](const Pair &a, const Pair &b) { return a.id < b.id; });
    return outcome_text(true, "", {}, pairs, true);
  };
  const Outcomes got = check(c);
  UT_CHECK(got == Outcomes({text({outer, inner, other}), text({other}), text({})}));

  /* where two inputs disagree, the first one counts */
  const Pair later{id(3), 11, id(0)};
  c.inputs[1] = Given{{{id(3)}, {}}, book_of(1, {}, {later})};
  c.outputs = {{{id(3)}, {}}};
  UT_CHECK(check(c) == Outcomes({text({outer, inner})}));
  std::swap(c.inputs[0], c.inputs[1]);
  UT_CHECK(check(c) == Outcomes({text({later})}));
}

/* An op that makes a row for each id: the output's list is used for what the op made. */
void test_made()
{
  Ids many;
  for (int i = 0; i < 1000; i++) {
    many.push_back(id(i));
  }
  const Ids some(many.begin(), many.begin() + 500);
  Case c{{}, many, {}, 1, {{many, {}}, {some, {}}, {{}, many}, {{id(1000)}, {}}}};
  Outcomes got = check(c);
  UT_CHECK(got == Outcomes({"has ids", "has ids", "has ids",
                            with_id("the op gave an id that it neither got nor made: ", id(1000))}));
  /* the first output has only a part, or another order, or an id twice */
  c.outputs = {{some, {}}, {many, {}}};
  UT_CHECK(check(c) == Outcomes({"has ids", "has ids"}));
  std::reverse(c.outputs[1].elements.begin(), c.outputs[1].elements.end());
  std::swap(c.outputs[0], c.outputs[1]);
  UT_CHECK(check(c) == Outcomes({"has ids", "has ids"}));
  c.made.back() = many[0];
  c.outputs = {{c.made, {}}, {{many.back()}, {}}, {some, {}}};
  UT_CHECK(check(c) == Outcomes({with_id("two elements have the id ", many[0]),
                                 with_id("the op gave an id that it neither got nor made: ", many.back()), "has ids"}));
}

/* ---- Random cases ---- */

class CaseMaker {
public:
  explicit CaseMaker(uint64_t seed) : rng_(seed) {}

  Case make()
  {
    /* faults in few cases, or hardly any would go well */
    const int kind = rng_.below(5);
    faulty_ids_ = kind == 0;
    faulty_levels_ = kind == 1;
    Case c;
    c.depth = rng_.below(3);
    /* which level each id has, unless something goes wrong */
    for (int &level : levels_) {
      level = rng_.below(c.depth + 2) - 1;
    }
    const int inputs = rng_.below(5);
    for (int i = 0; i < inputs; i++) {
      Given in;
      if (i > 0 && rng_.below(3) == 0) {
        in.same_as = rng_.below(i);
        while (c.inputs[size_t(in.same_as)].same_as >= 0) {
          in.same_as = c.inputs[size_t(in.same_as)].same_as;
        }
        in.book = rng_.below(2) ? c.inputs[size_t(in.same_as)].book
                                : make_book(c.inputs[size_t(in.same_as)].content, c.depth);
      }
      else {
        in.content = make_content(kIds);
        in.book = make_book(in.content, c.depth);
      }
      c.inputs.push_back(std::move(in));
    }
    for (int i = 0; i < kIds; i++) {
      if (rng_.below(3) == 0 && (levels_[i] == c.depth || fault(faulty_levels_))) {
        c.made.push_back(id(i));
      }
      if (rng_.below(3) == 0) {
        c.document.push_back(id(i));
      }
    }
    shuffle(c.made);
    const int outputs = 1 + rng_.below(3);
    for (int i = 0; i < outputs; i++) {
      Content out = make_content(kIds);
      if (rng_.below(3) == 0) {
        out.elements = c.made;
      }
      if (!faulty_levels_ && !fault(faulty_ids_)) {
        /* only what there is */
        const PlainBook book(c);
        for (Ids *ids : {&out.elements, &out.mentions}) {
          std::erase_if(*ids, [&](const PersistentId &one) {
            return book.give({{one}, {}}).compare(0, 3, "has") != 0;
          });
        }
      }
      c.outputs.push_back(std::move(out));
    }
    return c;
  }

private:
  static constexpr int kIds = 14;

  bool fault(bool faulty)
  {
    return faulty && rng_.below(6) == 0;
  }
  void shuffle(Ids &ids)
  {
    for (int i = int(ids.size()) - 1; i > 0; i--) {
      std::swap(ids[size_t(i)], ids[size_t(rng_.below(i + 1))]);
    }
  }
  Content make_content(int count)
  {
    Content out;
    const int one_in = 1 + rng_.below(4);
    for (int i = 0; i < count; i++) {
      if (rng_.below(one_in) == 0) {
        out.elements.push_back(id(i));
        if (fault(faulty_ids_)) {
          out.elements.push_back(rng_.below(3) ? id(i) : ident::kNoId);
        }
      }
      for (int times = rng_.below(3); times > 0 && rng_.below(one_in) == 0; times--) {
        out.mentions.push_back(rng_.below(8) ? id(i) : ident::kNoId);
      }
    }
    shuffle(out.elements);
    shuffle(out.mentions);
    return out;
  }
  IdBook make_book(const Content &content, int most)
  {
    const int depth = rng_.below(most + 1);
    std::set<PersistentId> listed(content.elements.begin(), content.elements.end());
    listed.insert(content.mentions.begin(), content.mentions.end());
    std::vector<Level> others;
    std::vector<Pair> pairs;
    for (int i = 0; i < kIds; i++) {
      const int level = fault(faulty_levels_) ? rng_.below(4) - 1 : rng_.below(6) ? levels_[i] : -1;
      if (listed.count(id(i)) && level != depth) {
        others.push_back(Level{id(i), level});
      }
      if (i > 0 && rng_.below(5) == 0) {
        pairs.push_back(Pair{id(i), 1 + rng_.below(3), id(rng_.below(i))});
      }
    }
    return book_of(depth, std::move(others), std::move(pairs));
  }

  Random rng_;
  bool faulty_ids_ = false, faulty_levels_ = false;
  int levels_[kIds] = {};
};

void test_random()
{
  const char *const kEnds[] = {"has ids", "has none", "an element has no id", "two elements have the id",
                               "the op gave an id that it neither got nor made", "it came in with two levels"};
  int counts[std::size(kEnds)] = {};
  int with_levels = 0, with_pairs = 0;
  for (uint64_t seed = 0; seed < 4000; seed++) {
    const int failed = failures();
    for (const std::string &got : check(CaseMaker(seed).make())) {
      for (size_t i = 0; i < std::size(kEnds); i++) {
        counts[i] += got.compare(0, strlen(kEnds[i]), kEnds[i]) == 0;
      }
      with_levels += got.find("; level") != std::string::npos;
      with_pairs += got.find(" is node ") != std::string::npos;
    }
    if (failures() > failed) {
      fprintf(stderr, "  random case %d\n", int(seed));
      return;
    }
  }
  for (const int count : counts) {
    UT_CHECK(count > 50);
  }
  UT_CHECK(with_levels > 500 && with_pairs > 500);
}

/* ---- Groups ---- */

/** Leaving a group and entering it again gives the same in every way. */
void test_groups()
{
  Random rng(5);
  const RuleSwitches rule;
  int changed_back = 0;
  for (int round = 0; round < 300; round++) {
    Content content;
    std::vector<Level> others;
    for (int i = 0; i < 12; i++) {
      if (rng.below(2) == 0) {
        content.elements.push_back(id(i));
      }
      for (int times = rng.below(3); times > 0; times--) {
        content.mentions.push_back(id(rng.below(5) ? i : (i + 1) % 12));
      }
    }
    std::set<PersistentId> all(content.elements.begin(), content.elements.end());
    all.insert(content.mentions.begin(), content.mentions.end());
    for (const PersistentId &one : all) {
      if (rng.below(3) == 0) {
        others.push_back(Level{one, rng.below(3) - 1});
      }
    }
    const IdBook book = book_of(2, others);
    std::set<Hash128> outside;
    std::set<std::string> books;
    for (const Way way : kWays) {
      const Datum v(table(), kListed, value_of(content, way), book, !all.empty());
      Datum left, back;
      RenameCount count;
      string why;
      UT_CHECK(leave_group(table(), rule, v, 7, left, count, why));
      UT_CHECK(count.completed == int64_t(all.size() - others.size()));
      UT_CHECK(enter_group(table(), rule, left, 7, back, count, why));
      UT_CHECK(count.changed_back == count.completed);
      changed_back += int(count.changed_back);
      UT_CHECK(back.hash() == v.hash());
      outside.insert(left.hash());
      const IdBook &b = left.book();
      books.insert(outcome_text(true, "", {b.others.begin(), b.others.end()}, {b.pairs.begin(), b.pairs.end()}, true));
      bool has_ids = false;
      UT_CHECK(check_book(table(), kListed, *left.object(), b, has_ids, why) && has_ids == !all.empty());
    }
    UT_CHECK(outside.size() == 1 && books.size() == 1);
  }
  UT_CHECK(changed_back > 1000);
  /* two elements with one id can't leave */
  for (const Way way : kWays) {
    const Datum v(table(), kListed, value_of({{id(0), id(1), id(2), id(3), id(0)}, {}}, way), book_of(1), true);
    Datum left;
    RenameCount count;
    string why;
    UT_CHECK(!leave_group(table(), rule, v, 7, left, count, why));
    UT_CHECK(is_text(why.c_str(), with_id("two elements have the id ", id(0)).c_str()));
  }
}

/* ---- Lists that keep their order ---- */

void test_lists()
{
  Ids random, going_up, repeated;
  for (int i = 0; i < 1000; i++) {
    random.push_back(id(i));
    repeated.push_back(i % 10 == 0 ? ident::kNoId : id(i % 7));
  }
  going_up = random;
  std::sort(going_up.begin(), going_up.end());
  const auto sorted = [](const IdArray &list) { return Ids(list.sorted().begin(), list.sorted().end()); };
  const auto real = [](const Ids &ids, bool draw_keys) {
    Vector<Hash128, 1> values;
    for (const PersistentId &one : ids) {
      values.append(one);
    }
    IdArrayPtr list = draw_keys ? make_draw_keys(std::move(values)) : make_ids(std::move(values));
    const int64_t with = allocated_bytes(), counted = list->bytes();
    list = IdArrayPtr();
    return Size{counted, with - allocated_bytes()};
  };

  /* a list that is in order has no second one, and any other has up to 16 bytes more for each id */
  const int64_t one_list = real(going_up, false).counted;
  UT_CHECK(sorted(*list_of(going_up)) == going_up && sorted(*list_of(random)) == going_up);
  UT_CHECK(real(random, false).counted == one_list + 16 * 1000 + kBlockBytes);
  UT_CHECK(real(random, true).counted == one_list);
  const std::set<PersistentId> different(repeated.begin(), repeated.end());
  UT_CHECK(sorted(*list_of(repeated)) == Ids(different.begin(), different.end()) && different.size() == 8);
  UT_CHECK(real(repeated, false).counted == one_list + 16 * 8 + kBlockBytes);
  UT_CHECK(list_of({})->sorted().empty() && sorted(*list_of({id(3)})) == Ids({id(3)}));
  for (const Ids *ids : {&random, &going_up, &repeated}) {
    for (const bool draw_keys : {false, true}) {
      const Size size = real(*ids, draw_keys);
      UT_CHECK(std::abs(size.counted - size.real) <= 64);
    }
  }
  const IdArrayPtr in_order = list_of(going_up);
  UT_CHECK(in_order->sorted().data() == in_order->all().data());

  /* draw keys that are given for ids are still found, one by one */
  Vector<Hash128, 1> keys;
  for (const PersistentId &one : repeated) {
    keys.append(one);
  }
  const IdArrayPtr draw_keys = make_draw_keys(std::move(keys));
  IdList list;
  list_elements(*draw_keys, list);
  list_mentions(*draw_keys, list);
  UT_CHECK(list.ready_elements.size() == 0 && list.elements.size() == 1000);
  UT_CHECK(list.ready_mentions.size() == 0 && list.mentions.size() == 900);
}

/* A table is counted when the cache takes it. Nothing that happens to it later may change the number. */
void test_bytes_stay()
{
  CollBench b(R"(def d1 root
  out 901 coll "items"
  out 902 column "values"
  node 1 series
    first = value
    count = value
  node 2 attr.get
    param name "number"
    items = 1 items
  result 901 = 1 items
  result 902 = 2 values
)");
  b.set("d1", 1, whole(3000), ValueSlot::Kind::Input, 1);
  b.run_ok();
  const Collection &items = b.coll(0);
  const int64_t before = items.ids()->bytes(), cached = b.cache.bytes();
  /* 16 bytes for each id, and 16 for its place in the order */
  UT_CHECK(before > 3000 * 32 && before < 3000 * 32 + 300);
  IdList list;
  coll_fns().ids(items, list);
  SortedIds ids;
  string why;
  UT_CHECK(sort_ids(list, ids, why) && ids.size() == 3000 && ids.all().data() == items.ids()->sorted().data());
  b.run_ok();
  UT_CHECK(items.ids()->bytes() == before && b.cache.bytes() == cached);
  b.cache.clear();
  UT_CHECK(b.cache.bytes() == 0);
}

/* ---- Sorting ---- */

void test_sort()
{
  Random rng(11);
  for (const int count : {0, 1, 2, 100, 255, 256, 257, 1000, 5000}) {
    /* any ids; small numbers, which all begin alike; few that are different; and all in reverse */
    for (int kind = 0; kind < 4; kind++) {
      Vector<Level> items;
      Vector<PersistentId> ids;
      std::multiset<std::pair<PersistentId, int>> want;
      for (int i = 0; i < count; i++) {
        PersistentId one{rng.next(), rng.next()};
        if (kind == 1) {
          one = PersistentId{uint64_t(rng.below(count)), 0};
        }
        else if (kind == 2) {
          one = id(rng.below(9));
        }
        else if (kind == 3) {
          one = PersistentId{uint64_t(i), ~uint64_t(0) / uint64_t(count) * uint64_t(count - i)};
        }
        items.append(Level{one, i});
        ids.append(one);
        want.insert({one, i});
      }
      sort_by_id(items, &Level::id);
      std::multiset<std::pair<PersistentId, int>> got;
      for (size_t i = 0; i < items.size(); i++) {
        UT_CHECK(i == 0 || !(items[int(i)].id < items[int(i) - 1].id));
        got.insert({items[int(i)].id, items[int(i)].level});
      }
      UT_CHECK(got == want);
      std::set<PersistentId> once(ids.begin(), ids.end());
      sort_ids_once(ids);
      UT_CHECK(Ids(ids.begin(), ids.end()) == Ids(once.begin(), once.end()));
    }
  }
}

} // namespace

int main()
{
  test_failures();
  test_levels();
  test_pairs();
  test_made();
  test_random();
  test_groups();
  test_lists();
  test_bytes_stay();
  test_sort();
  return ut_test_end();
}
