#pragma once

/* Checks the book of ids of a value (proc/run/ids.h) with a type that has only ids: one call of an op as a `Case`, and
 * the same rule as a plain version says it that puts the level of each id into a map. */

#include "proc_collections.h"

#include <algorithm>
#include <array>

namespace ubertopo::test::listed {

using Ids = std::vector<PersistentId>;
using Level = IdBook::Level;
using Pair = IdBook::Pair;

/** The ids go up in another order than the numbers. */
inline PersistentId id(int i)
{
  return ident::derive(ident::tag::TestOnly, "an id", i);
}

/* ---- A type that has only ids ---- */

struct Listed : Object {
  Vector<PersistentId> elements, mentions;
  Vector<IdArrayPtr, 1> element_lists, mention_lists;
};

inline const Listed &as_listed(const Object &v)
{
  return static_cast<const Listed &>(v);
}

/** Every element and then every mention, however the value has them. */
inline std::array<Ids, 2> content_of(const Object &v)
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

inline IdArrayPtr list_of(const Ids &ids)
{
  Vector<PersistentId, 1> all;
  for (const PersistentId &one : ids) {
    all.append(one);
  }
  return make_ids(std::move(all));
}

inline const OpTable &table()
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
inline const TypeId kListed = table().find_type("listed");

/** How a value gives its ids. */
enum class Way { OneByOne, OneList, ManyLists, Mixed };
constexpr Way kWays[] = {Way::OneByOne, Way::OneList, Way::ManyLists, Way::Mixed};

struct Content {
  Ids elements, mentions;
  /** Of an output: the place of the input whose object it is, or -1. */
  int input = -1;
};

inline ObjectPtr value_of(const Content &content, Way way)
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

inline IdBook book_of(int depth, std::vector<Level> others = {}, std::vector<Pair> pairs = {})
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
inline std::string outcome_text(bool ok, const std::string &why, const std::vector<Level> &others,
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

inline Outcomes run(const Case &c, Way way, std::vector<Hash128> *hashes = nullptr)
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
    /* Each value is freed before the next value arrives, because no one else holds the value. */
    Datum v;
    string why;
    ObjectPtr object = content.input >= 0 ? inputs[content.input].shared_object() : value_of(content, way);
    const bool ok = book.give(kListed, std::move(object), 1000, v, why);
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
inline Outcomes check(const Case &c)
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

inline std::string with_id(const char *text, PersistentId one)
{
  string out = text;
  append_hash(out, one);
  return out.c_str();
}

} // namespace ubertopo::test::listed
