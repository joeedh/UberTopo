/* attr.join_equal (docs/plans/2026-12-29-wires-between-copies.md, "The ops"): the types that can be compared, empty refs
 * and texts, one_to_one, the ref to the partner, every error, and random tables against a search over all pairs. */

#include "support/proc_join_equal.h"
#include "support/proc_poses.h"

#include <array>
#include <random>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

const OpTable &ops()
{
  static const OpTable table = [] {
    OpTable t = pose_table();
    string why;
    UT_CHECK(add_join_equal(t, why));
    return t;
  }();
  return table;
}
struct JoinBench : PoseBench {
  explicit JoinBench(const DefMaker &d)
  {
    table = &ops();
    use_defs(*this, {&d});
  }
};
std::string add_cells(DefMaker &d, const std::vector<Cell> &cells)
{
  return d.add("cell.rows", {{"items", cell_list(cells)}});
}
std::string join(DefMaker &d, const std::string &items, const std::string &from, const ColumnNames &columns,
                 const JoinOptions &o = {})
{
  return add_equal_join(d, items, from, columns, ops(), o);
}

/* ---- Joining ---- */

const std::vector<Cell> kItems = {{1, 5, 1, 0.5, 0, "a", true},
                                  {2, 6, 1, 1.5, 0, "b", false},
                                  {3, 7, 2, 2.5, 0, "", true},
                                  {4, 8, 2, 3.5, 0, "c", false}};
const std::vector<Cell> kOthers = {{11, 8, 1, 10, 0, "", false},
                                   {12, 6, 1, 20, 0, "c", true},
                                   {13, 5, 9, 30, 0, "a", true},
                                   {14, 5, 1, 40, 0, "a", false}};

/** The places of the rows of @p part in @p all: `0 3`. */
std::string places_in(const Collection &part, const Collection &all)
{
  std::string out;
  for (int row = 0; row < part.size(); row++) {
    const int at = all.ids()->all().index_of((*part.ids())[row]);
    UT_CHECK(at >= 0 && (*part.draw_keys())[row] == (*all.draw_keys())[at]);
    out += (out.empty() ? "" : " ") + std::to_string(at);
  }
  return out;
}
/** Runs a join of kItems with kOthers. Expects these rows in `match`, their partners, and these rows in `rest`. */
bool joins(const ColumnNames &columns, const char *match, const char *partners, const char *rest)
{
  DefMaker d(ops(), "d1");
  const std::string items = add_cells(d, kItems), from = add_cells(d, kOthers);
  const std::string made = join(d, items, from, columns, {"to_", "partner"});
  for (const std::string &out : {items, from, made, rest_of(made)}) {
    d.out("coll", out);
  }
  JoinBench b(d);
  b.run_ok();
  const Collection &m = b.coll(2), &r = b.coll(3);
  const std::string want = std::string("ref") + (*partners ? " " : "") + partners;
  bool good = is_text(places_in(m, b.coll(0)), match) && is_text(places_in(r, b.coll(0)), rest) &&
              is_text(cells_text(*m.find("partner"), b.coll(1).ids().get()), want.c_str());
  /* the columns of from, with the prefix, and nothing new in rest */
  std::string names = names_text(b.coll(0));
  good &= is_text(names_text(r), names.c_str()) && m.columns().size() == b.coll(0).columns().size() * 2 + 1;
  for (int row = 0; row < m.size(); row++) {
    const int partner = b.coll(1).ids()->all().index_of((*m.find("partner")->refs())[row]);
    good &= m.find("to_f")->number(row) == kOthers[size_t(partner)].f &&
            m.find("to_s")->text(row) == std::string_view(kOthers[size_t(partner)].s);
  }
  /* nothing runs again */
  b.run_ok();
  return good && b.r.stats.op_runs == 0;
}

void test_joining()
{
  /* whole numbers */
  UT_CHECK(joins({{"i", ""}, {"j", "j"}}, "0 1", "3 1", "2 3"));
  UT_CHECK(joins({{"i", "i"}, {"j", "j"}, {"key", "key"}}, "", "", "0 1 2 3"));
  /* texts and flags; row 2 and the first of from have empty texts */
  UT_CHECK(joins({{"s", ""}, {"b", "b"}}, "0", "2", "1 2 3"));
  UT_CHECK(joins({{"s", ""}, {"j", "j"}}, "0", "3", "1 2 3"));
}

/* Refs, entries from column_pair.add, and tables without rows. */
void test_before_and_refs()
{
  DefMaker d(ops(), "d1");
  const std::string line = d.add("x.next", {{"items", add_cells(d, kItems)}});
  const std::string selves = d.add("x.self", {{"items", line}});
  const auto pair = [&](const char *column, const char *other, const std::string &before) {
    return d.add("column_pair.add", {{"before", before}, {"column", text_value(column)}, {"other", text_value(other)}});
  };
  JoinOptions o;
  o.before = pair("next", "self", "none");
  const std::string after = join(d, line, selves, {}, o);
  const std::string both = join(d, line, selves, {{"i", ""}}, o);
  for (const std::string &out : {line, after, rest_of(after), both}) {
    d.out("coll", out);
  }
  /* a column of null refs has no partners in itself */
  const std::string last = d.add("x.next", {{"items", add_cells(d, {{9}})}});
  d.out("coll", join(d, last, last, {{"next", ""}}));
  d.out("coll", rest_of(join(d, last, last, {{"next", ""}})));
  /* tables without rows */
  const std::string none = add_cells(d, {});
  d.out("coll", join(d, none, line, {{"i", ""}}));
  const std::string of_none = join(d, line, none, {{"i", ""}}, {"to_", "at", true});
  d.out("coll", of_none);
  d.out("coll", rest_of(of_none));
  JoinBench b(d);
  b.run_ok();
  UT_CHECK(is_text(places_in(b.coll(1), b.coll(0)), "0 1 2") && is_text(places_in(b.coll(2), b.coll(0)), "3"));
  UT_CHECK(is_text(cells_text(*b.coll(1).find("to_i")), "int 6 7 8"));
  UT_CHECK(b.coll(3).size() == 0);
  UT_CHECK(b.coll(4).size() == 0 && b.coll(5).size() == 1);
  UT_CHECK(b.coll(6).size() == 0 && b.coll(6).find("to_i") && b.coll(7).size() == 0 && b.coll(7).find("at"));
  UT_CHECK(b.r.outputs[8].content_hash() == b.r.outputs[0].content_hash());
}

/* ---- Errors ---- */

std::string row_text(const Collection &items, int row)
{
  string out;
  append_row(out, *items.ids(), row);
  return out.c_str();
}
/** Whether the join ends with exactly this error, in which `I2` is row 2 of items and `F2` row 2 of from. */
bool refuses(const std::vector<Cell> &items, const std::vector<Cell> &from, const ColumnNames &columns,
             const char *message, const JoinOptions &o = {})
{
  DefMaker d(ops(), "d1"), rows(ops(), "d1");
  const auto tables = [&](DefMaker &to) {
    const std::string a = to.add("x.next", {{"items", add_cells(to, items)}});
    const std::string b = to.add("x.next", {{"items", add_cells(to, from)}});
    return std::array<std::string, 2>{a, b};
  };
  const auto t = tables(d), only = tables(rows);
  d.out("coll", join(d, t[0], t[1], columns, o));
  rows.out("coll", only[0]);
  rows.out("coll", only[1]);
  JoinBench b(d), of(rows);
  of.run_ok();
  std::string want;
  for (const char *c = message; *c; c++) {
    if ((*c == 'I' || *c == 'F') && c[1] >= '0' && c[1] <= '9') {
      want += row_text(of.coll(*c == 'F'), c[1] - '0');
      c++;
    }
    else {
      want += *c;
    }
  }
  if (b.attempt()) {
    fprintf(stderr, "no error, but wanted: %s\n", want.c_str());
    return false;
  }
  /* describe() can add which input it is about */
  const std::string got = b.r.error.describe().c_str();
  const size_t at = got.find(want), end = at + want.size();
  if (at == std::string::npos || (end < got.size() && got[end] != ';')) {
    fprintf(stderr, "  got:    %s\n  wanted: %s\n", got.c_str(), want.c_str());
    return false;
  }
  return b.r.error.code == ErrorCode::OpFailed;
}

void test_errors()
{
  const auto fails = [](const ColumnNames &columns, const char *message, const JoinOptions &o = {}) {
    return refuses(kItems, kOthers, columns, message, o);
  };
  UT_CHECK(fails({}, "attr.join_equal: the list of columns is empty"));
  const char *const names = R"(it has "b", "color", "f", "g", "i", "j", "key", "next", "s", "v2", "v3", "v4")";
  UT_CHECK(fails({{"i", ""}, {"nobody", "i"}}, (std::string("items has no column \"nobody\"; ") + names).c_str()));
  UT_CHECK(fails({{"i", "nobody"}}, (std::string("from has no column \"nobody\"; ") + names).c_str()));
  /* types */
  const std::string only = " but only refs, texts, whole numbers and flags can be compared";
  UT_CHECK(fails({{"i", "s"}}, "the column \"i\" of items has values of the type int, but \"s\" of from has values of the "
                               "type string"));
  UT_CHECK(fails({{"f", ""}}, ("the column \"f\" of items has values of the type float," + only +
                               "; column.floor makes whole numbers of floats").c_str()));
  UT_CHECK(fails({{"i", "f"}}, ("the column \"f\" of from has values of the type float," + only +
                                "; column.floor makes whole numbers of floats").c_str()));
  UT_CHECK(fails({{"v3", ""}}, ("the column \"v3\" of items has values of the type vec3," + only).c_str()));
  /* names */
  UT_CHECK(fails({{"i", ""}, {"j", ""}}, "items has a column \"b\" already", {""}));
  UT_CHECK(fails({{"i", ""}, {"j", ""}},
                 "the ref to the partner can't have the name \"next\", because items has such a column", {"to_", "next"}));
  UT_CHECK(fails({{"i", ""}, {"j", ""}},
                 "the ref to the partner can't have the name \"to_next\", because a column of from gets it",
                 {"to_", "to_next"}));
  /* the column of items is the key of an entry */
  UT_CHECK(fails({{"i", "i"}, {"i", "j"}}, "entries 0 and 1 have the key \"i\""));
  /* two partners */
  UT_CHECK(fails({{"i", ""}}, "attr.join_equal: I0 of items has two partners, F2 and F3 of from, by \"i\" = \"i\""));
  UT_CHECK(refuses({{1, 3}, {2, 4, 0, 0, 0, "x"}}, {{5, 4, 0, 0, 0, "x"}, {6, 4, 0, 0, 0, "x"}, {7, 4, 0, 0, 0, "x"}},
                   {{"i", ""}, {"s", ""}},
                   "I1 of items has two partners, F0 and F1 of from, by \"i\" = \"i\", \"s\" = \"s\""));
  /* one partner for two rows */
  JoinOptions one;
  one.one_to_one = true;
  UT_CHECK(refuses({{1, 3}, {2, 4}, {3, 5}, {4, 4}, {5, 4}}, {{5, 9, 4}, {6, 9, 3}}, {{"i", "j"}},
                   "attr.join_equal: I1 and I3 of items have the same partner, F0 of from, by \"i\" = \"j\"; one_to_one "
                   "allows each partner once",
                   one));
  /* the same table without one_to_one, and two rows of from that nothing asks for */
  DefMaker d(ops(), "d1");
  d.out("coll", join(d, add_cells(d, {{1, 3}, {2, 4}, {3, 4}}), add_cells(d, {{5, 4}, {6, 8}, {7, 8}}), {{"i", ""}}));
  JoinBench b(d);
  b.run_ok();
  UT_CHECK(b.coll(0).size() == 2 && is_text(cells_text(*b.coll(0).find("to_key")), "int 5 5"));
  /* a table without the type coll, and a second call */
  OpTable bare;
  string why;
  UT_CHECK(!add_join_equal(bare, why) && std::string(why.c_str()).find("coll") != std::string::npos);
  OpTable twice = ops();
  UT_CHECK(!add_join_equal(twice, why));
}

/* ---- Random tables ---- */

struct Refs {
  std::vector<int> rows; /* of the base table, or -1 */
};
std::string add_refs(DefMaker &d, const std::string &items, const std::string &base, const Refs &refs)
{
  return add_change(
      d, items,
      [refs](Collection &out, const Collection *base) { out = with_refs(out, "ref", ids_of(*base, refs.rows)); }, base);
}

/** What the search over all pairs finds. */
struct Search {
  std::vector<int> partner; /* by row of items, or -1 */
  std::string error;
};
Search search(const Collection &items, const Collection &from, const ColumnNames &columns, bool one_to_one)
{
  const auto equal = [&](int row, int other) {
    for (const auto &[a, b] : columns) {
      const Cells &x = *items.find(a), &y = *from.find(b);
      bool same = false;
      switch (x.type()) {
      case CellType::Int:
        same = x.whole(row) == y.whole(other);
        break;
      case CellType::Bool:
        same = x.boolean(row) == y.boolean(other);
        break;
      case CellType::String:
        same = !x.text(row).empty() && x.text(row) == y.text(other);
        break;
      default:
        same = !((*x.refs())[row] == PersistentId()) && (*x.refs())[row] == (*y.refs())[other];
      }
      if (!same) {
        return false;
      }
    }
    return true;
  };
  Search s;
  for (int row = 0; row < items.size(); row++) {
    std::vector<int> found;
    for (int other = 0; other < from.size(); other++) {
      if (equal(row, other)) {
        found.push_back(other);
      }
    }
    if (found.size() > 1) {
      s.error = row_text(items, row) + " of items has two partners, " + row_text(from, found[0]) + " and " +
                row_text(from, found[1]) + " of from, by ";
      return s;
    }
    s.partner.push_back(found.empty() ? -1 : found[0]);
    for (int before = 0; one_to_one && !found.empty() && before < row; before++) {
      if (s.partner[size_t(before)] == found[0]) {
        s.error = row_text(items, before) + " and " + row_text(items, row) + " of items have the same partner, " +
                  row_text(from, found[0]) + " of from, by ";
        return s;
      }
    }
  }
  return s;
}

/** Whether the columns of @p got with these names are those of @p want at @p rows. */
bool same_columns(const Collection &got, const Collection &want, const std::vector<int> &rows, const char *prefix)
{
  RowMap map;
  for (const int row : rows) {
    map.at.append(row);
  }
  for (const Collection::Column &c : want.columns()) {
    string why;
    const Cells *cells = got.find((std::string(prefix) + c.name.c_str()).c_str());
    if (!cells || cells->hash() != take_rows(c.cells, map, why)->hash()) {
      return false;
    }
  }
  return true;
}

void test_random()
{
  std::mt19937 random(20261229);
  const auto below = [&](int n) { return int(random() % uint32_t(n)); };
  int errors = 0, matched = 0, without = 0;
  constexpr int kGraphs = 400;
  for (int graph = 0; graph < kGraphs; graph++) {
    static const char *const kTexts[] = {"", "a", "b", "ab", "a ", "c", "d", "e"};
    const int range = 2 + below(60);
    const auto rows = [&](int count, int first) {
      std::vector<Cell> cells;
      for (int i = 0; i < count; i++) {
        cells.push_back({first + i, below(range) - range / 2, below(range), 0.25 * i, 0, kTexts[below(8)], below(2) == 1});
      }
      return cells;
    };
    const auto refs = [&](int count) {
      Refs out;
      for (int i = 0; i < count; i++) {
        out.rows.push_back(below(13) - 1);
      }
      return out;
    };
    const int n = below(30), m = below(20);
    ColumnNames columns;
    const ColumnNames all = {{"i", "i"}, {"j", "i"}, {"s", "s"}, {"b", "b"}, {"ref", "ref"}, {"i", "j"}};
    for (const auto &pair : all) {
      const bool twice = !columns.empty() && std::string(columns[0].first) == pair.first;
      if (below(4) == 0 && !twice) { /* the first name is the key of the list */
        columns.push_back(pair);
      }
    }
    if (columns.empty()) {
      columns.push_back(all[size_t(below(6))]);
    }
    const bool one_to_one = below(2) == 1;
    DefMaker d(ops(), "d1");
    const std::string base = add_cells(d, rows(12, 1000));
    /* one after another, because compilers evaluate arguments in different orders */
    const std::string plain_items = add_cells(d, rows(n, 1)), plain_from = add_cells(d, rows(m, 100));
    const std::string items = add_refs(d, plain_items, base, refs(n));
    const std::string from = add_refs(d, plain_from, base, refs(m));
    DefMaker tables = d;
    tables.out("coll", items);
    tables.out("coll", from);
    const std::string made = join(d, items, from, columns, {"to_", "partner", one_to_one});
    d.out("coll", made);
    d.out("coll", rest_of(made));
    JoinBench a(tables), b(d);
    a.run_ok();
    const Collection &x = a.coll(0), &y = a.coll(1);
    const Search want = search(x, y, columns, one_to_one);
    if (!want.error.empty()) {
      errors++;
      UT_CHECK(b.fails(ErrorCode::OpFailed, want.error.c_str()));
      continue;
    }
    b.run_ok();
    std::vector<int> match, rest, partners;
    for (int row = 0; row < n; row++) {
      const int partner = want.partner[size_t(row)];
      (partner >= 0 ? match : rest).push_back(row);
      if (partner >= 0) {
        partners.push_back(partner);
      }
    }
    matched += int(match.size());
    without += int(rest.size());
    const Collection &got = b.coll(0), &left = b.coll(1);
    UT_CHECK(got.size() == int(match.size()) && left.size() == int(rest.size()));
    UT_CHECK(same_columns(got, x, match, "") && same_columns(got, y, partners, "to_") &&
             same_columns(left, x, rest, "") && left.columns().size() == x.columns().size());
    for (int i = 0; i < got.size() && i < int(match.size()); i++) {
      UT_CHECK((*got.ids())[i] == (*x.ids())[match[size_t(i)]]);
      UT_CHECK((*got.draw_keys())[i] == (*x.draw_keys())[match[size_t(i)]]);
      UT_CHECK((*got.find("partner")->refs())[i] == (*y.ids())[partners[size_t(i)]]);
    }
    for (int i = 0; i < left.size() && i < int(rest.size()); i++) {
      UT_CHECK((*left.ids())[i] == (*x.ids())[rest[size_t(i)]]);
    }
  }
  printf("  %d graphs: %d with an error, %d rows with a partner, %d without\n", kGraphs, errors, matched, without);
  UT_CHECK(errors > 20 && errors < kGraphs - 60 && matched > 100 && without > 100);
}

} // namespace

int main()
{
  test_joining();
  test_before_and_refs();
  test_errors();
  test_random();
  return ut_test_end();
}
