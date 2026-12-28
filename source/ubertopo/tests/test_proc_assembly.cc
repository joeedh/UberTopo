/* read_assembly(), the reader for hosts (docs/plans/2026-12-24-placement-record/record.md, "The reader for hosts"): the
 * list of the instances, and the reports about parts that no longer stand on their connectors.
 *
 *   test_proc_assembly            the tests
 *   test_proc_assembly --measure  times with 100,000 rows */

#include "support/proc_op_times.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

DefMaker root_def()
{
  return DefMaker(placement_table(), "d1");
}

/** @p items with another column @p name. */
Collection with_column(const Collection &items, const char *name, CellsPtr cells)
{
  Collection out = items;
  out.set(name, std::move(cells));
  return out;
}
/** @p items, whose row @p row (-1: every row) has the frame that @p change gives for the old one. */
template <typename F> Collection with_frames(const Collection &items, int row, const F &change)
{
  CellsBuilder frames(CellType::Frame, items.size());
  for (int i = 0; i < items.size(); i++) {
    const Frame old = placements_of(items).frame(i);
    add_frame(frames, row < 0 || row == i ? change(old) : old);
  }
  string why;
  CellsPtr cells = frames.finish(why);
  UT_CHECK(cells);
  return with_column(items, "frame", std::move(cells));
}
/** @p items with one column of refs. */
Collection with_refs(const Collection &items, const char *name, const std::vector<PersistentId> &refs)
{
  CellsBuilder b(CellType::Ref, items.size());
  for (const PersistentId &id : refs) {
    b.add_ref(id);
  }
  string why;
  return with_column(items, name, b.finish(why));
}

/** What the tests change: a line whose parts are attached, and signs that were only placed on the seats. */
struct Line {
  Collection poles, arms, insulators, signs;
};
Line make_line(const std::vector<Station> &stations = kLine)
{
  DefMaker d = root_def();
  const Assembly a = add_mated_assembly(d, add_stations(d, stations));
  for (const std::string &items :
       {a.poles, a.arms, a.insulators, add_instances(d, a.seats, add_part(d, 5, kArmConnectors))}) {
    d.out("coll", items);
  }
  PlaceBench b({&d});
  b.run_ok();
  return Line{b.coll(0), b.coll(1), b.coll(2), b.coll(3)};
}

/* ---- The list ---- */

void test_list()
{
  const Line line = make_line();
  const std::vector<AssemblyTable> tables = tables_of({&line.arms, &line.poles, &line.signs});
  AssemblyList list;
  string why("something old");
  UT_CHECK(read_assembly(tables, list, why) && why.size() == 0 && list.reports.size() == 0);
  UT_CHECK(list.instances.size() == 12);
  for (int i = 0; i < int(list.instances.size()); i++) {
    const AssemblyInstance &one = list.instances[i];
    const Placements items = placements_of(*tables[size_t(i / 4)].items);
    const int row = i % 4;
    UT_CHECK(one.table == i / 4 && one.row == row && one.id == items.id(row));
    UT_CHECK(one.prototype == &items.prototype(row) && one.mirrored == (row == 1));
    UT_CHECK(is_text(frame_text(one.frame), frame_text(items.frame(row)).c_str()));
    double a[3], b[3];
    const double point[3] = {1, 2, 3};
    one.matrix().point(point, a);
    items.matrix(row).point(point, b);
    UT_CHECK(is_near(a, b, 0));
    /* only the arms are attached; a sign isn't, though it stands on a pole */
    UT_CHECK(one.parent_at == (one.table == 0 ? 4 + row : -1));
    UT_CHECK(one.parent == (one.table == 0 ? placements_of(line.poles).id(row) : PersistentId()));
  }

  /* nothing, and tables without rows */
  UT_CHECK(read_assembly({}, list, why) && list.instances.size() == 0 && list.reports.size() == 0);
  const Collection empty = line.arms.some_rows({});
  UT_CHECK(is_text(reports_text({&empty, &line.poles}), ""));
}

void test_list_errors()
{
  const Line line = make_line();
  AssemblyList list;
  string why;
  UT_CHECK(read_assembly(tables_of({&line.poles}), list, why) && list.instances.size() == 4);

  /* one id in two tables */
  const Collection last = line.poles.some_rows({3});
  UT_CHECK(!read_assembly(tables_of({&line.arms, &line.poles, &last}), list, why));
  UT_CHECK(list.instances.size() == 0 && list.reports.size() == 0);
  string id;
  append_hash(id, placements_of(last).id(0));
  UT_CHECK(is_text(why.c_str(), (std::string("the id ") + id.c_str() + " is there twice, in row 3 of \"t1\" and in row "
                                                                       "0 of \"t2\"; it can name only one instance")
                                    .c_str()));
  /* a table given twice */
  UT_CHECK(!read_assembly(tables_of({&line.arms, &line.poles, &line.arms}), list, why));
  UT_CHECK(std::string(why.c_str()).find("in row 0 of \"t0\" and in row 0 of \"t2\"") != std::string::npos);

  /* tables that no op would take either */
  Collection bad = line.arms;
  bad.remove("prototype");
  UT_CHECK(is_text(reports_text({&line.poles, &bad}).substr(0, 37), "error: t1 has no column \"prototype\"; "));
  bad = line.arms;
  bad.remove("mate_offset");
  UT_CHECK(reports_text({&line.poles, &bad}).find("without \"mate_offset\"") != std::string::npos);
  bad = with_column(line.arms, "mate_value", CellsPtr(line.arms.find("mate_offset")));
  UT_CHECK(reports_text({&bad}).find("a name that is reserved") != std::string::npos);
}

/* ---- Parts that were left behind ---- */

/** The table in record.md, "Moving". */
void test_moving()
{
  DefMaker d = root_def();
  const std::string stations = add_stations(d, kLine);
  const Assembly a = add_mated_assembly(d, stations);
  const std::string arm = add_part(d, 2, kArmConnectors), insulator = add_part(d, 3, kInsulatorConnectors);
  const std::string heights =
      d.add("column.math", {{"a", get_column(d, a.poles, "key")}, {"number", number(0.5)}, {"op", "mul"}});
  const std::string raised = d.add("place.offset", {{"items", a.poles}, {"heights", heights}});
  const std::string by = d.add("frame.make", {{"at", vector_value(3, 2, 1)}, {"x", vector_value(1, 2, 3)}});
  const std::string free_arms = add_instances(d, a.seats, arm);
  const std::string free_ends = add_filter(d, add_connectors(d, free_arms), kConnectorKindColumn, "insulator");
  const std::vector<std::string> outputs = {
      a.poles,
      a.arms,
      a.insulators,
      raised,
      /* 4: attached to the raised poles */
      add_mate(d, add_instances(d, add_connectors(d, raised, "seat"), arm), raised, "base"),
      /* 5: turned poles */
      d.add("place.turn", {{"items", a.poles}, {"by", by}}),
      /* 6: signs that were only placed */
      free_arms,
      /* 7 and 8: insulators on the arms as they were before the arms' own mate, which has an offset */
      add_mate(d, free_arms, a.poles, "base", {{"offset", number(1)}}),
      add_mate(d, add_instances(d, free_ends, insulator), free_arms, "foot"),
      /* 9 to 11: all moved */
      add_move(d, a.poles, by),
      add_move(d, a.arms, by),
      add_move(d, a.insulators, by),
  };
  for (const std::string &items : outputs) {
    d.out("coll", items);
  }
  PlaceBench b({&d});
  b.run_ok();
  const auto says = [&](std::vector<int> tables, const char *want) {
    std::vector<const Collection *> items;
    for (const int i : tables) {
      items.push_back(&b.coll(i));
    }
    return is_text(reports_text(items), want);
  };
  UT_CHECK(says({0, 1, 2}, ""));
  UT_CHECK(says({3, 4}, ""));
  UT_CHECK(says({3, 1, 2}, "1 apart: 0 1 2 3"));
  UT_CHECK(says({5, 1, 2}, "1 apart: 0 1 2 3"));
  UT_CHECK(says({0, 6}, "") && says({3, 6}, "1 placed, apart: 0 1 2 3"));
  UT_CHECK(says({0, 7, 8}, "2 apart: 0 1 2 3 4 5 6 7"));
  /* all three moved alike, and each two of them */
  UT_CHECK(says({9, 10, 11}, ""));
  UT_CHECK(says({9, 10, 2}, "2 apart: 0 1 2 3 4 5 6 7"));
  UT_CHECK(says({9, 1, 11}, "1 apart: 0 1 2 3\n2 apart: 0 1 2 3 4 5 6 7"));
  UT_CHECK(says({0, 10, 11}, "1 apart: 0 1 2 3"));

  /* parents that aren't shown: the parts are listed, and only those that are attached are reported */
  UT_CHECK(says({1, 2}, "0 no parent: 0 1 2 3") && says({6}, ""));
  AssemblyList list;
  string why;
  UT_CHECK(read_assembly(tables_of({&b.coll(1)}), list, why) && list.instances.size() == 4);
  UT_CHECK(list.instances[0].parent == placements_of(b.coll(0)).id(0) && list.instances[0].parent_at == -1);
}

/** The table in record.md, "Parts that were moved on purpose": three poles with a lamp on each. */
void test_lamps()
{
  DefMaker d = root_def();
  std::vector<Station> stations(kLine.begin(), kLine.begin() + 3);
  stations[1].gap = 1.5;
  const std::string poles = add_instances(d, add_stations(d, stations), add_part(d, 1, kPoleConnectors));
  const std::string lamps = add_instances(d, add_connectors(d, poles, "top"), add_part(d, 2, {}));
  const auto turned = [&](const Value &x, const Value &z) {
    return d.add("place.turn", {{"items", lamps}, {"by", d.add("frame.make", {{"x", x}, {"z", z}})}});
  };
  const std::string height =
      d.add("column.math", {{"a", get_column(d, lamps, "key")}, {"number", number(0)}, {"op", "mul"}});
  const std::string some =
      d.add("column.math", {{"a", height}, {"number", number(0.2)}, {"op", "add"}});
  const std::string lifted = d.add("place.offset", {{"items", lamps}, {"heights", some}});
  const std::vector<std::string> outputs = {
      poles,
      lamps,
      turned(vector_value(1, 2, 0), vector_value(0, 0, 1)), /* about z */
      d.add("place.offset", {{"items", poles}, {"heights", get_column(d, poles, "gap")}}),
      turned(vector_value(1, 0, 0), vector_value(0, 0.5, 0.8660254)), /* by 30 degrees */
      lifted,
      d.add("attr.remove", {{"items", lifted}, {"names", name_list({"connector_of", "connector"})}}),
  };
  for (const std::string &items : outputs) {
    d.out("coll", items);
  }
  PlaceBench b({&d});
  b.run_ok();
  const struct {
    int poles, lamps;
    const char *want;
  } cases[] = {{0, 1, ""},
               {0, 2, ""},
               {3, 1, "1 placed, apart: 1"},
               {0, 4, "1 placed, apart: 0 1 2"},
               {0, 5, "1 placed, apart: 0 1 2"},
               {0, 6, ""}};
  for (const auto &c : cases) {
    UT_CHECK(is_text(reports_text({&b.coll(c.poles), &b.coll(c.lamps)}), c.want));
  }
}

/** A sign with text on a mirrored pole stands right, though its flag differs. */
void test_not_mirrored()
{
  DefMaker d = root_def();
  const std::string poles = add_instances(d, add_stations(d, kSkew), add_part(d, 1, kPoleConnectors));
  d.out("coll", poles);
  d.out("coll", d.add("place.at", {{"frames", add_connectors(d, poles, "seat")},
                                   {"prototype", add_part(d, 2, kArmConnectors)},
                                   {"mirror", flag_value(false)}}));
  PlaceBench b({&d});
  b.run_ok();
  UT_CHECK(!placements_of(b.coll(1)).is_mirrored(1));
  UT_CHECK(is_text(reports_text({&b.coll(0), &b.coll(1)}), ""));
}

/** Someone replaced the prototypes after the parts were attached. */
void test_missing_connector()
{
  const Line line = make_line();
  CellsBuilder others(CellType::Prototype, 4);
  const Placements poles = placements_of(line.poles);
  const ObjectPtr bare = test_prototype(placement_table(), 1);
  for (int row = 0; row < 4; row++) {
    others.add_prototype(row == 2 ? bare : poles.prototypes->prototypes()[poles.prototypes->place(row)]);
  }
  string why;
  const CellsPtr some_bare = others.finish(why);
  const Collection changed = with_column(line.poles, "prototype", some_bare);
  UT_CHECK(is_text(reports_text({&changed, &line.arms, &line.signs}), "1 no connector: 2\n2 placed, no connector: 2"));
  /* the part itself lost it */
  const Collection arms = with_column(line.arms, "prototype", CellsPtr(line.poles.find("prototype")));
  UT_CHECK(is_text(reports_text({&line.poles, &arms}), "1 no connector: 0 1 2 3"));
}

/* ---- How far apart ---- */

void test_tolerance()
{
  const Line line = make_line();
  /* attached and placed parts */
  for (const Collection *items : {&line.arms, &line.signs}) {
    const bool attached = items == &line.arms;
    const std::string apart = attached ? "1 apart: 2" : "1 placed, apart: 2";
    const auto check = [&](bool reported, const auto &change) {
      const Collection moved = with_frames(*items, 2, change);
      UT_CHECK(is_text(reports_text({&line.poles, &moved}), reported ? apart.c_str() : ""));
    };
    for (const double sign : {1.0, -1.0}) {
      for (int c = 0; c < 3; c++) {
        const auto shift = [&](double by) {
          return [=](Frame f) {
            f.at[c] += sign * by;
            return f;
          };
        };
        check(true, shift(0x1p-13));
        check(false, shift(0x1p-15));
        check(false, shift(0x1p-14)); /* the limit itself */
      }
      /* a small turn about an axis of the part: the directions differ by about `by` */
      for (const int axis : {1, 2, 3}) {
        const auto turn = [&](double by) {
          return [=](const Frame &f) {
            Frame small;
            small.turn[axis] = sign * by / 2;
            return compose(f, small);
          };
        };
        /* about z only an attached part has to stand still */
        check(attached || axis != 3, turn(0x1p-19));
        check(false, turn(0x1p-21));
      }
    }
    check(attached, [](const Frame &f) {
      Frame half; /* half a turn about z */
      half.turn[0] = 0;
      half.turn[3] = 1;
      return compose(f, half);
    });
  }
}

/** A thousand moves of all tables by up to 10 km each, as place.move does them. */
void test_many_moves()
{
  Line line = make_line(kSkew);
  Line half = line;
  uint32_t state = 1;
  const auto random = [&] {
    state = state * 1664525u + 1013904223u;
    return double(state >> 8) * 0x1p-23 - 1; /* from -1 to 1 */
  };
  for (int i = 0; i < 1000; i++) {
    double at[3], x[3], z[3];
    for (int c = 0; c < 3; c++) {
      at[c] = 1e4 * random();
      x[c] = random();
      z[c] = random();
    }
    Frame by;
    if (frame_from_directions(at, x, z, by) != DirectionFault::None) {
      continue;
    }
    const bool mirror = i % 3 == 0;
    for (Collection *items : {&line.poles, &line.arms, &line.insulators, &line.signs}) {
      *items = with_frames(*items, -1, [&](const Frame &f) { return compose(by, mirror ? mirror_image(f) : f); });
      if (mirror) {
        CellsBuilder flags(CellType::Bool, items->size());
        for (int row = 0; row < items->size(); row++) {
          flags.add_bool(!placements_of(*items).is_mirrored(row));
        }
        string why;
        items->set("mirrored", flags.finish(why));
      }
    }
    if (i == 0) {
      half = line;
    }
  }
  UT_CHECK(is_text(reports_text({&line.poles, &line.arms, &line.insulators, &line.signs}), ""));
  UT_CHECK(is_text(reports_text({&line.poles, &half.arms, &line.insulators, &half.signs}),
                   "1 apart: 0 1\n2 apart: 0 1 2 3\n3 placed, apart: 0 1"));
}

/* ---- The reports ---- */

void test_report_count()
{
  std::vector<Station> stations;
  for (int i = 0; i < 1000; i++) {
    stations.push_back({i + 1, {i * 10.0, 0, 0}, {1, 0, 0}, {0, 0, 1}, i % 5 == 0});
  }
  Line line = make_line(stations);
  const auto up = [](Frame f) {
    f.at[2] += 2;
    return f;
  };
  const Collection raised = with_frames(line.poles, -1, up);
  AssemblyList list;
  string why;
  UT_CHECK(read_assembly(tables_of({&raised, &line.signs}), list, why) && list.reports.size() == 1);
  const AssemblyReport &report = list.reports[0];
  UT_CHECK(report.table == 1 && report.fault == AssemblyFault::PlacedApart && report.rows.size() == 1000);
  UT_CHECK(report.rows[0] == 0 && report.rows[999] == 999 && list.instances.size() == 2000);
  string first;
  append_row(first, *line.signs.ids(), 0);
  std::string want = "t1: placed on a connector, but no longer there; if that is meant, take out the columns "
                     "\"connector_of\" and \"connector\" with attr.remove: 1000 rows, the first is ";
  UT_CHECK(is_text(report.text.c_str(), (want + first.c_str()).c_str()));

  /* two reasons in one table, and a text about a single row */
  Vector<int, 1> rows;
  for (int row = 0; row < 999; row++) {
    rows.append(row);
  }
  const Collection fewer = raised.some_rows(rows);
  UT_CHECK(read_assembly(tables_of({&fewer, &line.arms}), list, why) && list.reports.size() == 2);
  UT_CHECK(list.reports[0].fault == AssemblyFault::ParentMissing && list.reports[0].rows.size() == 1);
  UT_CHECK(list.reports[1].fault == AssemblyFault::ConnectorsApart && list.reports[1].rows.size() == 999);
  string last;
  append_row(last, *line.arms.ids(), 999);
  want = "t1: attached to an instance that isn't in any of the tables: ";
  UT_CHECK(is_text(list.reports[0].text.c_str(), (want + last.c_str()).c_str()));
}

/** Whatever attr.set can write: null, the row itself, loops through two tables, rows that aren't there, names that no
 * connector has, and positions whose sums are too large. */
void test_strange_refs()
{
  const Line line = make_line();
  const Placements poles = placements_of(line.poles), arms = placements_of(line.arms);
  const PersistentId null, self = arms.id(1), other = arms.id(3), pole = poles.id(0), gone = document_id(9);
  Collection items = with_refs(line.arms, "attached_to", {null, self, other, gone});
  UT_CHECK(is_text(reports_text({&line.poles, &items}), "1 no parent: 3\n1 no connector: 1 2"));
  items = with_refs(items, "attached_to", {null, null, null, null});
  UT_CHECK(is_text(reports_text({&items}), ""));
  /* with a name that both have, a part can be apart from itself */
  items = with_refs(items, "attached_to", {self, self, other, pole});
  items.set("attached_connector", CellsPtr(items.find("mate_connector")));
  UT_CHECK(is_text(reports_text({&line.poles, &items}), "1 no connector: 3\n1 apart: 0 1 2"));

  /* the poles are attached to the arms, and the arms to the poles */
  Collection loop = line.poles;
  for (const char *name : {"attached_connector", "mate_connector", "mate_offset"}) {
    loop.set(name, CellsPtr(line.arms.find(name)));
  }
  loop = with_refs(loop, "attached_to", {arms.id(0), arms.id(1), arms.id(2), arms.id(3)});
  UT_CHECK(is_text(reports_text({&loop, &line.arms}), "0 no connector: 0 1 2 3"));

  /* signs: null, the sign itself, another one, and one that isn't there */
  const Placements signs = placements_of(line.signs);
  Collection placed = with_refs(line.signs, "connector_of", {null, signs.id(1), signs.id(3), gone});
  UT_CHECK(is_text(reports_text({&line.poles, &placed}), "1 placed, no connector: 1 2"));
  placed.set("connector", CellsPtr(line.arms.find("mate_connector")));
  UT_CHECK(is_text(reports_text({&line.poles, &placed}), "1 placed, apart: 1 2"));

  /* no comparison with a number that isn't finite passes */
  const auto far = [](Frame f) {
    f.at[0] = f.at[1] = f.at[2] = 1.7e308;
    return f;
  };
  const Collection far_poles = with_frames(line.poles, -1, far), far_arms = with_frames(line.arms, -1, far);
  CellsBuilder gaps(CellType::Float, 4);
  for (int row = 0; row < 4; row++) {
    gaps.add_float(1.7e308);
  }
  string why;
  const Collection wide = with_column(far_arms, "mate_offset", gaps.finish(why));
  UT_CHECK(is_text(reports_text({&far_poles, &wide}), "1 apart: 0 1 2 3"));
  UT_CHECK(is_text(reports_text({&line.poles, &far_arms}), "1 apart: 0 1 2 3"));
}

/* ---- Times ---- */

void print_times()
{
  constexpr int kPoles = 50'000, kRuns = 15;
  DefMaker d = root_def();
  const std::string poles = add_instances(d, add_many_frames(d, kPoles), add_part(d, 1, kPoleConnectors));
  const std::string signs = add_instances(d, add_connectors(d, poles, "seat"), add_part(d, 2, kArmConnectors));
  d.out("coll", poles);
  d.out("coll", signs);
  d.out("coll", add_mate(d, signs, poles, "base"));
  PlaceBench b({&d});
  b.run_ok();
  const Collection raised = with_frames(b.coll(0), -1, [](Frame f) {
    f.at[2] += 1;
    return f;
  });
  const struct {
    const char *what;
    const Collection *poles, *parts;
    size_t reports;
  } cases[] = {{"placed", &b.coll(0), &b.coll(1), 0},
               {"attached", &b.coll(0), &b.coll(2), 0},
               {"attached, all reported", &raised, &b.coll(2), 1}};
  for (const auto &c : cases) {
    std::vector<double> times;
    for (int i = 0; i < kRuns; i++) {
      AssemblyList list;
      string why;
      const auto start = OpTimer::Clock::now();
      UT_CHECK(read_assembly(tables_of({c.poles, c.parts}), list, why));
      times.push_back(OpTimer::ms_since(start));
      UT_CHECK(list.instances.size() == 2 * kPoles && list.reports.size() == c.reports);
    }
    printf("  read_assembly, 50,000 poles and as many parts, %-24s %8.2f ms\n", c.what, OpTimer::median(times));
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--measure")) {
    print_times();
    return ut_test_end();
  }
  test_list();
  test_list_errors();
  test_moving();
  test_lamps();
  test_not_mirrored();
  test_missing_connector();
  test_tolerance();
  test_many_moves();
  test_report_count();
  test_strange_refs();
  return ut_test_end();
}
