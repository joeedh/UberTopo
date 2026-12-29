#pragma once

/* For the tests of RunOptions::copy_row_keys: pieces of graphs, what the keys have to be, and a comparison with a run
 * without the option. */

#include "proc_each_output.h"
#include "proc_poses.h"

namespace ubertopo::test {

/** pose_table() with the ops that make texts for a column. */
inline const OpTable &key_table()
{
  static const OpTable table = [] {
    OpTable t = pose_table();
    string why;
    UT_CHECK(add_column_text(t, why) && add_column_join_text(t, why));
    return t;
  }();
  return table;
}

struct KeyBench : PoseBench {
  KeyBench()
  {
    table = &key_table();
    options.copy_row_keys = true;
  }
  /** The last definition is the root. */
  explicit KeyBench(const std::vector<const DefMaker *> &defs) : KeyBench()
  {
    use_defs(*this, defs);
  }
};

/* ---- Pieces of a graph ---- */

/** An assembly of one box. */
inline std::string add_box(DefMaker &d, double body = 1)
{
  return add_tables(d, {{"boxes", add_instances(d, add_origin(d), add_part(d, body, {{"top", "", {0, 0, 1}}}))}});
}
inline std::string add_places(DefMaker &d, const std::vector<Place> &places)
{
  return d.add("place.points", {{"points", place_list(places)}});
}
/** The same rows with another key, which is @p text, a slash and the key from before. */
inline std::string add_key_text(DefMaker &d, const std::string &items, const From &text)
{
  const std::string first = d.add("column.text", {{"rows", items}, {"text", text}});
  return set_column(d, items, "key",
                    d.add("column.join_text",
                          {{"a", first}, {"b", get_column(d, items, "key")}, {"between", text_value("/")}}));
}

/* ---- What the keys have to be ---- */

/** The key of each part that has one. */
using PartKeys = std::map<PersistentId, std::string>;

/** Adds the parts of @p items, which are copies on the rows of @p places. It goes by the order, which assembly.place
 * promises: all parts of the first row, then those of the second. False if `copy_of` says otherwise. */
inline bool add_part_keys(const Collection &items, const Collection &places, PartKeys &out)
{
  if (items.size() == 0) {
    return true;
  }
  const Cells *copy_of = items.find(kCopyOfColumn), *keys = places.find("key");
  if (!copy_of || places.size() == 0 || items.size() % places.size() != 0) {
    return false;
  }
  const int parts = items.size() / places.size();
  for (int i = 0; i < items.size(); i++) {
    if (!((*copy_of->refs())[i] == (*places.ids())[i / parts])) {
      return false;
    }
    const std::string key(keys && keys->type() == CellType::String ? keys->text(i / parts) : "");
    if (!key.empty()) {
      out[(*items.ids())[i]] = key;
    }
  }
  return true;
}

/** How @p got differs from exactly @p want, or has another form than its description says; empty if not at all. */
inline std::string wrong_keys(const CopyRowKeys &got, const PartKeys &want)
{
  std::set<std::string> known, used;
  for (const string &text : got.texts) {
    if (text.size() == 0 || !known.insert(text.c_str()).second) {
      return std::string("a text that is empty or there twice: '") + text.c_str() + "'";
    }
  }
  for (size_t i = 0; i < got.parts.size(); i++) {
    const CopyRowKeys::Part &p = got.parts[i];
    if (i > 0 && !(got.parts[i - 1].id < p.id)) {
      return "the parts aren't in order";
    }
    if (p.text < 0 || p.text >= int(got.texts.size())) {
      return "a text that isn't there";
    }
    const string *found = got.find(p.id);
    if (!found || found != &got.texts[p.text]) {
      return "find() gives something else";
    }
    const auto wanted = want.find(p.id);
    if (wanted == want.end()) {
      return std::string("a part too many, with ") + found->c_str();
    }
    if (wanted->second != found->c_str()) {
      return "a part has " + std::string(found->c_str()) + " and not " + wanted->second;
    }
    used.insert(found->c_str());
  }
  if (got.parts.size() != want.size()) {
    return std::to_string(want.size() - got.parts.size()) + " of " + std::to_string(want.size()) + " parts are missing";
  }
  if (used.size() != known.size()) {
    return "a text that no part has";
  }
  return got.find(ident::kNoId) ? "a key for the null id" : "";
}

/** How two runs, each with its cache, differ in anything but the keys; empty if in nothing. */
inline std::string run_difference(const Bench &a, const Bench &b)
{
  const RunResult &x = a.r, &y = b.r;
  if (!same_error(x.error, y.error) || x.errors.size() != y.errors.size() || x.outputs.size() != y.outputs.size() ||
      x.dropped.size() != y.dropped.size() || !(hash_state(x.state) == hash_state(y.state))) {
    return "another error or state";
  }
  for (size_t i = 0; i < x.errors.size(); i++) {
    if (!same_error(x.errors[i], y.errors[i])) {
      return "another error of an output";
    }
  }
  for (size_t i = 0; i < x.outputs.size(); i++) {
    if (!same_datum(x.outputs[i], y.outputs[i])) {
      return "another output";
    }
  }
  const auto numbers = [](const Bench &of) {
    const RunStats &s = of.r.stats;
    std::vector<int64_t> all = {s.steps, s.op_runs, s.cache_hits, s.state_reads, s.rename_hits, s.kept_made};
    for (const int64_t n : {s.kept_hits, s.given_bytes, s.result_bytes, s.renamed_bytes, s.thrown_out.entries,
                            s.thrown_out.bytes, int64_t(s.renames.completed), int64_t(s.renames.changed_back),
                            of.cache.bytes(), int64_t(of.cache.size())}) {
      all.push_back(n);
    }
    all.insert(all.end(), s.runs_of.begin(), s.runs_of.end());
    all.insert(all.end(), s.hits_of.begin(), s.hits_of.end());
    return all;
  };
  if (numbers(a) != numbers(b)) {
    return "other statistics";
  }
  const auto keys = [](const Bench &of) {
    const auto all = of.cache.keys();
    return std::set<Hash128>(all.begin(), all.end());
  };
  return keys(a) == keys(b) ? "" : "the cache has other keys";
}

} // namespace ubertopo::test
