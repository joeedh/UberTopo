/* proc/nodes: the value types `coll` and `column` (their hash, ids, renaming, saved form and size), and the hash of
 * what each op gives (docs/plans/2026-12-23-evaluator-core/collections.md).
 *
 *   test_proc_coll_types            the tests
 *   test_proc_coll_types --hashes   prints the hashes, for kHashes below
 *   test_proc_coll_types --measure  sizes, and times with 100,000 rows */

#include "support/proc_collections.h"

#include "ubertopo/proc/state.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

using Kind = ValueSlot::Kind;

std::string hex(Hash128 h)
{
  string out;
  append_hash(out, h); /* not hex(): check_shared_symbols */
  return out.c_str();
}

const TypeFns &fns_of(const char *type)
{
  const OpTable &t = collection_table();
  return t.type(t.find_type(type))->fns;
}
Hash128 hash_of(const char *type, const Object &v)
{
  Hasher128 h(ident::tag::TestOnly);
  fns_of(type).hash(v, h);
  return h.finish();
}
std::string bytes_of(const char *type, const Object &v)
{
  string out;
  fns_of(type).write(v, out);
  return std::string(out.c_str(), out.size());
}

PersistentId id(int i)
{
  return document_id(i);
}
Hash128 key(int i)
{
  return ident::derive(ident::tag::TestOnly, "draw key", i);
}

CellsPtr finished(CellsBuilder b)
{
  string why;
  CellsPtr cells = b.finish(why);
  UT_CHECK(cells && why.size() == 0);
  return cells;
}

/** Three rows and a column of each type. The refs are to a row, to no row, and to an id from elsewhere. */
Collection sample()
{
  Rows rows;
  for (int i = 0; i < 3; i++) {
    rows.add(id(i), key(i));
  }
  Collection out(std::move(rows));
  CellsBuilder flag(CellType::Bool, 3), whole(CellType::Int, 3), text(CellType::String, 3), ref(CellType::Ref, 3);
  const char *const texts[] = {"brick", "", "a \"b\"\n"};
  const PersistentId refs[] = {id(2), PersistentId(), id(50)};
  for (int i = 0; i < 3; i++) {
    flag.add_bool(i == 1);
    whole.add_int(int64_t(i - 1) << 62);
    text.add_text(texts[i]);
    ref.add_ref(refs[i]);
  }
  out.set("whole", finished(std::move(whole)));
  out.set("flag", finished(std::move(flag)));
  out.set("text", finished(std::move(text)));
  out.set("ref", finished(std::move(ref)));
  for (CellType type : {CellType::Vec4, CellType::Float, CellType::Vec2, CellType::Vec3}) {
    CellsBuilder b(type, 3);
    for (int i = 0; i < 3; i++) {
      const double v[4] = {i - 0.5, -0.0, 1e300, double(i)};
      b.add_vector(v);
    }
    out.set(cell_type_name(type), finished(std::move(b)));
  }
  CellsBuilder frames(CellType::Frame, 3);
  for (int i = 0; i < 3; i++) {
    Frame f;
    f.at[0] = i - 0.5;
    f.turn[1 + i] = -1.5;
    add_frame(frames, f);
  }
  out.set("frame", finished(std::move(frames)));
  return out;
}

ColumnValues sample_column(const char *name)
{
  const Collection c = sample();
  return ColumnValues(c.ids(), CellsPtr(c.find(name)));
}

/* ---- Hash, ids, renaming ---- */

void test_values()
{
  const Collection c = sample();
  UT_CHECK(is_text(names_text(c), "flag float frame ref text vec2 vec3 vec4 whole"));
  UT_CHECK(c.find("flag") && !c.find("fla") && !c.find("flags") && !c.find("") && !c.find("zebra"));

  /* the hash is over the order, the draw keys, the names, the types and the cells */
  std::set<Hash128> hashes = {hash_of(kCollType, c)};
  size_t expected = 1;
  const auto add = [&](const Collection &other) {
    hashes.insert(hash_of(kCollType, other));
    expected++;
  };
  add(c.some_rows({0, 2, 1}));
  add(c.some_rows({0, 1}));
  add(c.some_rows({}));
  Rows rows, moved;
  for (int i = 0; i < 3; i++) {
    rows.add(id(i), key(i + 1));
    moved.add(id(i + 1), key(i));
  }
  for (Rows *r : {&rows, &moved}) {
    Collection other(std::move(*r));
    for (const Collection::Column &column : c.columns()) {
      other.set(view(column.name), column.cells);
    }
    add(other);
  }
  Collection renamed = c, retyped = c, more = c;
  renamed.set("flag", CellsPtr(c.find("whole")));
  retyped.set("flag", CellsPtr(c.find("text")));
  more.set("more", CellsPtr(c.find("flag")));
  add(renamed);
  add(retyped);
  add(more);
  UT_CHECK(hashes.size() == expected);
  UT_CHECK(hash_of(kCollType, c.some_rows({0, 1, 2})) == hash_of(kCollType, c));

  /* strings that are divided in another way, and an int with the bits of a float */
  CellsBuilder one(CellType::String, 2), two(CellType::String, 2);
  one.add_text("ab");
  one.add_text("c");
  two.add_text("a");
  two.add_text("bc");
  UT_CHECK(finished(std::move(one))->hash() != finished(std::move(two))->hash());

  /* the ids of the rows, and those that the column of refs names, but not the draw keys */
  IdList ids;
  fns_of(kCollType).ids(c, ids);
  UT_CHECK(ids.elements.size() == 3 && ids.elements[2] == id(2));
  UT_CHECK(ids.mentions.size() == 2 && ids.mentions[0] == id(2) && ids.mentions[1] == id(50));

  /* renaming changes those and nothing else */
  IdMap map;
  for (int i : {0, 1, 2, 50}) {
    map.set(id(i), id(i + 100));
  }
  string why;
  const ObjectPtr other = fns_of(kCollType).rename(c, map, why);
  const Collection &r = static_cast<const Collection &>(*other);
  for (int i = 0; i < 3; i++) {
    UT_CHECK((*r.ids())[i] == id(i + 100) && (*r.draw_keys())[i] == key(i));
  }
  UT_CHECK((*r.find("ref")->refs())[0] == id(102) && (*r.find("ref")->refs())[1] == PersistentId() &&
           (*r.find("ref")->refs())[2] == id(150));
  for (const Collection::Column &column : c.columns()) {
    UT_CHECK(view(column.name) == "ref" || column.cells.get() == r.find(view(column.name)));
  }
  const ColumnValues refs = sample_column("ref");
  const ObjectPtr moved_refs = fns_of(kColumnType).rename(refs, map, why);
  UT_CHECK((*static_cast<const ColumnValues &>(*moved_refs).rows())[1] == id(101) &&
           (*static_cast<const ColumnValues &>(*moved_refs).cells().refs())[2] == id(150));
  UT_CHECK(hash_of(kColumnType, *moved_refs) != hash_of(kColumnType, refs));

  /* numbers that aren't finite */
  for (const double v : {HUGE_VAL, -HUGE_VAL, std::nan("")}) {
    CellsBuilder b(CellType::Vec2, 1);
    const double pair[2] = {0, v};
    b.add_vector(pair);
    UT_CHECK(!b.finish(why) && view(why) == "a number in a column isn't finite");
  }
}

/* ---- The saved form ---- */

/** Reads bytes that anyone may have written. What is accepted is written as the same bytes. */
bool reads(const char *type, const std::string &bytes, std::string *says = nullptr)
{
  string why;
  const ObjectPtr v = fns_of(type).read(std::string_view(bytes.data(), bytes.size()), why);
  UT_CHECK(bool(v) == (why.size() == 0));
  if (v) {
    UT_CHECK(bytes_of(type, *v) == bytes);
  }
  if (says) {
    *says = why.c_str();
  }
  return bool(v);
}

bool refused(const char *type, const std::string &bytes, const char *says)
{
  std::string why;
  return !reads(type, bytes, &why) && is_text(why, says);
}

std::string number_bytes(uint64_t v)
{
  return std::string(reinterpret_cast<const char *>(&v), 8);
}

void test_hostile_bytes(int changes)
{
  Random rng(77);
  struct Case {
    const char *type;
    std::string bytes;
  };
  std::vector<Case> cases = {{kCollType, bytes_of(kCollType, sample())}, {kCollType, bytes_of(kCollType, sample().some_rows({}))}};
  const Collection all = sample();
  for (const Collection::Column &c : all.columns()) {
    cases.push_back({kColumnType, bytes_of(kColumnType, sample_column(c.name.c_str()))});
  }
  for (const Case &c : cases) {
    string why;
    UT_CHECK(reads(c.type, c.bytes));
    const ObjectPtr again = fns_of(c.type).read(c.bytes, why);
    UT_CHECK(bytes_of(c.type, *again) == c.bytes);
    UT_CHECK(!reads(c.type, c.bytes + '\0'));
    for (size_t size = 0; size < c.bytes.size(); size++) {
      UT_CHECK(!reads(c.type, c.bytes.substr(0, size)));
    }
    for (size_t at = 0; at < c.bytes.size(); at++) {
      for (const int bit : {0, 6, 7}) {
        std::string other = c.bytes;
        other[at] = char(other[at] ^ (1 << bit));
        reads(c.type, other);
      }
    }
    for (int i = 0; i < changes; i++) {
      std::string other = c.bytes;
      for (int n = 1 + rng.below(4); n > 0; n--) {
        const size_t at = size_t(rng.below(int(other.size())));
        switch (rng.below(4)) {
        case 0:
          other[at] = char(rng.next());
          break;
        case 1:
          other.erase(at, size_t(1 + rng.below(16)));
          break;
        case 2:
          other.insert(at, other.substr(size_t(rng.below(int(other.size()))), size_t(rng.below(24))));
          break;
        default:
          other.replace(at, 8, number_bytes(rng.below(2) ? rng.next() : uint64_t(rng.below(9))));
        }
        if (other.empty()) {
          break;
        }
      }
      reads(c.type, other);
    }
  }
  string why;
  UT_CHECK(hash_of(kCollType, *fns_of(kCollType).read(cases[0].bytes, why)) == hash_of(kCollType, sample()));

  /* each thing that is wrong */
  const auto ids = [](std::initializer_list<int> which) {
    std::string out;
    for (int i : which) {
      const PersistentId one = i < 0 ? PersistentId() : id(i);
      out.append(reinterpret_cast<const char *>(&one), 16);
    }
    return out;
  };
  const auto name = [](const char *s) { return number_bytes(strlen(s)) + s; };
  const std::string head = number_bytes(1) + ids({1, 9});
  const std::string flags = std::string(1, char(CellType::Bool)) + '\1';
  UT_CHECK(reads(kCollType, head + number_bytes(0)));
  UT_CHECK(reads(kCollType, head + number_bytes(1) + name("a") + flags));
  UT_CHECK(reads(kCollType, head + number_bytes(1) + name("") + flags));
  UT_CHECK(refused(kCollType, "", "it has fewer bytes than its rows need"));
  UT_CHECK(refused(kCollType, number_bytes(2) + ids({1, 9}) + number_bytes(0), "it has fewer bytes than its rows need"));
  UT_CHECK(refused(kCollType, number_bytes(~uint64_t(0)) + ids({1, 9}), "it has fewer bytes than its rows need"));
  UT_CHECK(refused(kCollType, number_bytes(1) + ids({-1, 9}) + number_bytes(0), "a row has no id"));
  UT_CHECK(refused(kCollType, number_bytes(2) + ids({1, 1, 8, 9}) + number_bytes(0), "two rows have one id"));
  UT_CHECK(reads(kCollType, number_bytes(2) + ids({1, 2, 9, 9}) + number_bytes(0))); /* equal draw keys are no error */
  UT_CHECK(refused(kCollType, head + number_bytes(9) + name("a") + flags, "it has fewer bytes than its columns need"));
  UT_CHECK(refused(kCollType, head + number_bytes(1) + number_bytes(1) + "a", "a column has a type that isn't known"));
  UT_CHECK(refused(kCollType, head + number_bytes(1) + number_bytes(99) + "a" + flags, "the name of a column goes beyond the end"));
  for (const char *second : {"a", "A", ""}) {
    UT_CHECK(refused(kCollType, head + number_bytes(2) + name("a") + flags + name(second) + flags,
                     "the columns aren't sorted by name"));
  }
  UT_CHECK(refused(kCollType, head + number_bytes(0) + "x", "bytes are left over"));
  const std::string row = number_bytes(1) + ids({1});
  UT_CHECK(refused(kColumnType, row + '\x9' + "12345678", "a column has a type that isn't known"));
  UT_CHECK(refused(kColumnType, row + '\0' + '\2', "a bool is neither 0 nor 1"));
  UT_CHECK(refused(kColumnType, row + '\1' + "1234567", "a column has fewer bytes than its rows need"));
  UT_CHECK(refused(kColumnType, row + '\2' + number_bytes(0x7ff0000000000000), "a number in a column isn't finite"));
  UT_CHECK(refused(kColumnType, row + '\2' + number_bytes(0x7ff8000000000001), "a number in a column isn't finite"));
  const auto frame = [&](double x, double w, double qx) {
    std::string out = row + '\x8';
    for (const double v : {x, 0.0, 0.0, w, qx, 0.0, 0.0}) {
      out += number_bytes(std::bit_cast<uint64_t>(v));
    }
    return out;
  };
  UT_CHECK(reads(kColumnType, frame(-2, 1, -1.5)) && reads(kColumnType, frame(0, 0, 1)));
  UT_CHECK(refused(kColumnType, frame(0, 1, 0).substr(0, row.size() + 50), "a column has fewer bytes than its rows need"));
  const double wrong_frames[][3] = {{0, 0, 0}, {0, 2, 0}, {0, 0.5, 0.5}, {0, -1, 1}, {0, 0, -1}, {-0.0, 1, 0},
                                    {0, 1, -0.0}, {HUGE_VAL, 1, 0}, {0, HUGE_VAL, 0}, {0, 1, std::nan("")}};
  for (const auto &f : wrong_frames) {
    UT_CHECK(refused(kColumnType, frame(f[0], f[1], f[2]), "a frame isn't in its one form"));
  }
  UT_CHECK(refused(kColumnType, row + '\3' + number_bytes(3) + "ab", "a string goes beyond the end"));
  UT_CHECK(refused(kColumnType, number_bytes(2) + ids({3, 3}) + std::string(3, '\0'), "two rows have one id"));
  UT_CHECK(refused(kColumnType, number_bytes(1) + ids({-1}) + std::string(2, '\0'), "a row has no id"));
}

/* Both types in a state: as text and back, inside a group, so that their ids have levels. */
void test_state()
{
  const std::string graph = R"(def d1 group
  out 901 coll "items"
  out 902 column "numbers"
  node 1 cell.rows
    before = none
  node 2 attr.get
    param name "i"
    items = 1 items
  node 3 series.each
    parents = 1 items
    first = value
    counts = 2 values
  node 4 feedback.read.coll
    initial = 3 items
  node 5 feedback.write.coll
    pair = 4 pair
    value = 3 items
  node 6 feedback.read.column
    initial = 2 values
  node 7 feedback.write.column
    pair = 6 pair
    value = 2 values
  result 901 = 4 value
  result 902 = 6 value
def d2 root
  out 901 coll "items"
  out 902 column "numbers"
  node 10 group d1
  result 901 = 10 901
  result 902 = 10 902
)";
  CollBench b(graph);
  b.set("d1", 1, cell_list({{1, 2, 0, 0.5, 0, "a \"b\""}, {2, 3}}));
  b.run_ok();
  const string saved = write_state(*b.table, b.state);
  const Hash128 before = b.r.outputs[0].hash(), numbers = b.r.outputs[1].hash();
  State state;
  Error error;
  UT_CHECK(b.state.entries.size() == 2 && read_state(view(saved), *b.table, b.limits, state, error));
  UT_CHECK(hash_state(state) == hash_state(b.state) && write_state(*b.table, state) == saved);

  /* the next run has the old value first */
  b.set("d1", 1, cell_list({{1, 1}}));
  b.state = state;
  b.cache.clear();
  b.run_ok();
  UT_CHECK(b.r.dropped.size() == 0 && b.r.outputs[0].hash() == before && b.r.outputs[1].hash() == numbers);
  b.run_ok();
  UT_CHECK(b.coll(0).size() == 1 && is_text(cells_text(b.column(1).cells()), "int 1"));

  /* a text that someone changed */
  Random rng(5);
  const std::string whole(saved.c_str(), saved.size());
  for (int i = 0; i < 300; i++) {
    std::string other = whole;
    for (int n = 1 + rng.below(3); n > 0; n--) {
      const size_t at = size_t(rng.below(int(other.size())));
      rng.below(3) ? void(other[at] = "0123456789abcdef\\x\"\n "[rng.below(21)]) : void(other.erase(at, 1 + rng.below(9)));
    }
    State read;
    if (read_state(other, *b.table, b.limits, read, error)) {
      UT_CHECK(view(write_state(*b.table, read)) == other);
    }
  }
}

/* ---- What each op gives ---- */

/** A graph with each op of plan 3; attr.remove, column.has_ref and the ops on frames came later. The outputs are those of the nodes, from the first to the last. */
const char *const kEveryOp = R"(def d1 group
  in 801 float "size"
  out 901 coll "cell.rows"
  out 902 coll "series"
  out 903 coll "series.each"
  out 904 coll "attr.join"
  out 905 column "column.math int"
  out 906 column "column.math float"
  out 907 column "column.math number"
  out 908 column "column.floor"
  out 909 column "column.vec3"
  out 910 column "column.compare"
  out 911 column "column.is"
  out 912 coll "attr.set"
  out 913 coll "filter match"
  out 914 coll "filter rest"
  out 915 column "random.pick"
  out 916 column "attr.get"
  out 917 vec2 "vec.make2"
  out 918 vec3 "vec.make3"
  out 919 float "vec.split3 x"
  out 920 float "vec.split3 y"
  out 921 float "vec.split3 z"
  out 922 choice "choice.add"
  out 923 float "math.sub"
  out 924 float "math.div"
  node 1 cell.rows
    before = none
  node 2 attr.get
    param name "j"
    items = 1 items
  node 3 series
    first = value
    count = value
  node 4 series.each
    parents = 1 items
    first = value
    counts = 2 values
  node 5 attr.join
    param by "parent"
    param prefix "cell_"
    items = 4 items
    from = 1 items
  node 6 attr.get
    param name "cell_i"
    items = 5 items
  node 7 attr.get
    param name "number"
    items = 5 items
  node 8 attr.get
    param name "cell_f"
    items = 5 items
  node 9 attr.get
    param name "cell_s"
    items = 5 items
  node 10 column.math
    param op mul
    a = 6 values
    b = 7 values
    number = value
  node 11 column.math
    param op div
    a = 6 values
    b = 8 values
    number = value
  node 12 column.math
    param op sub
    a = 11 values
    b = none
    number = in 801
  node 13 column.floor
    a = 12 values
  node 14 column.vec3
    x = 12 values
    y = 13 values
    z = 7 values
  node 15 column.compare
    param op greater
    a = 12 values
    b = 13 values
    number = value
  node 16 column.is
    a = 9 values
    text = value
  node 17 attr.set
    param name "at"
    items = 5 items
    values = 14 values
  node 18 filter
    items = 17 items
    flags = 16 flags
  node 19 random.pick
    param name "kind"
    items = 17 items
    seed = value
    before = none
  node 20 vec.make2
    x = in 801
    y = value
  node 21 vec.make3
    x = in 801
    y = value
    z = value
  node 22 vec.split3
    value = 21 value
  node 23 choice.add
    before = none
    item = value
    weight = value
  node 24 math.sub
    a = in 801
    b = value
  node 25 math.div
    a = in 801
    b = value
  result 901 = 1 items
  result 902 = 3 items
  result 903 = 4 items
  result 904 = 5 items
  result 905 = 10 values
  result 906 = 11 values
  result 907 = 12 values
  result 908 = 13 values
  result 909 = 14 values
  result 910 = 15 flags
  result 911 = 16 flags
  result 912 = 17 items
  result 913 = 18 match
  result 914 = 18 rest
  result 915 = 19 values
  result 916 = 9 values
  result 917 = 20 value
  result 918 = 21 value
  result 919 = 22 x
  result 920 = 22 y
  result 921 = 22 z
  result 922 = 23 items
  result 923 = 24 value
  result 924 = 25 value
)";

/* The same on every machine and compiler. A change of one is a change of what graphs give, or of how their values are
 * hashed or saved. The last two are the bytes in which a state saves outputs 912 and 915. */
const char *const kHashes[] = {
    "3a76c677a3fe14d1b3df2616e33b745a",
    "8b2b281309688f9007b3dc5461c78c86",
    "a6a6c3dc5779cb87ecc04e73c56de583",
    "92bfa300407e5a03cfad8d84a454e8a8",
    "6c1a376096b73d1c2080793035b036d7",
    "8210353c6e6701d96eae94618f1ea022",
    "10b2a38e338927a578fec599f81f7ef2",
    "dd6463dc5350b9b99fb7e2629b844d8e",
    "5d488e0423790dfad498a9c650511319",
    "6fc692cf95b48e0baa73bf89afb95b83",
    "ce6052ffa82e6f03c33c781d08ab8512",
    "c211294ec06d2a7f7ebbef07ede6f122",
    "a7df768449bdfb610e2069fd5e59bad5",
    "5ea619b740dda2f4eb3ee7d6dfe073ba",
    "5687cc203970384581c5124b4d32f04c",
    "2f04bf5f077a04a46d5f42987e3f591f",
    "2b3c381f7fa859baaf48a9143e260f0a",
    "bc0229ef1b4ec4eeeed4aa1b1ee18334",
    "de248f2a3d35351a1de203debb82ee64",
    "02c613af7fa0659b918d48383a7d6115",
    "616ceaa9e22919541e68f9412f799ce3",
    "af00fe5bca88046ad97cd687e10f232d",
    "2acc08754bb3ec710523ad9357b16326",
    "045b3fe298b7617ae9a3eafd5f4ab161",
    "ab130bfd5d0756005ac97674a12cc523",
    "f2031716b6587d1273e285526f075933",
};

CollBench every_op()
{
  const std::string defs = kEveryOp;
  std::string text = defs + "def d2 root\n";
  std::string results;
  for (size_t at = 0; (at = defs.find("\n  out ", at)) != std::string::npos; at++) {
    const std::string id = defs.substr(at + 7, 3);
    text += defs.substr(at + 1, defs.find('\n', at + 1) - at);
    results += "  result " + id + " = 30 " + id + "\n";
  }
  CollBench b(text + "  node 30 group d1\n    801 = value\n" + results);
  b.set("d2", 30, number(0.7), Kind::Input, 801);
  b.set("d1", 1, cell_list({{11, 17, 3, 0.3, 1.1, "brick", true, 1}, {5, -4, 0, -2, 1e-3, "glass"}, {8, -9, 4, 7.7, 0, "stone", false, 2},
                            {2, 1 << 20, 2, 1e-5, 3, "brick", true, 1}}));
  b.set("d1", 3, whole(-2), Kind::Input, 0);
  b.set("d1", 3, whole(5), Kind::Input, 1);
  b.set("d1", 4, whole(1), Kind::Input, 1);
  Value brick;
  brick.s = "brick";
  b.set("d1", 16, brick, Kind::Input, 1);
  b.set("d1", 19, whole(2026), Kind::Input, 1);
  b.set("d1", 19, choice_list({{"window", 2.5}, {"door", 0.1}, {"niche", 1}}), Kind::Param, 1);
  b.set("d1", 20, number(-0.0), Kind::Input, 1);
  b.set("d1", 21, number(1.0 / 3), Kind::Input, 1);
  b.set("d1", 21, number(-5e-324), Kind::Input, 2);
  Value niche;
  niche.s = "niche";
  b.set("d1", 23, niche, Kind::Input, 1);
  b.set("d1", 23, number(0.1), Kind::Input, 2);
  b.set("d1", 24, number(0.1), Kind::Input, 1);
  b.set("d1", 25, number(3), Kind::Input, 1);
  b.options.tier = RunTier::Strict; /* all are exact */
  return b;
}

std::vector<std::string> hashes_of(const CollBench &b)
{
  std::vector<std::string> out;
  for (const Datum &v : b.r.outputs) {
    out.push_back(hex(v.hash()));
  }
  for (int i : {11, 14}) {
    const std::string bytes = bytes_of(i == 11 ? kCollType : kColumnType, *b.r.outputs[i].object());
    out.push_back(hex(ident::derive(ident::tag::TestOnly, std::string_view(bytes))));
  }
  return out;
}

void test_hashes()
{
  CollBench b = every_op();
  b.run_ok();
  const std::vector<std::string> first = hashes_of(b);
  const int64_t runs = b.r.stats.op_runs;
  /* each op of the stage is in the graph */
  for (const char *op : {"vec.make2", "vec.make3", "vec.split3", "cell.rows", "series", "series.each", "attr.get", "attr.set",
                         "attr.join", "column.math", "column.floor", "column.vec3", "column.compare", "column.is", "filter",
                         "random.pick", "choice.add", "math.sub", "math.div"}) {
    UT_CHECK(b.runs(op) > 0);
  }
  UT_CHECK(b.coll(3).size() == 9);
  UT_CHECK(first.size() == std::size(kHashes));
  for (size_t i = 0; i < first.size() && i < std::size(kHashes); i++) {
    UT_CHECK(is_text(first[i], kHashes[i]));
  }

  /* pure: with an empty cache every op runs again and gives the same */
  b.cache.clear();
  b.run_ok();
  UT_CHECK(b.r.stats.op_runs == runs && b.r.stats.cache_hits == 0 && hashes_of(b) == first);
  /* and with one entry less only that op, whose result is what the others have already */
  const Vector<Hash128> keys = b.cache.keys();
  int alone = 0;
  for (const Hash128 &key : keys) {
    UT_CHECK(b.cache.remove(key));
    b.run_ok();
    alone += b.r.stats.op_runs == 1;
    UT_CHECK(b.r.stats.op_runs <= 1 && hashes_of(b) == first);
  }
  UT_CHECK(alone == runs);
  b.run_ok();
  UT_CHECK(b.r.stats.op_runs == 0 && hashes_of(b) == first);
}

/* ---- Sizes ---- */

struct Size {
  int64_t estimate, real;
  bool good() const
  {
    return estimate >= real * 3 / 4 && estimate <= real * 5 / 4;
  }
};

/** Of a value that shares nothing. */
Size size_of(const char *type, const Object &v)
{
  const std::string bytes = bytes_of(type, v);
  string why;
  const int64_t before = int64_t(litestl::alloc::getMemorySize());
  const ObjectPtr alone = fns_of(type).read(bytes, why);
  const int64_t real = int64_t(litestl::alloc::getMemorySize()) - before;
  return Size{fns_of(type).bytes(*alone), real};
}

/** What an op gave, with its spare room. Everything else that held a part of it goes first. */
Size size_of_output(CollBench &b, int output)
{
  const TypeFns &fns = b.table->type(b.r.outputs[output].type())->fns;
  ObjectPtr v = b.r.outputs[output].shared_object();
  b.r = RunResult();
  b.state = State();
  b.cache.clear();
  const int64_t estimate = fns.bytes(*v), before = int64_t(litestl::alloc::getMemorySize());
  v = ObjectPtr();
  return Size{estimate, before - int64_t(litestl::alloc::getMemorySize())};
}

bool good_size(const char *what, const Size &s)
{
  if (!s.good()) {
    fprintf(stderr, "%s: %lld bytes by estimate, really %lld\n", what, (long long)s.estimate, (long long)s.real);
  }
  return s.good();
}

/** 100,000 rows of `cell.rows` are more than a list has, so they come from `series.each` and a join. */
const char *const kMany = R"(def d1 root
  out 901 coll "joined"
  out 902 column "names"
  out 903 coll "match"
  out 904 column "picks"
  out 905 coll "series"
  node 1 cell.rows
    before = none
  node 2 attr.get
    param name "i"
    items = 1 items
  node 3 series.each
    parents = 1 items
    first = value
    counts = 2 values
  node 4 attr.join
    param by "parent"
    param prefix "cell_"
    items = 3 items
    from = 1 items
  node 5 attr.get
    param name "cell_s"
    items = 4 items
  node 6 attr.get
    param name "cell_b"
    items = 4 items
  node 7 filter
    items = 4 items
    flags = 6 values
  node 8 random.pick
    param name "kind"
    items = 4 items
    seed = value
    before = none
  node 9 series
    first = value
    count = value
  result 901 = 4 items
  result 902 = 5 values
  result 903 = 7 match
  result 904 = 8 values
  result 905 = 9 items
)";

CollBench many(int rows)
{
  CollBench b(kMany);
  std::vector<Cell> cells;
  for (int i = 0; i < 10; i++) {
    cells.push_back({i, rows / 10, 0, double(i), 1, i % 2 ? "a name that is longer than most of them are" : "short", i % 3 == 0});
  }
  b.set("d1", 1, cell_list(cells));
  b.set("d1", 8, choice_list({{"a", 1}, {"b", 1}}), Kind::Param, 1);
  b.set("d1", 9, whole(rows), Kind::Input, 1);
  b.run_ok();
  return b;
}

void check_sizes(bool print)
{
  const auto check = [&](const std::string &what, const Size &s) {
    UT_CHECK(good_size(what.c_str(), s));
    if (print) {
      printf("  %-52s %10.4f MB by estimate, %10.4f really: %.3f\n", what.c_str(), double(s.estimate) * 1e-6,
             double(s.real) * 1e-6, double(s.estimate) / double(s.real));
    }
  };
  check("coll, 3 rows, a column of each type", size_of(kCollType, sample()));
  check("coll, no rows, a column of each type", size_of(kCollType, sample().some_rows({})));
  check("coll, no columns", size_of(kCollType, Collection(Rows())));
  const Collection all = sample();
  for (const Collection::Column &c : all.columns()) {
    check("column of " + std::string(c.name.c_str()) + ", 3 rows", size_of(kColumnType, sample_column(c.name.c_str())));
  }
  if (print) {
    /* Values that share columns: each counts them, but they are there once. So a cache of such values is counted too high. */
    CollBench b = many(5000);
    b.r = RunResult();
    b.state = State();
    const int64_t counted = b.cache.bytes(), before = int64_t(litestl::alloc::getMemorySize());
    b.cache.clear();
    const int64_t real = before - int64_t(litestl::alloc::getMemorySize());
    printf("  %-52s %10.4f MB by estimate, %10.4f really: %.3f\n", "a cache with 5 values of 5000 rows", double(counted) * 1e-6,
           double(real) * 1e-6, double(counted) / double(real));
  }
  const char *const names[] = {"joined coll", "column of strings", "filtered coll", "picks", "series"};
  for (int rows : {20, 5000}) {
    for (int i = 0; i < 5; i++) {
      CollBench b = many(rows);
      check(std::string(names[i]) + " of " + std::to_string(rows) + " rows", size_of_output(b, i));
    }
  }
}

/* ---- Times ---- */

/** One op's function without the runner around it. */
template <int kIndex> struct Timed {
  static inline OpFn fn = nullptr;
  static inline double ms = 0;
};
template <int kIndex> void timed(OpCall &c)
{
  const auto start = std::chrono::steady_clock::now();
  Timed<kIndex>::fn(c);
  Timed<kIndex>::ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

/** Adds the op `timed.NAME`, which has an input more: another number there makes it run again. */
template <int kIndex> void add_timed(OpTable &t, const char *name)
{
  OpDef op = *t.op(t.find_op(name));
  Timed<kIndex>::fn = op.fn;
  op.name = string("timed.") + name;
  op.inputs.append(input("again", kInt));
  op.fn = timed<kIndex>;
  string why;
  UT_CHECK(t.add_op(std::move(op), why) >= 0);
}

/* 1: the rows; 2 and 3: a column of each type that is needed; 4 and 5: those in reverse; 6: the rows in reverse;
 * 7: the rows, with refs to themselves; 11: as many rows, each with one of 100 parents */
const char *const kTimed = R"(def d1 root
  out 901 TYPE "out"
  node 1 series
    first = value
    count = value
  node 2 attr.get
    param name "number"
    items = 1 items
  node 3 column.compare
    param op less
    a = 2 values
    b = none
    number = value
  node 4 x.turn
    items = 2 values
  node 5 x.turn
    items = 3 flags
  node 6 x.reverse
    items = 1 items
  node 7 x.self
    items = 1 items
  node 8 cell.rows
    before = none
  node 9 attr.get
    param name "i"
    items = 8 items
  node 10 series.each
    parents = 8 items
    first = value
    counts = 9 values
  node 12 NODE
    again = value
  result 901 = 12 OUTPUT
)";

template <int kIndex>
void print_time(const OpTable &table, const char *what, const char *type, const std::string &node, const char *output)
{
  constexpr int kRows = 100000, kRuns = 15;
  CollBench b;
  b.table = &table;
  b.use(graph_text(replaced(replaced(replaced(kTimed, "TYPE", type), "NODE", node), "OUTPUT", output)));
  b.set("d1", 1, whole(kRows), Kind::Input, 1);
  b.set("d1", 3, number(kRows / 2), Kind::Input, 2);
  b.set("d1", 8, cell_list([] {
          std::vector<Cell> cells;
          for (int i = 0; i < 100; i++) {
            cells.push_back({i, kRows / 100, 0, 0, 0, "brick"});
          }
          return cells;
        }()));
  const std::string op = node.substr(0, node.find('\n'));
  if (op == "timed.random.pick") {
    b.set("d1", 12, choice_list({{"window", 3}, {"door", 1}, {"niche", 0.5}}), Kind::Param, 1);
  }
  const int again = int(table.op(table.find_op(op))->inputs.size()) - 1;
  std::vector<double> alone, all;
  for (int i = 0; i <= kRuns; i++) {
    b.set("d1", 12, whole(i), Kind::Input, again);
    const auto start = std::chrono::steady_clock::now();
    b.run_ok();
    if (i > 0) { /* the first one makes the inputs too */
      all.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
      alone.push_back(Timed<kIndex>::ms);
      UT_CHECK(b.r.stats.op_runs == 1);
    }
  }
  std::sort(alone.begin(), alone.end());
  std::sort(all.begin(), all.end());
  printf("  %-20s %-36s %8.2f ms in the op, %8.2f ms the run\n", op.c_str() + 6, what, alone[kRuns / 2], all[kRuns / 2]);
}

void print_times()
{
  OpTable table = collection_table();
  add_timed<0>(table, "attr.join");
  add_timed<1>(table, "filter");
  add_timed<2>(table, "column.math");
  add_timed<3>(table, "random.pick");
  const std::string join = "timed.attr.join\n    param by \"self\"\n    param prefix \"p_\"\n    items = 7 items\n    from = ";
  print_time<0>(table, "equal ids, 1 column", "coll", join + "1 items", "items");
  print_time<0>(table, "ids in another order, 1 column", "coll", join + "6 items", "items");
  print_time<0>(table, "100 parents, 11 columns", "coll",
                "timed.attr.join\n    param by \"parent\"\n    param prefix \"p_\"\n    items = 10 items\n    from = 8 items",
                "items");
  const std::string filter = "timed.filter\n    items = 1 items\n    flags = ";
  print_time<1>(table, "equal ids, half of the rows", "coll", filter + "3 flags", "match");
  print_time<1>(table, "ids in another order", "coll", filter + "5 items", "match");
  const std::string math = "timed.column.math\n    param op mul\n    a = 2 values\n    b = ";
  print_time<2>(table, "with a number", "column", math + "none\n    number = value", "values");
  print_time<2>(table, "equal ids", "column", math + "2 values\n    number = value", "values");
  print_time<2>(table, "ids in another order", "column", math + "4 items\n    number = value", "values");
  print_time<3>(table, "(it matches no rows)", "column",
                "timed.random.pick\n    param name \"kind\"\n    items = 1 items\n    seed = value\n    before = none", "values");
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--hashes")) {
    CollBench b = every_op();
    b.run_ok();
    for (const std::string &h : hashes_of(b)) {
      printf("    \"%s\",\n", h.c_str());
    }
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--measure")) {
    check_sizes(true);
    print_times();
    return ut_test_end();
  }
  test_values();
  test_hostile_bytes(300);
  test_state();
  test_hashes();
  check_sizes(false);
  return ut_test_end();
}
