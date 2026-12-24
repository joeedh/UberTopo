/* proc/: lists of records, as parameters and on links (docs/plans/2026-12-23-evaluator-core/lists.md).
 * `--times` prints how long some lists take, and checks nothing. */

#include "support/proc_bench.h"

#include <chrono>
#include <cstring>

using namespace ubertopo::test;

using Record = std::vector<Value>;
using Kind = ValueSlot::Kind;

/* ---- The table: two list types, and ops on them ---- */

static Value text_value(const char *s)
{
  Value v;
  v.type = kString;
  v.s = s;
  return v;
}
static Value flag(bool b)
{
  Value v;
  v.type = kBool;
  v.b = b;
  return v;
}

/* Input `before` and parameter `items`; gives the joined list. */
static void echo(OpCall &c)
{
  if (const Records r = c.records(0, 0)) {
    c.give(0, r.list);
  }
}

/* The same, and makes a point from each entry. */
static void make_points(OpCall &c)
{
  const Records r = c.records(0, 0);
  if (!r) {
    return;
  }
  Elements out;
  for (int e = 0; e < r.size(); e++) {
    Hasher128 h(ubertopo::ident::tag::TestOnly);
    for (int f = 0; f < int(r.list->type().fields.size()); f++) {
      h.h128(Datum(c.table(), r.list->value(e, f)).hash());
    }
    out.items.push_back(Element{c.make_id(r.names[e]), {}, h.finish().lo});
  }
  c.give(0, make_object(std::move(out)));
}

/* What an op may not give. Parameter: which mistake. */
static void bad_list(OpCall &c)
{
  const TypeId stop = c.table().find_type("stop"), part = c.table().find_type("part");
  const int64_t mistake = c.param(0).i;
  ListBuilder b(c.table().type(mistake == 1 ? part : stop)->list);
  if (mistake == 1) {
    return c.give(0, b.finish());
  }
  const Value entry[] = {whole(0), number(mistake == 2 ? NAN : 1)};
  for (int i = 0; i < (mistake == 3 ? kMaxListEntries + 1 : 1); i++) {
    b.append(entry);
  }
  if (mistake != 4) {
    c.give(0, b.finish());
  }
}

/* A list and document elements in one op: the elements' ids are allowed, as without a list. */
static void rows_and_list(OpCall &c)
{
  Elements out;
  for (const SnapshotRow &row : c.param(0).rows) {
    out.items.push_back(Element{row.id, {}, uint64_t(c.records(1).size())});
  }
  c.give(0, make_object(std::move(out)));
}

static bool add_list_ops(OpTable &t, const char *name, TypeId list, string &why)
{
  OpDef op = make_op("", 1, {input("before", list, true)}, {{"items", list}}, {{"items", list, false, Value()}});
  op.name = string(name) + ".echo";
  op.fn = echo;
  if (t.add_op(op, why) < 0) {
    return false;
  }
  op.name = string(name) + ".points";
  op.outputs[0] = OutputDef{"out", element_table().points};
  op.fn = make_points;
  return t.add_op(op, why) >= 0;
}

struct ListTable {
  OpTable table;
  TypeId side, stop, part;
};

static ListTable make_list_table(bool reversed = false)
{
  ListTable t{element_table().table, 0, 0, 0};
  string why;
  TypeDef side;
  side.name = "side";
  side.kind = TypeKind::Enum;
  side.items = reversed ? Vector<string>{"right", "left"} : Vector<string>{"left", "right"};
  t.side = t.table.add_type(side, why);
  t.stop = t.table.add_list(ListDef{"stop", {{"id", kInt, {}}, {"at", kFloat, {}}}, "id"}, why);
  t.part = t.table.add_list(ListDef{"part",
                                    {{"size", kVec2, {}},
                                     {"side", t.side, {}},
                                     {"name", kString, {}},
                                     {"on", kBool, {}},
                                     {"count", kInt, {}},
                                     {"up", kVec3, {}},
                                     {"color", kVec4, {}}},
                                    "name"},
                            why);
  UT_CHECK(t.side >= 0 && t.stop >= 0 && t.part >= 0);
  UT_CHECK(add_list_ops(t.table, "stop", t.stop, why) && add_list_ops(t.table, "part", t.part, why));
  OpDef op = make_op("bad", 1, {}, {{"items", t.stop}}, {{"mistake", kInt, false, Value()}});
  op.fn = bad_list;
  UT_CHECK(t.table.add_op(op, why) >= 0);
  op = make_op("rows", 1, {}, {{"out", element_table().points}},
               {{"rows", element_table().rows, false, Value()}, {"items", t.stop, false, Value()}});
  op.fn = rows_and_list;
  UT_CHECK(t.table.add_op(op, why) >= 0);
  return t;
}

static const ListTable &lists()
{
  static const ListTable t = make_list_table();
  return t;
}

static ListPtr make_list(TypeId type, const std::vector<Record> &records, const OpTable &t = lists().table)
{
  ListBuilder b(t.type(type)->list);
  for (const Record &r : records) {
    b.append(r.data());
  }
  return b.finish();
}
static Value list_of(TypeId type, const std::vector<Record> &records)
{
  return list_value(type, make_list(type, records));
}
static Record stop(int64_t id, double at)
{
  return {whole(id), number(at)};
}

static bool says(const Error &error, ErrorCode code, const char *part)
{
  if (error.code == code && std::string(error.describe().c_str()).find(part) != std::string::npos) {
    return true;
  }
  fprintf(stderr, "error: %s\n  wanted: %s\n", error.describe().c_str(), part);
  return false;
}

/* ---- Graphs ---- */

/* `count` nodes NAME.add from id 10, and then node 9000, the op that gives the root's result. */
static std::string chain_text(const ListTable &t, TypeId type, int count, const char *op, const char *out)
{
  const std::string name = t.table.type(type)->name.c_str();
  const ListType &list = *t.table.type(type)->list;
  std::string s = "def d1 root\n  out 1 " + std::string(out) + " \"out\"\n";
  auto before = [&](int i) {
    s += "    before = " + (i == 0 ? std::string("none") : std::to_string(9 + i) + " items") + "\n";
  };
  for (int i = 0; i < count; i++) {
    s += "  node " + std::to_string(10 + i) + " " + name + ".add\n";
    before(i);
    for (const ListType::Field &f : list.fields) {
      if (f.kind != TypeKind::Enum) {
        s += "    " + std::string(f.name.c_str()) + " = value\n";
      }
    }
  }
  s += "  node 9000 " + name + "." + op + "\n";
  before(count);
  return graph_text(s + "  result 1 = 9000 " + (op == std::string("echo") ? "items" : "out") + "\n");
}

/* The first @p linked records come from NAME.add nodes, the others are the parameter. */
static Bench chain(TypeId type, const std::vector<Record> &records, size_t linked, const char *op = "points")
{
  const ListTable &t = lists();
  Bench b;
  b.table = &t.table;
  const char *out = op == std::string("echo") ? t.table.type(type)->name.c_str() : "points";
  b.use(chain_text(t, type, int(linked), op, out));
  const ListType &list = *t.table.type(type)->list;
  for (size_t r = 0; r < linked; r++) {
    int in = 1, param = 0;
    for (size_t f = 0; f < list.fields.size(); f++) {
      const bool item = list.fields[f].kind == TypeKind::Enum;
      b.set("d1", int64_t(10 + r), records[r][f], item ? Kind::Param : Kind::Input, item ? param++ : in++);
    }
  }
  b.set("d1", 9000, list_of(type, {records.begin() + ptrdiff_t(linked), records.end()}));
  return b;
}

static std::vector<PersistentId> point_ids(const Bench &b)
{
  std::vector<PersistentId> out;
  for (const Element &e : b.out(0).items) {
    out.push_back(e.id);
  }
  return out;
}

/* ---- T3 ---- */

static Record random_record(const OpTable &t, const ListType &type, Random &rng, int place)
{
  Record r;
  for (const ListType::Field &f : type.fields) {
    r.push_back(random_value(t, f.type, rng));
  }
  if (type.key >= 0) { /* some without a key, and no two keys alike */
    const bool none = rng.below(3) == 0;
    r[size_t(type.key)] = type.fields[type.key].kind == TypeKind::Int
                              ? whole(none ? 0 : place + 1)
                              : text_value(none ? "" : ("k\"" + std::to_string(place)).c_str());
  }
  return r;
}

static void test_same_from_parameter_and_links()
{
  Random rng(11);
  for (TypeId type : {lists().stop, lists().part}) {
    const ListType &list = *lists().table.type(type)->list;
    for (int size : {0, 1, 2, 7}) {
      std::vector<Record> records;
      for (int i = 0; i < size; i++) {
        records.push_back(random_record(lists().table, list, rng, i));
      }
      Bench whole_list = chain(type, records, 0), whole_echo = chain(type, records, 0, "echo");
      whole_list.run_ok();
      whole_echo.run_ok();
      UT_CHECK(whole_list.out(0).items.size() == size_t(size));
      UT_CHECK(as_list(whole_echo.r.outputs[0].object())->hash() == make_list(type, records)->hash());
      for (size_t linked = 1; linked <= records.size(); linked++) {
        Bench b = chain(type, records, linked), e = chain(type, records, linked, "echo");
        b.run_ok();
        e.run_ok();
        UT_CHECK(b.r.outputs[0].hash() == whole_list.r.outputs[0].hash());
        UT_CHECK(e.r.outputs[0].hash() == whole_echo.r.outputs[0].hash());
      }
    }
  }
}

/* ---- T4 and the keys ---- */

static void test_keys_keep_ids()
{
  const std::vector<Record> start = {stop(7, 1), stop(3, 2), stop(9, 3), stop(4, 4)};
  Bench b = chain(lists().stop, start, 0);
  auto ids = [&](const std::vector<Record> &records) {
    b.set("d1", 9000, list_of(lists().stop, records));
    b.run_ok();
    std::map<int64_t, PersistentId> out;
    const std::vector<PersistentId> all = point_ids(b);
    UT_CHECK(all.size() == records.size());
    for (size_t i = 0; i < all.size(); i++) {
      out[records[i][0].i] = all[i];
    }
    return out;
  };
  const auto first = ids(start);
  UT_CHECK(first.size() == 4);

  std::vector<Record> now = start;
  now.insert(now.begin(), stop(5, 0)); /* before all others */
  now.insert(now.begin() + 3, stop(6, 2.5));
  auto after = ids(now);
  for (const auto &[key, id] : first) {
    UT_CHECK(after[key] == id);
  }
  std::swap(now[0], now[5]);
  now[2][1] = number(100); /* another value, the same entry */
  UT_CHECK(ids(now) == after);
  now.erase(now.begin() + 1);
  after = ids(now);
  UT_CHECK(after.size() == 5);
  for (const auto &[key, id] : after) {
    UT_CHECK(!first.count(key) || first.at(key) == id);
  }

  /* links or parameter: the same entry has the same ids */
  Bench linked = chain(lists().stop, start, 2);
  linked.run_ok();
  UT_CHECK(point_ids(linked)[1] == first.at(3) && point_ids(linked)[2] == first.at(9));
}

static void test_places_keep_ids()
{
  Bench b = chain(lists().stop, {stop(0, 1), stop(0, 2)}, 0);
  b.run_ok();
  const auto two = point_ids(b);
  UT_CHECK(!(two[0] == two[1]));
  b.set("d1", 9000, list_of(lists().stop, {stop(0, 5), stop(0, 1), stop(0, 2)}));
  b.run_ok();
  const auto three = point_ids(b);
  UT_CHECK(three[0] == two[0] && three[1] == two[1]); /* by place, so the entries' ids moved */
}

/* A key and a place with one number, and a list of a type with string keys. */
static void test_keys_and_places_differ()
{
  std::set<PersistentId> names;
  for (int place : {0, 1}) {
    for (int64_t key : {1, 2}) {
      std::vector<Record> records = {stop(0, 1), stop(0, 2)};
      records[size_t(place)] = stop(key, 3);
      Bench b = chain(lists().stop, records, 0);
      b.run_ok();
      const auto ids = point_ids(b);
      UT_CHECK(ids.size() == 2 && !(ids[0] == ids[1]));
      names.insert(ids.begin(), ids.end());
    }
  }
  UT_CHECK(names.size() == 4); /* keys 1 and 2, places 0 and 1 */

  Vector<PersistentId> ids;
  string why;
  Record a = {number(0), whole(0), text_value("1"), flag(false), whole(0), number(0), number(0)};
  a[0].type = kVec2;
  a[1].type = lists().side;
  a[5].type = kVec3;
  a[6].type = kVec4;
  Record none = a;
  none[2] = text_value("");
  UT_CHECK(name_entries(*make_list(lists().part, {a, none, none}), ids, why));
  UT_CHECK(ids.size() == 3 && !(ids[0] == ids[1]) && !(ids[1] == ids[2]) && !(ids[0] == ids[2]));
  UT_CHECK(!name_entries(*make_list(lists().part, {none, a, a}), ids, why));
  UT_CHECK(view(why) == "entries 1 and 2 have the key \"1\"");
}

static void test_equal_keys()
{
  const std::vector<Record> records = {stop(1, 0), stop(7, 0), stop(0, 0), stop(0, 0), stop(7, 0)};
  /* within a parameter: before a run */
  Bench b = chain(lists().stop, records, 0);
  Error error;
  UT_CHECK(!check_values(b.program, *b.table, b.layout, b.values, error));
  UT_CHECK(says(error, ErrorCode::DuplicateId, "d1/9000.items: entries 1 and 4 have the key 7") && error.node == 9000);
  /* across the link: in the run */
  b = chain(lists().stop, records, 2);
  UT_CHECK(check_values(b.program, *b.table, b.layout, b.values, error));
  UT_CHECK(b.fails(ErrorCode::OpFailed, "entries 1 and 4 have the key 7 (the first 2 are those of before); "
                                        "input before is from d1/11"));
  UT_CHECK(b.r.error.node == 9000);
  /* within the chain */
  b = chain(lists().stop, records, 5);
  UT_CHECK(b.fails(ErrorCode::OpFailed, "entries 1 and 4 have the key 7"));
  UT_CHECK(b.r.error.node == 14);
}

/* ---- The values text ---- */

struct ValuesText {
  Bench b;
  Hash128 graph;
  std::string text;
};

static ValuesText part_text()
{
  Random rng(5);
  std::vector<Record> records;
  for (int i = 0; i < 3; i++) {
    records.push_back(random_record(lists().table, *lists().table.type(lists().part)->list, rng, i));
  }
  ValuesText t{chain(lists().part, records, 1), {}, {}};
  t.graph = write_graph(t.b.program, *t.b.table, t.b.layout).hash;
  t.text = std::string(view(write_values(t.b.program, *t.b.table, t.b.layout, t.b.values, t.graph)));
  return t;
}
static ValuesText stop_text(const std::vector<Record> &records = {stop(4, 0.5), stop(0, 2)})
{
  ValuesText t{chain(lists().stop, records, 0), {}, {}};
  t.graph = write_graph(t.b.program, *t.b.table, t.b.layout).hash;
  t.text = std::string(view(write_values(t.b.program, *t.b.table, t.b.layout, t.b.values, t.graph)));
  return t;
}
static bool reads(const ValuesText &t, const std::string &text, RunValues &out, Error &error)
{
  return read_values(text, t.b.program, *t.b.table, t.b.layout, t.graph, Limits(), out, error);
}
static bool refused(const ValuesText &t, const std::string &text, ErrorCode code, const char *part)
{
  RunValues out;
  Error error;
  return !reads(t, text, out, error) && says(error, code, part);
}

static void test_values_text()
{
  const ValuesText t = stop_text();
  UT_CHECK(t.text.find("\nlist d1/9000.items stop 2 id at\n  row 4 0.5\n  row 0 2\nend\n") != std::string::npos);
  UT_CHECK(stop_text({}).text.find("\nlist d1/9000.items stop 0 id at\nend\n") != std::string::npos);
  for (const ValuesText &one : {t, stop_text({}), part_text()}) {
    RunValues out;
    Error error;
    if (!reads(one, one.text, out, error)) {
      fprintf(stderr, "%s\n%s\n", error.describe().c_str(), one.text.c_str());
      UT_CHECK(false);
      continue;
    }
    UT_CHECK(std::string(view(write_values(one.b.program, *one.b.table, one.b.layout, out, one.graph))) == one.text);
    for (size_t i = 0; i < out.defs[0].size(); i++) {
      UT_CHECK(Datum(*one.b.table, out.defs[0][i]).hash() == Datum(*one.b.table, one.b.values.defs[0][i]).hash());
    }
    for (size_t n = 0; n < one.text.size(); n++) {
      UT_CHECK(!reads(one, one.text.substr(0, n), out, error) && error.message.size() > 0);
    }
  }
}

static void test_wrong_values_text()
{
  const ValuesText t = stop_text();
  const std::string &s = t.text;
  const char *head = "expected the list's type, its number of entries and the names of its fields";
  UT_CHECK(refused(t, replaced(s, "stop 2", "stop 1"), ErrorCode::Malformed, "as many rows"));
  UT_CHECK(refused(t, replaced(s, "stop 2", "stop 3"), ErrorCode::Malformed, "as many rows"));
  UT_CHECK(refused(t, replaced(s, "stop 2", "stop 0"), ErrorCode::Malformed, "as many rows"));
  UT_CHECK(refused(t, replaced(s, "stop 2", "stop -1"), ErrorCode::Malformed, head));
  UT_CHECK(refused(t, replaced(s, "stop 2", "stop 02"), ErrorCode::NotCanonical, "stop 2 id at"));
  UT_CHECK(refused(t, replaced(s, "stop 2", "stop 65536"), ErrorCode::Malformed, "as many rows"));
  UT_CHECK(refused(t, replaced(s, "stop 2", "stop 65537"), ErrorCode::TooLarge, "65536 entries"));
  UT_CHECK(refused(t, replaced(s, "stop 2", "stop 9223372036854775807"), ErrorCode::TooLarge, "65536 entries"));
  UT_CHECK(refused(t, replaced(s, "stop 2", "part 2"), ErrorCode::Malformed, head));
  UT_CHECK(refused(t, replaced(s, "2 id at", "2 id where"), ErrorCode::Malformed, head));
  UT_CHECK(refused(t, replaced(s, "2 id at", "2 at id"), ErrorCode::Malformed, head));
  UT_CHECK(refused(t, replaced(s, "2 id at", "2 id"), ErrorCode::Malformed, head));
  UT_CHECK(refused(t, replaced(s, "2 id at", "2 id at at"), ErrorCode::Malformed, head));
  UT_CHECK(refused(t, replaced(s, "row 4 0.5", "row 4 nan"), ErrorCode::NotFinite, "NaN"));
  UT_CHECK(refused(t, replaced(s, "row 4 0.5", "row 4 1e999"), ErrorCode::NotFinite, "infinity"));
  UT_CHECK(refused(t, replaced(s, "row 4 0.5", "row 4.5 0.5"), ErrorCode::WrongType, "int"));
  UT_CHECK(refused(t, replaced(s, "row 4 0.5", "row 4 0.50"), ErrorCode::NotCanonical, "row 4 0.5"));
  UT_CHECK(refused(t, replaced(s, "row 4 0.5", "row 4"), ErrorCode::Malformed, "a row of the list"));
  UT_CHECK(refused(t, replaced(s, "row 4 0.5", "row 4 0.5 1"), ErrorCode::Malformed, "a row of the list"));
  UT_CHECK(refused(t, replaced(s, "row 4 0.5", "line 4 0.5"), ErrorCode::Malformed, "a row of the list"));
  UT_CHECK(refused(t, replaced(s, "  row 4", "   row 4"), ErrorCode::Malformed, "as many rows"));
  UT_CHECK(refused(t, replaced(s, "row 0 2", "row 4 2"), ErrorCode::DuplicateId, "entries 0 and 1 have the key 4"));
  UT_CHECK(refused(t, replaced(s, "list d1", "value d1"), ErrorCode::MissingInput, "expected `list d1/9000.items`"));
  UT_CHECK(refused(t, replaced(s, "9000.items", "9000.before"), ErrorCode::MissingInput, "list d1/9000.items"));

  const ValuesText p = part_text();
  const bool left = p.text.find(" left ", p.text.find("  row")) != std::string::npos;
  const size_t row = p.text.find("  row");
  UT_CHECK(refused(p, p.text.substr(0, row) + replaced(p.text.substr(row), left ? " left " : " right ", " middle "),
                   ErrorCode::WrongType, "side"));
}

/* Random damage: an error, or a text that is written the same. */
static void test_damaged_values_text()
{
  Random rng(77);
  const ValuesText texts[] = {stop_text(), part_text()};
  int accepted = 0;
  for (int i = 0; i < 6000; i++) {
    const ValuesText &t = texts[i % 2];
    std::string s = t.text;
    const size_t from = s.find("\nlist ");
    for (int n = 1 + rng.below(2); n > 0; n--) {
      const size_t at = from + size_t(rng.below(int(s.size() - from)));
      switch (rng.below(3)) {
      case 0:
        s[at] = " \n0123456789.-\"abx"[rng.below(17)];
        break;
      case 1:
        s.erase(at, 1 + size_t(rng.below(6)));
        break;
      default:
        s.insert(at, s.substr(from + size_t(rng.below(int(s.size() - from))), size_t(rng.below(12))));
        break;
      }
      s.resize(std::max(s.size(), from + 2), '\n');
    }
    RunValues out;
    Error error;
    if (reads(t, s, out, error)) {
      accepted++;
      UT_CHECK(std::string(view(write_values(t.b.program, *t.b.table, t.b.layout, out, t.graph))) == s);
    }
    else {
      UT_CHECK(error.code != ErrorCode::None && error.message.size() > 0);
    }
  }
  UT_CHECK(accepted > 100 && accepted < 5000);
}

/* ---- Limits ---- */

static void test_limit()
{
  ListBuilder full(lists().table.type(lists().stop)->list), over(lists().table.type(lists().stop)->list);
  for (int i = 0; i <= kMaxListEntries; i++) {
    const Record r = stop(i + 1, i);
    if (i < kMaxListEntries) {
      full.append(r.data());
    }
    over.append(r.data());
  }
  const ListPtr most = full.finish(), more = over.finish();
  UT_CHECK(most->size() == kMaxListEntries && most->fault() == ValueFault::Ok);
  UT_CHECK(more->size() == kMaxListEntries && more->fault() == ValueFault::TooLarge);

  ValuesText t = stop_text({});
  t.b.set("d1", 9000, list_value(lists().stop, most));
  Error error;
  UT_CHECK(check_values(t.b.program, *t.b.table, t.b.layout, t.b.values, error));
  const std::string s = std::string(view(write_values(t.b.program, *t.b.table, t.b.layout, t.b.values, t.graph)));
  RunValues out;
  UT_CHECK(reads(t, s, out, error));
  UT_CHECK(as_list(out.defs[0][0].object.get())->hash() == most->hash());
  std::string longer = replaced(s, "65536 id at", "65537 id at");
  longer.insert(longer.size() - 4, "  row 70000 1\n");
  UT_CHECK(refused(t, longer, ErrorCode::TooLarge, "65536 entries"));
  t.b.set("d1", 9000, list_value(lists().stop, more));
  UT_CHECK(!check_values(t.b.program, *t.b.table, t.b.layout, t.b.values, error));
  UT_CHECK(says(error, ErrorCode::TooLarge, "d1/9000.items: a list can't have more than 65536 entries"));

  /* one from a link and a full parameter; without keys */
  Bench b = chain(lists().stop, {stop(70000, 1)}, 1, "echo");
  b.set("d1", 9000, list_value(lists().stop, most));
  UT_CHECK(b.fails(ErrorCode::OpFailed, "a list can't have more than 65536 entries"));
}

/* ---- What is refused ---- */

static bool list_refused(ListDef def, const char *part)
{
  OpTable t = lists().table;
  string why;
  const int types = t.type_count(), ops = t.op_count();
  const bool ok = t.add_list(std::move(def), why) == kNoType && t.type_count() == types && t.op_count() == ops &&
                  std::string(why.c_str()).find(part) != std::string::npos;
  if (!ok) {
    fprintf(stderr, "why: %s\n  wanted: %s\n", why.c_str(), part);
  }
  return ok;
}

static void test_refused_types()
{
  const ElementTable &e = element_table();
  for (const char *name : {"length", "active", "before"}) {
    UT_CHECK(list_refused(ListDef{"x", {{name, kInt, {}}}, ""}, "another meaning"));
  }
  UT_CHECK(list_refused(ListDef{"x", {{"a b", kInt, {}}}, ""}, "name of a field"));
  UT_CHECK(list_refused(ListDef{"x", {{"a", kInt, {}}, {"a", kFloat, {}}}, ""}, "twice"));
  UT_CHECK(list_refused(ListDef{"x", {}, ""}, "without fields"));
  UT_CHECK(list_refused(ListDef{"x", {{"a", lists().stop, {}}}, ""}, "PD-014"));
  UT_CHECK(list_refused(ListDef{"x", {{"a", e.ref, {}}}, ""}, "DEC-025"));
  for (TypeId type : {e.body, e.rows, kPair, kNoType}) {
    UT_CHECK(list_refused(ListDef{"x", {{"a", type, {}}}, ""}, "has a type or a default"));
  }
  UT_CHECK(list_refused(ListDef{"x", {{"a", kInt, number(1)}}, ""}, "has a type or a default"));
  UT_CHECK(list_refused(ListDef{"x", {{"a", kFloat, {}}}, "a"}, "a key is an int or a string"));
  UT_CHECK(list_refused(ListDef{"x", {{"a", kInt, {}}}, "b"}, "isn't a field"));
  UT_CHECK(list_refused(ListDef{"stop", {{"a", kInt, {}}}, ""}, "is a type already"));
  UT_CHECK(list_refused(ListDef{"body", {{"a", kInt, {}}}, ""}, "is a type already"));
  UT_CHECK(list_refused(ListDef{"t", {{"a", kInt, {}}}, ""}, "is an op already"));
  UT_CHECK(list_refused(ListDef{"1x", {{"a", kInt, {}}}, ""}, "isn't a type name"));

  OpTable t = lists().table;
  string why;
  TypeDef def;
  def.name = "x";
  def.kind = TypeKind::List;
  UT_CHECK(t.add_type(def, why) == kNoType);
  def.kind = TypeKind::Snapshot;
  def.row = "point";
  def.columns = 1;
  for (const char *name : {"list", "grid", "row"}) {
    def.name = name;
    UT_CHECK(t.add_type(def, why) == kNoType);
    UT_CHECK(std::string(why.c_str()).find("word of the values text") != std::string::npos);
  }
  UT_CHECK(t.add_feedback(lists().stop, why) < 0);
  UT_CHECK(std::string(why.c_str()).find("can't be fed back") != std::string::npos);

  const Value one = list_of(lists().stop, {stop(1, 1)}), twice = list_of(lists().stop, {stop(1, 1), stop(1, 2)});
  UT_CHECK(t.add_op(make_op("a", 1, {}, {}, {{"p", lists().stop, true, Value()}}), why) < 0); /* structural */
  UT_CHECK(t.add_op(make_op("a", 1, {}, {}, {{"p", lists().stop, false, twice}}), why) < 0);
  UT_CHECK(t.add_op(make_op("a", 1, {}, {}, {{"p", lists().part, false, one}}), why) < 0);
  UT_CHECK(t.add_op(make_op("a", 1, {InputDef{"i", lists().stop, true, one}}, {}, {}), why) < 0);
  UT_CHECK(t.add_op(make_op("a", 1, {}, {}, {{"p", lists().stop, false, one}}), why) >= 0);
}

/* ---- On links ---- */

/* A list goes into a group, gets an entry there, and comes out; the root's input can only be none. */
static const char *const kGroupText = R"(def d1 group
  in 1 stop "in"
  out 2 stop "out"
  node 10 stop.add
    before = in 1
    id = value
    at = value
  result 2 = 10 items
def d2 root
  in 5 stop "list"
  out 3 stop "out"
  out 4 points "points"
  out 6 stop "again"
  node 20 group d1
    1 = in 5
  node 21 group d1
    1 = 22 items
  node 22 stop.echo
    before = 20 2
  node 23 stop.points
    before = 21 2
  result 3 = 21 2
  result 4 = 23 out
  result 6 = 22 items
end
)";

static void test_groups()
{
  Bench b;
  b.table = &lists().table;
  std::string defs = kGroupText;
  defs.resize(defs.size() - 4); /* graph_text() adds the end */
  const std::string text = graph_text(defs);
  b.use(text);
  b.values.inputs[0] = Value();
  b.set("d2", 22, list_of(lists().stop, {stop(7, 7)}));
  b.run_ok();
  /* one entry of the group, one of the parameter, and the group's again: without keys */
  UT_CHECK(as_list(b.r.outputs[0].object())->hash() ==
           make_list(lists().stop, {stop(0, 0), stop(7, 7), stop(0, 0)})->hash());
  UT_CHECK(b.out(1).items.size() == 3 && !b.r.outputs[0].has_ids());
  /* the group is a level, and that is no part of a list's hash */
  UT_CHECK(b.r.outputs[2].hash() ==
           Datum(lists().table, list_of(lists().stop, {stop(0, 0), stop(7, 7)})).hash());

  Error error;
  b.values.inputs[0] = list_of(lists().stop, {});
  UT_CHECK(!check_values(b.program, *b.table, b.layout, b.values, error));
  UT_CHECK(says(error, ErrorCode::NoLiteral, "input 5 takes a list, so it can only be `none`"));
  b.values.inputs[0] = Value();
  const Hash128 graph = hash_graph_text(text);
  const std::string values = std::string(view(write_values(b.program, *b.table, b.layout, b.values, graph)));
  RunValues out;
  UT_CHECK(read_values(values, b.program, *b.table, b.layout, graph, Limits(), out, error));
  for (const char *wrong : {"input 5 0", "input 5 stop 0 id at", "input 5 \"\""}) {
    UT_CHECK(!read_values(replaced(values, "input 5 none", wrong), b.program, *b.table, b.layout, graph, Limits(), out,
                          error));
    UT_CHECK(says(error, ErrorCode::WrongType, "expected a literal of type stop"));
  }
  const Loaded literal = load(replaced(text, "1 = in 5", "1 = value"), *b.table);
  UT_CHECK(!literal.ok && says(literal.error, ErrorCode::NoLiteral, ""));
  const Loaded script = load(graph_text("def d1 script\n  in 1 stop \"a\"\n  out 2 float \"b\"\n  text \"b = 1;\"\n"
                                        "def d2 root\n  out 3 float \"b\"\n  node 5 group d1\n    1 = none\n"
                                        "  result 3 = 5 2\n"),
                             *b.table);
  UT_CHECK(!script.ok && says(script.error, ErrorCode::Script, "a script only has numbers"));
  const Loaded other = load(replaced(text, "in 5 stop", "in 5 part"), *b.table);
  UT_CHECK(!other.ok && says(other.error, ErrorCode::NoConversion, ""));
}

static void test_bad_outputs()
{
  Bench b;
  b.table = &lists().table;
  b.use(graph_text("def d1 root\n  out 1 stop \"out\"\n  node 5 bad\n  result 1 = 5 items\n"));
  b.run_ok();
  const struct {
    int mistake;
    ErrorCode code;
    const char *part;
  } cases[] = {{1, ErrorCode::OpFailed, "output items: the list has another type"},
               {2, ErrorCode::NotFinite, "output items: a number in the list isn't finite"},
               {3, ErrorCode::OpFailed, "output items: a list can't have more than 65536 entries"},
               {4, ErrorCode::OpFailed, "output items wasn't given"}};
  for (const auto &c : cases) {
    b.set("d1", 5, whole(c.mistake));
    UT_CHECK(b.fails(c.code, c.part));
  }
}

/* ---- Hashes, the empty list, and what is shared ---- */

static void test_values_and_hashes()
{
  const OpTable &t = lists().table;
  const Value list = list_of(lists().stop, {stop(1, 2), stop(0, 3)});
  UT_CHECK(as_list(list.object.get())->value(0, 1).f[0] == 2 && as_list(list.object.get())->value(0, 0).i == 1);
  /* null is the empty list */
  Value none;
  none.type = lists().stop;
  UT_CHECK(check_value(t, none, lists().stop) == ValueFault::Ok);
  UT_CHECK(Datum(t, none).hash() == Datum(t, list_of(lists().stop, {})).hash());
  UT_CHECK(!(Datum(t, none).hash() == Datum(t, list_of(lists().part, {})).hash()));
  UT_CHECK(check_value(t, list, lists().part) == ValueFault::WrongType);
  /* a parameter and a value on a link are one value */
  UT_CHECK(Datum(t, list).hash() == Datum(t, lists().stop, list.object, IdBook(), false).hash());

  std::set<Hash128> hashes;
  const std::vector<std::vector<Record>> different = {{},
                                                      {stop(0, 0)},
                                                      {stop(0, -0.0)},
                                                      {stop(1, 0)},
                                                      {stop(0, 1)},
                                                      {stop(0, 0), stop(0, 0)},
                                                      {stop(0, 1), stop(1, 0)},
                                                      {stop(1, 0), stop(0, 1)}};
  for (const std::vector<Record> &records : different) {
    hashes.insert(make_list(lists().stop, records)->hash());
  }
  UT_CHECK(hashes.size() == 8);
  /* the names of the fields count */
  OpTable other = element_table().table;
  string why;
  const TypeId renamed = other.add_list(ListDef{"stop", {{"id", kInt, {}}, {"to", kFloat, {}}}, "id"}, why);
  UT_CHECK(!(make_list(renamed, {stop(1, 2)}, other)->hash() == make_list(lists().stop, {stop(1, 2)})->hash()));
  /* an enum's item counts by name */
  const ListTable reversed = make_list_table(true);
  Record a = {number(0), whole(0), text_value("a"), flag(true), whole(4), number(0), number(0)};
  a[0].type = kVec2;
  a[1].type = lists().side;
  a[5].type = kVec3;
  a[6].type = kVec4;
  Record b = a;
  b[1].i = 1;
  UT_CHECK(make_list(lists().part, {a})->hash() == make_list(reversed.part, {b}, reversed.table)->hash());
  UT_CHECK(!(make_list(lists().part, {a})->hash() == make_list(lists().part, {b})->hash()));

  /* what doesn't fit is remembered, and is an error */
  for (const Record &wrong : {Record{number(1), number(1)}, Record{whole(1), number(INFINITY)}}) {
    const Value v = list_of(lists().stop, {stop(1, 1), wrong});
    const ValueFault fault = wrong[0].type == kInt ? ValueFault::NotFinite : ValueFault::WrongType;
    UT_CHECK(check_value(t, v, lists().stop) == fault);
  }
  b[1].i = 2; /* no such item */
  UT_CHECK(make_list(lists().part, {b})->fault() == ValueFault::WrongType);
}

static void test_shared_and_cached()
{
  const Value list = list_of(lists().stop, {stop(1, 2), stop(0, 3)});
  Bench b = chain(lists().stop, {}, 0, "echo");
  b.set("d1", 9000, list);
  b.run_ok();
  UT_CHECK(b.r.outputs[0].object() == list.object.get()); /* the parameter's cells weren't copied */
  UT_CHECK(b.runs("stop.echo") == 1);
  b.set("d1", 9000, list_of(lists().stop, {stop(1, 2), stop(0, 3)})); /* an equal one */
  b.run_ok();
  UT_CHECK(b.runs("stop.echo") == 0 && b.hits("stop.echo") == 1);
  b.set("d1", 9000, list_of(lists().stop, {stop(1, 2), stop(0, 4)}));
  b.run_ok();
  UT_CHECK(b.runs("stop.echo") == 1);

  string out = "x";
  UT_CHECK(!append_literal(out, lists().table, list) && view(out) == "x");
}

static void test_document_rows()
{
  Bench b;
  b.table = &lists().table;
  b.use(graph_text("def d1 root\n  out 1 points \"out\"\n  node 5 rows\n  result 1 = 5 out\n"));
  Value rows;
  rows.rows.append(SnapshotRow{document_id(1), {1}});
  rows.rows.append(SnapshotRow{document_id(2), {2}});
  b.set("d1", 5, rows);
  b.set("d1", 5, list_of(lists().stop, {stop(1, 2), stop(0, 3)}), Kind::Param, 1);
  b.run_ok();
  UT_CHECK(b.out(0).items.size() == 2 && b.out(0).items[0].id == document_id(1) && b.out(0).items[0].geo == 2);
  /* the snapshot's lines stay last, after the lists */
  const std::string s = std::string(view(write_values(b.program, *b.table, b.layout, b.values, Hash128())));
  UT_CHECK(s.find("\nlist d1/5.items") < s.find("\nrows d1/5.rows"));
  RunValues out;
  Error error;
  UT_CHECK(read_values(s, b.program, *b.table, b.layout, Hash128(), Limits(), out, error));
}

/* ---- State ---- */

static void test_state_text()
{
  for (const char *value : {"stop 0", "stop \"\"", "stop 1 id at", "stop none", "rows \"\"", "pair 1"}) {
    State state;
    Error error;
    const std::string text = std::string("ubertopo-state 1\nstate 5 ") + value + "\nend\n";
    UT_CHECK(!read_state(text, lists().table, Limits(), state, error));
    UT_CHECK(says(error, ErrorCode::WrongType, "a state can't hold a value of type"));
  }
}

/* ---- By hand ---- */

template <typename F> static double ms(const F &f)
{
  const auto start = std::chrono::steady_clock::now();
  f();
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

static void times()
{
  std::vector<Record> records;
  for (int i = 0; i < kMaxListEntries; i++) {
    records.push_back(stop(i + 1, i * 0.1));
  }
  ListPtr list;
  printf("make a list of 65536 stops: %.1f ms\n", ms([&] { list = make_list(lists().stop, records); }));
  ValuesText t = stop_text({});
  t.b.set("d1", 9000, list_value(lists().stop, list));
  std::string s;
  printf("write its text: %.1f ms\n", ms([&] {
           s = std::string(view(write_values(t.b.program, *t.b.table, t.b.layout, t.b.values, t.graph)));
         }));
  RunValues out;
  Error error;
  printf("read it (%zu bytes): %.1f ms\n", s.size(), ms([&] { UT_CHECK(reads(t, s, out, error)); }));
  Bench first = chain(lists().stop, {}, 0, "echo");
  first.set("d1", 9000, list_value(lists().stop, list));
  printf("run an op on it: %.1f ms, and again from the cache: ", ms([&] { first.run_ok(); }));
  printf("%.3f ms\n", ms([&] { first.run_ok(); }));
  for (size_t count : {100, 1000, 4000}) {
    Bench b = chain(lists().stop, {records.begin(), records.begin() + ptrdiff_t(count)}, count, "echo");
    printf("%zu stop.add in a row: %.1f ms\n", count, ms([&] { b.run_ok(); }));
  }
}

int main(int argc, char **argv)
{
  if (argc > 1 && strcmp(argv[1], "--times") == 0) {
    times();
    return ut_test_end();
  }
  test_same_from_parameter_and_links();
  test_keys_keep_ids();
  test_places_keep_ids();
  test_keys_and_places_differ();
  test_equal_keys();
  test_values_text();
  test_wrong_values_text();
  test_damaged_values_text();
  test_limit();
  test_refused_types();
  test_groups();
  test_bad_outputs();
  test_values_and_hashes();
  test_shared_and_cached();
  test_document_rows();
  test_state_text();
  return ut_test_end();
}
