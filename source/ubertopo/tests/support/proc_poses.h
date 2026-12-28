#pragma once

/* For the tests of assembly.place: a table with its op, lists of poses, masts whose cameras pan and tilt, an op that
 * changes a table by hand, and a comparison of copies with an assembly that was made in another way. */

#include "proc_joints.h"
#include "row_bench.h"

#include "ubertopo/proc/nodes/columns/column_choice.h"

#include <cstring>
#include <functional>

namespace ubertopo::test {

/** What the op `test.change` does to a copy of its items, by its input `what`. The other collection is null if
 * there is none. Ids may only come from the two. */
using TableChange = std::function<void(Collection &, const Collection *)>;
inline std::vector<TableChange> &table_changes()
{
  static std::vector<TableChange> all;
  return all;
}

/** Adds the ops `test.change`, and `test.table`, which gives one table of an assembly. */
inline void add_pose_test_ops(OpTable &t)
{
  const TypeId coll = t.find_type(kCollType);
  OpDef change = make_op("test.change", 1, {input("items", coll), input("other", coll, true), input("what", kInt)},
                         {{"items", coll}});
  change.fn = [](OpCall &call) {
    Collection out = call.object<Collection>(0);
    table_changes()[size_t(call.input(2).value().i)](out, call.given(1) ? &call.object<Collection>(1) : nullptr);
    call.give(0, make_object(std::move(out)));
  };
  change.tier = OpTier::Exact;
  OpDef one =
      make_op("test.table", 1, {input("parts", t.find_type(kAssemblyType)), input("at", kInt)}, {{"items", coll}});
  one.fn = [](OpCall &call) { call.give(0, call.object<AssemblyTables>(0).tables()[call.input(1).value().i].items); };
  one.tier = OpTier::Exact;
  string why;
  UT_CHECK(t.add_op(change, why) >= 0 && t.add_op(one, why) >= 0);
}
/** row_table() with `select`, the ops on assemblies, feedback for assemblies, and the ops of the tests. */
inline const OpTable &pose_table()
{
  static const OpTable table = [] {
    OpTable t = row_table();
    string why;
    UT_CHECK(add_select(t, why) && add_assembly_ops(t, why) && add_assembly_place(t, why));
    UT_CHECK(t.add_feedback(t.find_type(kAssemblyType), why) >= 0);
    add_pose_test_ops(t);
    return t;
  }();
  return table;
}

/** @p items after @p change, which also gets the rows of @p other. */
inline std::string add_change(DefMaker &d, const std::string &items, TableChange change, const std::string &other = "")
{
  table_changes().push_back(std::move(change));
  std::map<std::string, From> given = {{"items", items}, {"what", whole(int64_t(table_changes().size()) - 1)}};
  if (!other.empty()) {
    given.emplace("other", other);
  }
  return d.add("test.change", given);
}

struct PoseBench : RowBench {
  PoseBench() { table = &pose_table(); }
  /** The last definition is the root. */
  explicit PoseBench(const std::vector<const DefMaker *> &defs) : PoseBench() { use_defs(*this, defs); }
  const AssemblyTables &tables(int output) const
  {
    UT_CHECK(r.outputs[output].type() == table->find_type(kAssemblyType));
    return static_cast<const AssemblyTables &>(*r.outputs[output].object());
  }
};

/** What read_assembly() says about the tables, by table and fault, or its error. */
inline std::string reports_text(const AssemblyTables &tables)
{
  AssemblyList list;
  string why;
  const Vector<AssemblyTable, 1> views = tables.views();
  if (!read_assembly({views.data(), views.size()}, list, why)) {
    return std::string("error: ") + why.c_str();
  }
  std::string out;
  for (const AssemblyReport &r : list.reports) {
    out += (out.empty() ? "" : "\n") + std::string(r.text.c_str());
  }
  return out;
}

/* ---- Pieces of a graph ---- */

/** An entry of the list `pose`. */
struct PoseEntry {
  const char *joint, *column = "";
  double times = 1, plus = 0;
};
inline Value pose_list(const std::vector<PoseEntry> &poses, const OpTable &t = pose_table())
{
  const TypeId type = t.find_type(kPoseType);
  ListBuilder b(t.type(type)->list);
  for (const PoseEntry &p : poses) {
    const Value v[4] = {text_value(p.joint), text_value(p.column), number(p.times), number(p.plus)};
    b.append(v);
  }
  return list_value(type, b.finish());
}
using TextNumbers = std::vector<std::pair<std::string, double>>;
/** A number for each row of @p items by the text in the column @p by. A text without a number gets 0. */
inline std::string add_numbers(DefMaker &d, const std::string &items, const TextNumbers &numbers,
                               const char *by = "key", const OpTable &t = pose_table())
{
  const TypeId type = t.find_type(kTextNumberType);
  ListBuilder b(t.type(type)->list);
  for (const auto &n : numbers) {
    const Value v[2] = {text_value(n.first.c_str()), number(n.second)};
    b.append(v);
  }
  return d.add("column.by_text", {{"keys", get_column(d, items, by)}, {"numbers", list_value(type, b.finish())}});
}
/** An assembly of tables, in this order. */
inline std::string add_tables(DefMaker &d, const std::vector<std::pair<const char *, std::string>> &tables)
{
  std::string out;
  for (const auto &t : tables) {
    std::map<std::string, From> given = {{"name", text_value(t.first)}, {"items", t.second}};
    if (!out.empty()) {
      given.emplace("before", out);
    }
    out = d.add("assembly.add", given);
  }
  return out;
}
inline std::string add_copies(DefMaker &d, const std::string &parts, const std::string &frames,
                              const std::vector<PoseEntry> &poses = {}, const OpTable &t = pose_table())
{
  return d.add("assembly.place", {{"parts", parts}, {"frames", frames}, {"poses", pose_list(poses, t)}});
}

/** A mast with an arm that pans and a camera that tilts. The lamp was only placed on the camera. */
struct Masts {
  std::string masts, arms, cameras, lamps;
};
inline const std::vector<ConnectorEntry> kMast = {{"base"}, {"head", "", {0, 0, 6}}};
inline const std::vector<ConnectorEntry> kMastArm = {{"base", "", {0, 0, 0}, {1, 0, 0}, {0, 0, -1}},
                                                     {"axle", "", {0.2, 0, 0.1}, {1, 0, 0}, {0, 1, 0}}};
inline const std::vector<ConnectorEntry> kCamera = {{"base", "", {0, 0, 0}, {1, 0, 0}, {0, -1, 0}},
                                                    {"lens", "", {0.3, 0, 0}}};
inline Masts add_masts(DefMaker &d, const std::string &at, double pan = 0, double tilt = 0,
                       const char *pan_name = "pan")
{
  Masts m;
  m.masts = add_instances(d, at, add_part(d, 1, kMast));
  m.arms = add_joint(d, add_instances(d, add_connectors(d, m.masts, "head"), add_part(d, 2, kMastArm)), m.masts, "base",
                     pan, {{"name", text_value(pan_name)}});
  m.cameras = add_joint(d, add_instances(d, add_connectors(d, m.arms, "axle"), add_part(d, 3, kCamera)), m.arms, "base",
                        tilt, {{"name", text_value("tilt")}, {"least", number(-30)}, {"most", number(60)}});
  m.lamps = add_instances(d, add_connectors(d, m.cameras, "lens"), add_part(d, 4, {}));
  return m;
}
/** All four tables. Each part comes before the one that it stands on. */
inline std::string add_mast_tables(DefMaker &d, const Masts &m)
{
  return add_tables(d, {{"lamps", m.lamps}, {"cameras", m.cameras}, {"arms", m.arms}, {"masts", m.masts}});
}
/** One place at the origin. */
inline std::string add_origin(DefMaker &d)
{
  return d.add("place.points", {{"points", place_list({{"o"}})}});
}
/** @p count places in a row, 5 m apart. Their keys are `m0`, `m1` ... */
inline std::string add_row(DefMaker &d, int count)
{
  std::vector<std::string> names;
  for (int i = 0; i < count; i++) {
    names.push_back("m" + std::to_string(i));
  }
  std::vector<Place> places;
  for (int i = 0; i < count; i++) {
    places.push_back({names[size_t(i)].c_str(), 5.0 * i, 0.25 * i});
  }
  return d.add("place.points", {{"points", place_list(places)}});
}

/* ---- Comparing ---- */

inline bool same_frame(const Frame &a, const Frame &b)
{
  return std::memcmp(&a, &b, sizeof(Frame)) == 0;
}

/** How far the rows of one table are from those of another. */
struct TableDifference {
  /** In metres, and in the components of the directions. */
  double at = 0, turn = 0;
  bool bits = true, keys = true, mirrored = true;
  /** All other columns but those of refs and prototypes. Two nodes give equal bodies other ids. */
  bool columns = true;
};
/** Compares the rows of @p got from @p first on with all rows of @p want. */
inline TableDifference compare_rows(const Collection &got, int first, const Collection &want)
{
  const Placements a = placements_of(got), b = placements_of(want);
  TableDifference d;
  for (int row = 0; row < want.size(); row++) {
    const Frame f = a.frame(first + row), g = b.frame(row);
    d.bits &= same_frame(f, g);
    const FrameMatrix m = matrix_of(f), n = matrix_of(g);
    for (int r = 0; r < 3; r++) {
      for (int c = 0; c < 4; c++) {
        double &most = c == 3 ? d.at : d.turn;
        most = std::max(most, std::fabs(m.m[r][c] - n.m[r][c]));
      }
    }
    d.keys &= (*got.draw_keys())[first + row] == (*want.draw_keys())[row];
    d.mirrored &= a.is_mirrored(first + row) == b.is_mirrored(row);
  }
  RowMap rows;
  for (int row = 0; row < want.size(); row++) {
    rows.at.append(first + row);
  }
  for (const Collection::Column &c : want.columns()) {
    const CellType type = c.cells->type();
    if (type == CellType::Ref || type == CellType::Prototype || type == CellType::Frame ||
        view(c.name) == kMirroredColumn) {
      continue;
    }
    const Collection::Column *other = nullptr;
    for (const Collection::Column &o : got.columns()) {
      other = view(o.name) == view(c.name) ? &o : other;
    }
    string why;
    d.columns &= other && take_rows(other->cells, rows, why)->hash() == c.cells->hash();
  }
  return d;
}

/** Where a ref leads: `2:14` is row 14 of the third table, `-` is null, and anything else is an id outside. */
class RefNames {
public:
  explicit RefNames(const AssemblyTables &tables)
  {
    for (int t = 0; t < tables.size(); t++) {
      for (int row = 0; row < tables.items(t).size(); row++) {
        places_[(*tables.items(t).ids())[row]] = {t, row};
      }
    }
  }
  /** Every row of each table @p t is counted from @p copy times the size that sizes[t] has. */
  std::string of(PersistentId id, int copy = 0, const std::vector<int> &sizes = {}) const
  {
    const auto at = places_.find(id);
    if (id == ident::kNoId || at == places_.end()) {
      string out;
      append_hash(out, id);
      return id == ident::kNoId ? "-" : out.c_str();
    }
    const auto [table, row] = at->second;
    return std::to_string(table) + ":" + std::to_string(row - (sizes.empty() ? 0 : copy * sizes[size_t(table)]));
  }

private:
  std::map<PersistentId, std::pair<int, int>> places_;
};
/** Whether every column of refs in the copy @p copy of @p got leads to the same rows as in @p want, which has one copy.
 * Refs to rows outside have to be the same ids. */
inline bool same_refs(const AssemblyTables &got, int copy, const AssemblyTables &want)
{
  const RefNames of_got(got), of_want(want);
  std::vector<int> sizes;
  for (int t = 0; t < want.size(); t++) {
    sizes.push_back(want.items(t).size());
  }
  bool same = got.size() == want.size();
  for (int t = 0; same && t < want.size(); t++) {
    for (const Collection::Column &c : want.items(t).columns()) {
      if (c.cells->type() != CellType::Ref) {
        continue;
      }
      const Cells *other = got.items(t).find(view(c.name));
      for (int row = 0; other && row < sizes[size_t(t)]; row++) {
        const std::string a = of_got.of((*other->refs())[copy * sizes[size_t(t)] + row], copy, sizes);
        const std::string b = of_want.of((*c.cells->refs())[row]);
        if (a != b) {
          fprintf(stderr, "%s of row %d in table %d: %s, wanted %s\n", c.name.c_str(), row, t, a.c_str(), b.c_str());
          same = false;
        }
      }
      same &= other != nullptr;
    }
  }
  return same;
}

} // namespace ubertopo::test
