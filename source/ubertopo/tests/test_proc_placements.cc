/* Placements in the evaluator (docs/plans/2026-12-24-placement-record/record.md): the check of the agreed columns,
 * place.set, place.at, place.connectors and place.move, refs that follow, ids and draw keys.
 *
 *   test_proc_placements            the tests
 *   test_proc_placements --measure  times with 100,000 rows */

#include "support/proc_placements.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

const OpTable &table()
{
  return placement_table();
}
DefMaker root_def(const char *label = "d1")
{
  return DefMaker(table(), label);
}

/* ---- The check of the columns ---- */

constexpr CellType kTypes[] = {CellType::Bool, CellType::Int,  CellType::Float, CellType::String, CellType::Vec2,
                               CellType::Vec3, CellType::Vec4, CellType::Ref,   CellType::Frame,  CellType::Prototype};

/** One cell of @p type. */
CellsPtr cell_of(CellType type)
{
  CellsBuilder b(type, 1);
  const double zeros[4] = {};
  switch (type) {
  case CellType::Bool:
    b.add_bool(true);
    break;
  case CellType::Int:
    b.add_int(1);
    break;
  case CellType::String:
    b.add_text("text");
    break;
  case CellType::Ref:
    b.add_ref(document_id(7));
    break;
  case CellType::Frame:
    add_frame(b, Frame());
    break;
  case CellType::Prototype:
    b.add_prototype(test_prototype(table(), 1));
    break;
  default:
    b.add_vector(zeros);
  }
  string why;
  return b.finish(why);
}

struct Agreed {
  const char *name;
  CellType type;
};
const std::vector<Agreed> kBasic = {{"frame", CellType::Frame},
                                    {"prototype", CellType::Prototype},
                                    {"mirrored", CellType::Bool},
                                    {"connector_kind", CellType::String}};
const std::vector<Agreed> kPlaced = {{"connector_of", CellType::Ref}, {"connector", CellType::String}};
const std::vector<Agreed> kAttached = {{"attached_to", CellType::Ref},
                                       {"attached_connector", CellType::String},
                                       {"mate_connector", CellType::String},
                                       {"mate_offset", CellType::Float}};

Collection one_row(std::initializer_list<const std::vector<Agreed> *> groups)
{
  Rows rows;
  rows.add(document_id(1), {});
  Collection out(std::move(rows));
  for (const auto *group : groups) {
    for (const Agreed &a : *group) {
      out.set(a.name, cell_of(a.type));
    }
  }
  return out;
}

/** What the check says about @p items, or an empty text. */
std::string fault(const Collection &items, PlacementRows rows = PlacementRows::Instances)
{
  Placements out;
  string why("something old");
  const bool ok = read_placements(items, "items", rows, out, why);
  UT_CHECK(ok == bool(out) && ok == (why.size() == 0));
  return why.c_str();
}
bool starts(const std::string &text, const std::string &with)
{
  return is_text(text.substr(0, with.size()), with.c_str());
}

void test_check_types()
{
  for (const auto *group : {&kPlaced, &kAttached}) {
    const Collection items = one_row({&kBasic, group});
    UT_CHECK(fault(items) == "");
    const Placements p = placements_of(items);
    UT_CHECK(p.is_mirrored(0) && p.id(0) == document_id(1) && p.connector_kind);
    UT_CHECK((p.connector_of && p.connector) == (group == &kPlaced));
    UT_CHECK((p.attached_to && p.attached_connector && p.mate_connector && p.mate_offset) == (group == &kAttached));
    for (const auto *columns : {&kBasic, group}) {
      for (const Agreed &a : *columns) {
        for (const CellType type : kTypes) {
          Collection wrong = items;
          wrong.set(a.name, cell_of(type));
          const std::string says = std::string("items has the column \"") + a.name + "\" with values of the type " +
                                   cell_type_name(type) + ", not " + cell_type_name(a.type) + "; it has \"";
          UT_CHECK(type == a.type ? fault(wrong) == "" : starts(fault(wrong), says));
        }
      }
    }
  }
  const Collection both = one_row({&kBasic, &kPlaced, &kAttached});
  UT_CHECK(starts(fault(both), "items has the columns \"connector_of\" and \"attached_to\", which would both name"));
}

void test_check_missing()
{
  Collection items = one_row({&kBasic});
  items.remove("connector_kind");
  items.remove("mirrored");
  UT_CHECK(fault(items) == "" && !placements_of(items).is_mirrored(0));
  items.remove("prototype");
  UT_CHECK(fault(items, PlacementRows::FramesOnly) == "");
  UT_CHECK(is_text(fault(items), "items has no column \"prototype\"; it has \"frame\"; place.at makes it, and "
                                 "column.lookup finds such values by name"));
  items.remove("frame");
  UT_CHECK(is_text(fault(items, PlacementRows::FramesOnly),
                   "items has no column \"frame\", as it has none; column.frame makes such values"));

  /* all parts of the groups that aren't whole */
  for (const auto *group : {&kPlaced, &kAttached}) {
    const int all = 1 << group->size();
    for (int there = 0; there < all; there++) {
      Collection part = one_row({&kBasic, group});
      std::string first, missing;
      for (int i = 0; i < int(group->size()); i++) {
        const std::string name = std::string("\"") + (*group)[size_t(i)].name + "\"";
        if (there >> i & 1) {
          first = first.empty() ? name : first;
          continue;
        }
        missing += (missing.empty() ? "" : ", ") + name;
        part.remove((*group)[size_t(i)].name);
      }
      const bool whole = there == 0 || there == all - 1;
      const std::string got = fault(part);
      UT_CHECK(whole ? got == "" : starts(got, "items has the column " + first + " without " + missing + "; it has "));
      const char *maker = group == &kPlaced ? "; place.connectors makes it" : "; place.mate makes it";
      UT_CHECK(whole || got.find(maker) != std::string::npos);
    }
  }
}

void test_check_reserved()
{
  for (const char *name : {"scale", "mate", "mate_", "mate_value", "mate_connectors", "mate_min"}) {
    Collection items = one_row({&kBasic, &kAttached});
    items.set(name, cell_of(CellType::Int));
    UT_CHECK(starts(fault(items), std::string("items has the column \"") + name + "\", a name that is reserved"));
  }
  Collection items = one_row({&kBasic, &kAttached});
  for (const char *name : {"scales", "mated", "Mate", "to_scale", "parent", "number"}) {
    items.set(name, cell_of(CellType::Int));
  }
  UT_CHECK(fault(items) == "");
}

/** The matrix of a mirrored row, and the frame of a connector. */
void test_matrix()
{
  Collection items = one_row({&kBasic});
  Frame f;
  const double at[3] = {1, 2, 3}, x[3] = {0, 1, 0}, z[3] = {0, 0, 1};
  UT_CHECK(frame_from_directions(at, x, z, f) == DirectionFault::None);
  CellsBuilder b(CellType::Frame, 1);
  add_frame(b, f);
  string why;
  items.set("frame", b.finish(why));
  Connector c;
  c.frame.at[1] = 4;
  const double point[3] = {0, 4, 0};
  double got[3];
  /* left of y is -x, and a mirrored row has it on the right */
  placements_of(items).matrix(0).point(point, got);
  UT_CHECK(got[0] == 5 && got[1] == 2 && got[2] == 3);
  UT_CHECK(is_text(frame_text(placements_of(items).connector_frame(0, c)), "5,2,3 x 0,1,0 z 0,0,1"));
  items.remove("mirrored");
  placements_of(items).matrix(0).point(point, got);
  UT_CHECK(got[0] == -3 && got[1] == 2 && got[2] == 3);
  UT_CHECK(is_text(frame_text(placements_of(items).connector_frame(0, c)), "-3,2,3 x 0,1,0 z 0,0,1"));
}

/** Each op that reads placements asks for the check. */
void test_ops_check()
{
  const struct {
    const char *op, *input;
  } ops[] = {{"place.at", "frames"}, {"place.connectors", "items"}, {"place.move", "items"}};
  for (const auto &op : ops) {
    for (const char *name : {"scale", "frame", "connector", "attached_to"}) {
      DefMaker d = root_def();
      const std::string poles = add_instances(d, add_stations(d, kLine), add_part(d, 1, kPoleConnectors));
      std::map<std::string, From> given = {{op.input, copy_column(d, poles, "part", name)}};
      if (!strcmp(op.op, "place.move")) {
        given.emplace("by", d.add("frame.make", {}));
      }
      d.out("coll", d.add(op.op, given));
      PlaceBench b({&d});
      const std::string says = std::string(op.op) + ": " + op.input + " has the column \"" + name + "\"";
      UT_CHECK(b.fails(ErrorCode::OpFailed, says.c_str()));
    }
  }
}

/* ---- place.set ---- */

void test_set()
{
  DefMaker d = root_def();
  const std::string part = add_part(d, 1, kPoleConnectors);
  const std::string frame =
      d.add("frame.make", {{"at", vector_value(1, 2, 3)}, {"x", vector_value(0, 2, 0)}, {"z", vector_value(0, 0, 1)}});
  const auto add = [&](bool mirrored, int key) {
    d.out("coll", d.add("place.set", {{"prototype", part}, {"frame", frame}, {"mirrored", flag_value(mirrored)},
                                      {"key", whole(key)}}));
  };
  add(true, 5);
  add(false, 5);
  add(false, 6);
  PlaceBench b({&d});
  b.run_ok();
  UT_CHECK(is_text(names_text(b.coll(0)), "frame mirrored prototype"));
  UT_CHECK(is_text(frames_text(b.placements(0)), "1,2,3 x 0,1,0 z 0,0,1 mirrored"));
  UT_CHECK(is_text(frames_text(b.placements(1)), "1,2,3 x 0,1,0 z 0,0,1"));
  UT_CHECK(b.placements(0).prototype(0).find("seat"));
  const auto id = [&](int i) { return (*b.coll(i).ids())[0]; };
  const auto key = [&](int i) { return (*b.coll(i).draw_keys())[0]; };
  UT_CHECK(id(0) != id(1) && id(1) != id(2) && id(0) != id(2));
  UT_CHECK(key(0) == key(1) && key(1) != key(2));
}

/* ---- place.at ---- */

void test_at_prototype()
{
  /* from the input, from the column, from both, from neither */
  for (const int from : {1, 2, 3, 0}) {
    DefMaker d = root_def();
    std::vector<Station> line = kLine;
    for (size_t i = 0; i < 4; i++) {
      line[i].part = i % 2 ? "0" : "3"; /* the names of two of the prototypes below */
    }
    std::string stations = add_stations(d, line);
    if (from & 2) {
      const std::string all = d.add("test.prototypes", {{"count", whole(5)}});
      stations = set_column(d, stations, "prototype",
                            d.add("column.lookup", {{"keys", get_column(d, stations, "part")},
                                                    {"from", all},
                                                    {"key", "name"},
                                                    {"value", "prototype"}}));
    }
    std::map<std::string, From> given = {{"frames", stations}};
    if (from & 1) {
      given.emplace("prototype", add_part(d, 6, {}));
    }
    d.out("coll", d.add("place.at", given));
    PlaceBench b({&d});
    if (from == 3) {
      UT_CHECK(b.fails(ErrorCode::OpFailed, "place.at: frames has a column \"prototype\", and the input prototype"));
      continue;
    }
    if (from == 0) {
      UT_CHECK(b.fails(ErrorCode::OpFailed, "place.at: the input prototype isn't given, and frames has no column "
                                            "\"prototype\"; it has \"frame\", \"gap\""));
      continue;
    }
    b.run_ok();
    const Placements p = b.placements(0);
    UT_CHECK(is_text(cells_text(*p.prototypes), from == 1 ? "prototype 0 0 0 0" : "prototype 0 1 0 1"));
    const auto number_of = [&](int row) {
      return static_cast<const Elements &>(*p.prototype(row).content().object()).items[0].geo;
    };
    UT_CHECK(from == 1 || (number_of(0) == 4 && number_of(1) == 1));
  }
}

void test_at_rows()
{
  DefMaker d = root_def();
  const std::string part = add_part(d, 1, kPoleConnectors);
  const std::string stations = add_attachment(d, add_stations(d, kLine));
  const std::string bare = remove_column(d, stations, "mirrored");
  d.out("coll", stations);
  d.out("coll", add_instances(d, stations, part));
  d.out("coll", d.add("place.at", {{"frames", stations}, {"prototype", part}, {"mirror", flag_value(false)}}));
  d.out("coll", d.add("place.at", {{"frames", bare}, {"prototype", part}, {"mirror", flag_value(false)}}));
  PlaceBench b({&d});
  b.run_ok();
  const Collection &from = b.coll(0), &poles = b.coll(1), &plain = b.coll(2);
  /* columns are carried along, but for an attachment */
  UT_CHECK(is_text(names_text(poles), "frame gap key mirrored next part prototype self"));
  UT_CHECK(poles.find("frame") == from.find("frame") && poles.find("key") == from.find("key"));
  UT_CHECK(is_text(cells_text(*poles.find("mirrored")), "bool false true false false"));
  /* refs to stations are refs to poles now */
  UT_CHECK(is_text(refs_text(poles, "next", poles), "ref 1 2 3 -"));
  UT_CHECK(is_text(refs_text(poles, "self", poles), "ref 0 1 2 3"));
  /* new ids, and the same draw keys */
  UT_CHECK(poles.draw_keys()->hash() == from.draw_keys()->hash());
  for (int row = 0; row < 4; row++) {
    const PersistentId id = (*poles.ids())[row];
    UT_CHECK(from.ids()->all().index_of(id) < 0 && plain.ids()->all().index_of(id) < 0);
  }
  /* without mirroring, the frames are the same */
  UT_CHECK(is_text(cells_text(*plain.find("mirrored")), "bool false false false false"));
  UT_CHECK(plain.find("frame") == from.find("frame") && !b.coll(3).find("mirrored"));
}

/* ---- place.connectors ---- */

const char *const kPoleText = "0,0,0 x 1,0,0 z 0,0,1\n10,0,0 x 1,0,0 z 0,0,1 mirrored\n"
                              "20,0,0 x 0,1,0 z 0,0,1\n20,10,0 x 0,1,0 z 0,0,1";
/* worked out by hand */
const char *const kSeatText = "0,0.125,8 x 0,0,1 z 0,1,0\n10,-0.125,8 x 0,0,1 z 0,-1,0 mirrored\n"
                              "19.875,0,8 x 0,0,1 z -1,0,0\n19.875,10,8 x 0,0,1 z -1,0,0";
const char *const kEndText =
    "0,1.125,8.25 x 0,1,0 z 0,0,1\n0,2.625,8.25 x 0,1,0 z 0,0,1\n"
    "10,-1.125,8.25 x 0,-1,0 z 0,0,1 mirrored\n10,-2.625,8.25 x 0,-1,0 z 0,0,1 mirrored\n"
    "18.875,0,8.25 x -1,0,0 z 0,0,1\n17.375,0,8.25 x -1,0,0 z 0,0,1\n"
    "18.875,10,8.25 x -1,0,0 z 0,0,1\n17.375,10,8.25 x -1,0,0 z 0,0,1";

/** Three levels, by place.at and place.connectors alone. */
void test_levels()
{
  DefMaker d = root_def();
  const Assembly a = add_assembly(d, add_stations(d, kLine));
  for (const std::string &items : {a.poles, a.seats, a.arms, a.ends, a.insulators}) {
    d.out("coll", items);
  }
  d.out("coll", add_connectors(d, a.arms));
  PlaceBench b({&d});
  b.run_ok();
  const Collection &poles = b.coll(0), &seats = b.coll(1), &arms = b.coll(2);
  const Collection &ends = b.coll(3), &insulators = b.coll(4);
  UT_CHECK(is_text(frames_text(b.placements(0)), kPoleText));
  UT_CHECK(is_text(frames_text(b.placements(1)), kSeatText) && is_text(frames_text(b.placements(2)), kSeatText));
  UT_CHECK(is_text(frames_text(b.placements(3)), kEndText) && is_text(frames_text(b.placements(4)), kEndText));

  UT_CHECK(is_text(names_text(poles), "frame gap key mirrored next part prototype"));
  UT_CHECK(is_text(names_text(seats), "connector connector_kind connector_of frame gap key mirrored next part"));
  /* what an instance was placed on stays, and nothing is attached */
  UT_CHECK(names_text(arms) == names_text(seats) + " prototype");
  UT_CHECK(names_text(ends) == names_text(seats) && names_text(insulators) == names_text(arms));
  UT_CHECK(is_text(refs_text(seats, "connector_of", poles), "ref 0 1 2 3"));
  UT_CHECK(is_text(refs_text(arms, "connector_of", poles), "ref 0 1 2 3"));
  UT_CHECK(is_text(refs_text(insulators, "connector_of", arms), "ref 0 0 1 1 2 2 3 3"));
  UT_CHECK(is_text(cells_text(*arms.find("connector")), "string seat seat seat seat"));
  UT_CHECK(is_text(cells_text(*arms.find("connector_kind")), "string arm arm arm arm"));
  UT_CHECK(is_text(cells_text(*ends.find("connector")), "string inner outer inner outer inner outer inner outer"));
  UT_CHECK(is_text(cells_text(*insulators.find("key")), "int 1 1 2 2 3 3 4 4"));
  /* a connector's next one has the same name */
  UT_CHECK(is_text(refs_text(seats, "next", seats), "ref 1 2 3 -"));
  UT_CHECK(is_text(refs_text(insulators, "next", insulators), "ref 2 3 4 5 6 7 - -"));
  /* all connectors: by instance, then by name */
  const Collection &all = b.coll(5);
  UT_CHECK(is_text(cells_text(*all.find("connector")), "string base inner outer base inner outer base inner outer "
                                                       "base inner outer"));
  UT_CHECK(is_text(refs_text(all, "next", all), "ref 3 4 5 6 7 8 9 10 11 - - -"));
}

/** What place.connectors calculates against the pole's and the connector's own directions. */
void test_connectors_in_general()
{
  const std::vector<Station> stations = {{1, {3, -7, 2}, {3, 1, 0.5}, {0.1, -0.2, 1}},
                                         {2, {-1e5, 40, 0.3}, {-1, 2, 0.1}, {0.3, 0.3, -1}, true}};
  const ConnectorEntry c = {"c", "", {0.7, 1.9, -4}, {1, 2, 3}, {-2, 0.5, 1}};
  DefMaker d = root_def();
  const std::string poles = add_instances(d, add_stations(d, stations), add_part(d, 1, {c}));
  d.out("coll", poles);
  d.out("coll", add_connectors(d, poles, "c"));
  PlaceBench b({&d});
  b.run_ok();
  const Placements from = b.placements(0), got = b.placements(1);
  Frame own;
  UT_CHECK(frame_from_directions(c.at, c.x, c.z, own) == DirectionFault::None);
  for (int row = 0; row < 2; row++) {
    /* a point beside the connector: through both matrices, and through the new one */
    const double beside[3] = {0.5, 0.25, 2};
    double in_part[3], want[3], is[3];
    matrix_of(own).point(beside, in_part);
    from.matrix(row).point(in_part, want);
    got.matrix(row).point(beside, is);
    for (int i = 0; i < 3; i++) {
      UT_CHECK(std::fabs(want[i] - is[i]) < 1e-10);
    }
  }
}

void test_connector_errors()
{
  DefMaker d = root_def();
  d.out("coll", add_connectors(d, add_instances(d, add_stations(d, kLine), add_part(d, 1, kPoleConnectors)), "seats"));
  PlaceBench b({&d});
  UT_CHECK(b.fails(ErrorCode::OpFailed, "place.connectors: row 0 (id "));
  UT_CHECK(b.fails(ErrorCode::OpFailed, "): its prototype has no connector \"seats\"; it has \"seat\", \"top\""));

  /* a prototype without any gives no rows, or an error if one is asked for */
  for (const char *name : {"", "seat"}) {
    DefMaker bare = root_def();
    bare.out("coll", add_connectors(bare, add_instances(bare, add_stations(bare, kLine), add_part(bare, 1, {})), name));
    PlaceBench c({&bare});
    if (*name) {
      UT_CHECK(c.fails(ErrorCode::OpFailed, "its prototype has no connector \"seat\", as it has none"));
      continue;
    }
    c.run_ok();
    UT_CHECK(c.coll(0).size() == 0 && is_text(refs_text(c.coll(0), "next", c.coll(0)), "ref"));
  }

  /* only instances have connectors */
  DefMaker frames = root_def();
  frames.out("coll", add_connectors(frames, add_stations(frames, kLine)));
  UT_CHECK(PlaceBench({&frames}).fails(ErrorCode::OpFailed, "place.connectors: items has no column \"prototype\""));

  /* more rows than the limit, though each of the inputs is within it */
  DefMaker many = root_def();
  const std::string arms = add_instances(many, add_stations(many, kLine), add_part(many, 1, kArmConnectors));
  many.out("coll", add_connectors(many, arms));
  PlaceBench m({&many});
  m.options.limits.max_ids = 11;
  UT_CHECK(m.fails(ErrorCode::OpFailed, "place.connectors: more than 11 rows"));
}

/** A position that no double can hold names its row. */
void test_too_far()
{
  constexpr double kFar = 1.7e308;
  DefMaker d = root_def();
  const std::string stations = add_stations(d, {{1}, {2, {kFar, 0, 0}}});
  d.out("coll", add_connectors(d, add_instances(d, stations, add_part(d, 1, {{"far", "", {kFar, 0, 0}}}))));
  UT_CHECK(PlaceBench({&d}).fails(ErrorCode::OpFailed, "place.connectors: row 1 (id "));
  UT_CHECK(PlaceBench({&d}).fails(ErrorCode::OpFailed, "): its new position is too large for a number"));

  DefMaker move = root_def();
  const std::string far = move.add("frame.make", {{"at", vector_value(kFar, 0, 0)}});
  move.out("coll", move.add("place.move", {{"items", add_stations(move, {{1}, {2, {kFar, 0, 0}}})}, {"by", far}}));
  UT_CHECK(PlaceBench({&move}).fails(ErrorCode::OpFailed, "place.move: row 1 (id "));
}

/* ---- place.move ---- */

void test_move()
{
  DefMaker d = root_def();
  const std::string by = d.add("frame.make", {{"at", vector_value(1, 2, 3)}, {"x", vector_value(0, 1, 0)}});
  const std::string attached = add_attachment(d, add_stations(d, kLine));
  const std::string unflagged = remove_column(d, attached, "mirrored");
  d.out("coll", attached);
  d.out("coll", d.add("place.move", {{"items", attached}, {"by", by}}));
  d.out("coll", d.add("place.move", {{"items", attached}, {"by", by}, {"mirrored", flag_value(true)}}));
  d.out("coll", d.add("place.move", {{"items", unflagged}, {"by", by}}));
  d.out("coll", d.add("place.move", {{"items", unflagged}, {"by", by}, {"mirrored", flag_value(true)}}));
  PlaceBench b({&d});
  b.run_ok();
  UT_CHECK(is_text(frames_text(b.placements(1)), "1,2,3 x 0,1,0 z 0,0,1\n1,12,3 x 0,1,0 z 0,0,1 mirrored\n"
                                                 "1,22,3 x -1,0,0 z 0,0,1\n-9,22,3 x -1,0,0 z 0,0,1"));
  UT_CHECK(is_text(frames_text(b.placements(2)), "1,2,3 x 0,1,0 z 0,0,1 mirrored\n1,12,3 x 0,1,0 z 0,0,1\n"
                                                 "1,22,3 x 1,0,0 z 0,0,1 mirrored\n11,22,3 x 1,0,0 z 0,0,1 mirrored"));
  /* rows and all other columns stay, an attachment too */
  for (const int moved : {1, 2}) {
    const Collection &from = b.coll(0), &to = b.coll(moved);
    UT_CHECK(names_text(to) == names_text(from) && to.ids()->hash() == from.ids()->hash());
    UT_CHECK(to.draw_keys()->hash() == from.draw_keys()->hash());
    for (const Collection::Column &c : from.columns()) {
      const bool changes = view(c.name) == "frame" || view(c.name) == "mirrored";
      UT_CHECK(changes || to.find(view(c.name)) == c.cells.get());
    }
  }
  /* the flag is there in any case, so a graph that reads it doesn't depend on the input */
  UT_CHECK(is_text(cells_text(*b.coll(3).find("mirrored")), "bool false false false false"));
  UT_CHECK(is_text(cells_text(*b.coll(4).find("mirrored")), "bool true true true true"));
}

void test_second_frame()
{
  for (const bool removed : {false, true}) {
    DefMaker d = root_def();
    const std::string stations = add_stations(d, kLine);
    std::string items = d.add("x.self", {{"items", stations}});
    items = d.add("attr.join", {{"items", items}, {"from", stations}, {"by", "self"}, {"prefix", "to_"}});
    if (removed) {
      items = remove_column(d, items, "to_frame");
    }
    d.out("coll", d.add("place.move", {{"items", items}, {"by", d.add("frame.make", {})}}));
    PlaceBench b({&d});
    if (removed) {
      b.run_ok();
      continue;
    }
    UT_CHECK(b.fails(ErrorCode::OpFailed,
                     "place.move: items has a second column of frames, \"to_frame\", which would stay where it is; "
                     "take it out with attr.remove, or do this before the attr.join"));
  }
}

/** Where a point of a row's prototype is, in @p out. */
void point_of(const Placements &items, int row, int point, double out[3])
{
  constexpr double kPoints[][3] = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0.5, -2, 4}};
  items.matrix(row).point(kPoints[point], out);
}

/** tests.md, P3: an assembly of three levels is mirrored as a whole. */
void test_mirror_assembly()
{
  const std::vector<Station> skew = {{1, {1, 2, 3}, {3, 1, 0.5}, {0.1, -0.2, 1}},
                                     {2, {-40, 7, 0.1}, {-1, 2, 0.1}, {0.3, 0.3, -1}, true}};
  for (const auto *stations : {&kLine, &skew}) {
    const double most = stations == &kLine ? 0 : 1e-12;
    DefMaker d = root_def();
    const Assembly a = add_assembly(d, add_stations(d, *stations));
    const std::string stay = d.add("frame.make", {});
    const std::string by = d.add("frame.make", {{"at", vector_value(0, 50, 0)}});
    for (const std::string &items : {a.poles, a.arms, a.insulators}) {
      d.out("coll", items);
      d.out("coll", d.add("place.move", {{"items", items}, {"by", stay}, {"mirrored", flag_value(true)}}));
      d.out("coll", d.add("place.move", {{"items", items}, {"by", by}, {"mirrored", flag_value(true)}}));
    }
    /* the connectors of the moved arms, and the moved connectors */
    const auto moved = [&](const std::string &items) {
      return d.add("place.move", {{"items", items}, {"by", by}, {"mirrored", flag_value(true)}});
    };
    d.out("coll", add_connectors(d, moved(a.arms)));
    d.out("coll", moved(add_connectors(d, a.arms)));
    PlaceBench b({&d});
    b.run_ok();
    const auto near = [&](const double p[3], double x, double y, double z) {
      return std::fabs(p[0] - x) <= most && std::fabs(p[1] - y) <= most && std::fabs(p[2] - z) <= most;
    };
    for (const int level : {0, 3, 6}) {
      const Placements before = b.placements(level), image = b.placements(level + 1), shifted = b.placements(level + 2);
      UT_CHECK(before.size() == image.size() && before.size() > 0);
      for (int row = 0; row < before.size(); row++) {
        UT_CHECK(before.is_mirrored(row) != image.is_mirrored(row));
        for (int i = 0; i < 5; i++) {
          double from[3], to[3], beside[3];
          point_of(before, row, i, from);
          point_of(image, row, i, to);
          point_of(shifted, row, i, beside);
          UT_CHECK(near(to, from[0], -from[1], from[2]) && near(beside, from[0], 50 - from[1], from[2]));
        }
      }
    }
    const Placements one = b.placements(9), other = b.placements(10);
    for (int row = 0; row < one.size(); row++) {
      UT_CHECK(one.is_mirrored(row) == other.is_mirrored(row));
      for (int i = 0; i < 5; i++) {
        double p[3], q[3];
        point_of(one, row, i, p);
        point_of(other, row, i, q);
        UT_CHECK(near(p, q[0], q[1], q[2]));
      }
    }
  }
}

/* ---- Refs ---- */

/** Both ends of each wire, a line for each: `1 0,1.125,8.75 > 10,-1.125,8.75`, with the number of the station. */
std::string wires_text(const Collection &wires)
{
  string out;
  const Cells &from = *wires.find("frame"), &to = *wires.find("to_frame");
  for (int row = 0; row < wires.size(); row++) {
    append(out, row > 0 ? "\n" : "");
    append_int(out, wires.find("key")->whole(row));
    for (const Cells *cells : {&from, &to}) {
      append(out, cells == &from ? " " : " > ");
      for (int c = 0; c < 3; c++) {
        append(out, c > 0 ? "," : "");
        append_float(out, cells->number(row, c));
      }
    }
  }
  return out.c_str();
}

const char *const kWires = "1 0,1.125,8.75 > 10,-1.125,8.75\n1 0,2.625,8.75 > 10,-2.625,8.75\n"
                           "2 10,-1.125,8.75 > 18.875,0,8.75\n2 10,-2.625,8.75 > 17.375,0,8.75\n"
                           "3 18.875,0,8.75 > 18.875,10,8.75\n3 17.375,0,8.75 > 17.375,10,8.75";

/** tests.md, P4: the refs of the stations lead to the wires, in one group, outside it and in another group. */
void test_wires()
{
  DefMaker line(table(), "d1"), wires(table(), "d2"), site(table(), "d3"), root(table(), "d4");
  const Assembly a = add_assembly(line, add_stations(line, kLine));
  line.out("coll", a.insulators);
  line.out("coll", add_wires(line, a.insulators));
  wires.out("coll", add_wires(wires, wires.in("coll")));
  const std::vector<std::string> inner = site.group("d1", 2);
  site.out("coll", inner[0]);
  site.out("coll", site.group("d2", 1, {inner[0]})[0]);

  const std::vector<std::string> one = root.group("d1", 2), two = root.group("d3", 2);
  root.out("coll", one[1]);
  root.out("coll", two[1]);
  for (const std::string &insulators : {one[0], two[0]}) {
    root.out("coll", add_wires(root, insulators));
    root.out("coll", root.group("d2", 1, {insulators})[0]);
  }
  PlaceBench b({&line, &wires, &site, &root});
  b.run_ok();
  for (int i = 0; i < 6; i++) {
    UT_CHECK(is_text(wires_text(b.coll(i)), kWires));
  }
  /* both lines are there, with ids of their own */
  for (const PersistentId &id : b.coll(2).ids()->all()) {
    UT_CHECK(b.coll(4).ids()->all().index_of(id) < 0);
  }
}

/** Refs that no op may change: to a row that isn't in the input, and null. */
void test_other_refs()
{
  DefMaker d = root_def();
  const std::string stations = add_stations(d, kLine);
  /* without the second and the last station */
  std::string kept = add_linked(d, stations);
  const std::string second =
      d.add("column.compare", {{"a", get_column(d, kept, "key")}, {"number", number(2)}, {"op", "equal"}});
  kept = other_output(d.add("filter", {{"items", kept}, {"flags", second}}), "rest");
  const std::string poles = add_instances(d, kept, add_part(d, 1, kPoleConnectors));
  const std::string seats = add_connectors(d, poles, "seat");
  /* a series for each seat: `parent` names the seat */
  const std::string each = d.add("series.each", {{"parents", seats}, {"counts", get_column(d, seats, "key")}});
  const std::string rows = d.add("attr.join", {{"items", each}, {"from", seats}, {"by", "parent"}, {"prefix", ""}});
  const std::string discs = add_instances(d, rows, add_part(d, 4, kInsulatorConnectors));
  for (const std::string &items : {stations, poles, seats, discs}) {
    d.out("coll", items);
  }
  d.out("coll", add_connectors(d, discs));
  PlaceBench b({&d});
  b.run_ok();
  /* The next stations of the first and the third were filtered out. */
  UT_CHECK(is_text(refs_text(b.coll(1), "next", b.coll(0)), "ref 1 3"));
  UT_CHECK(is_text(refs_text(b.coll(2), "next", b.coll(0)), "ref 1 3"));
  /* 1 disc on the first seat and 3 on the other */
  UT_CHECK(is_text(refs_text(b.coll(3), "parent", b.coll(2)), "ref 0 1 1 1"));
  UT_CHECK(is_text(refs_text(b.coll(3), "connector_of", b.coll(1)), "ref 0 1 1 1"));
  UT_CHECK(is_text(refs_text(b.coll(4), "parent", b.coll(2)), "ref 0 0 1 1 1 1 1 1"));
  UT_CHECK(is_text(refs_text(b.coll(4), "connector_of", b.coll(3)), "ref 0 0 1 1 2 2 3 3"));

  /* attr.join doesn't pass over a parent that was filtered out */
  DefMaker gone = root_def();
  const std::string all = add_instances(gone, add_stations(gone, kLine), add_part(gone, 1, kPoleConnectors));
  const std::string on = add_connectors(gone, all, "seat"), left = add_linked(gone, all);
  gone.out("coll", gone.add("attr.join", {{"items", on}, {"from", left}, {"by", "connector_of"}, {"prefix", "pole_"}}));
  UT_CHECK(PlaceBench({&gone}).fails(ErrorCode::OpFailed, "attr.join: row 3 (id "));
}

/** ops.md, "Wires between poles with different connectors": the second arm has no `outer`. */
void test_mixed_prototypes()
{
  std::vector<ConnectorEntry> fewer = kArmConnectors;
  fewer.pop_back();
  std::vector<Station> line(kLine.begin(), kLine.begin() + 3);
  line[0].part = line[2].part = "two";
  line[1].part = "one";
  DefMaker d = root_def();
  const std::string stations = add_stations(d, line);
  const std::string whole_arm = add_part(d, 1, kArmConnectors), short_arm = add_part(d, 1, fewer);
  std::string parts = d.add("proto.entry", {{"name", text_value("two")}, {"prototype", whole_arm}});
  parts = d.add("proto.entry", {{"before", parts}, {"name", text_value("one")}, {"prototype", short_arm}});
  const std::string names = get_column(d, stations, "part");
  const std::string found =
      d.add("column.lookup", {{"keys", names}, {"from", parts}, {"key", "name"}, {"value", "prototype"}});
  const std::string all =
      add_connectors(d, d.add("place.at", {{"frames", set_column(d, stations, "prototype", found)}}));
  const std::string from = add_linked(d, add_filter(d, all, "connector_kind", "insulator"));
  d.out("coll", all);
  d.out("coll", d.add("attr.join", {{"items", from}, {"from", all}, {"by", "next"}, {"prefix", "to_"}}));
  PlaceBench b({&d});
  b.run_ok();
  const Collection &c = b.coll(0), &wires = b.coll(1);
  UT_CHECK(is_text(cells_text(*c.find("connector")), "string base inner outer base inner base inner outer"));
  UT_CHECK(is_text(refs_text(c, "next", c), "ref 3 4 - 5 6 - - -"));
  UT_CHECK(is_text(cells_text(*wires.find("connector")), "string inner inner"));
  UT_CHECK(is_text(cells_text(*wires.find("to_connector")), "string inner inner"));
  UT_CHECK(is_text(cells_text(*wires.find("to_key")), "int 2 3"));

  /* one connector by name: the row without it stops the run */
  DefMaker one = root_def();
  const std::string arm = add_part(one, 1, fewer), frame = one.add("frame.make", {});
  one.out("coll", add_connectors(one, one.add("place.set", {{"prototype", arm}, {"frame", frame}}), "outer"));
  UT_CHECK(PlaceBench({&one}).fails(ErrorCode::OpFailed, "no connector \"outer\"; it has \"base\", \"inner\""));
}

/* ---- Ids and draw keys ---- */

/** A line with a choice for each pole and each insulator. */
void add_line(DefMaker &d, const std::vector<Station> &stations)
{
  const Assembly a = add_assembly(d, add_stations(d, stations));
  for (const std::string &items : {a.poles, a.insulators}) {
    const std::string pick = d.add("random.pick", {{"items", items}, {"seed", whole(3)}, {"name", "kind"},
                                                   {"choices", choice_list({{"a", 1}, {"b", 1}, {"c", 1}})}});
    d.out("coll", set_column(d, items, "pick", pick));
  }
  d.out("coll", a.seats);
}

std::vector<Station> long_line(int from, int to)
{
  std::vector<Station> out;
  for (int i = from; i <= to; i++) {
    out.push_back({i, {i * 10.0, 0, 0}, {1, 0, 0}, {0, 0, 1}, i % 3 == 0});
  }
  return out;
}

void test_depths()
{
  DefMaker line(table(), "d1"), site(table(), "d2"), town(table(), "d3"), root(table(), "d4");
  add_line(line, long_line(1, 12));
  for (DefMaker *d : {&site, &town}) {
    for (const std::string &items : d->group(d == &site ? "d1" : "d2", 3)) {
      d->out("coll", items);
    }
  }
  for (const char *label : {"d1", "d2", "d3"}) {
    for (const std::string &items : root.group(label, 3)) {
      root.out("coll", items);
    }
  }
  PlaceBench b({&line, &site, &town, &root});
  b.run_ok();
  for (int i = 3; i < 9; i++) {
    const Collection &one = b.coll(i % 3), &other = b.coll(i);
    UT_CHECK(one.ids()->hash() != other.ids()->hash() && one.draw_keys()->hash() == other.draw_keys()->hash());
    UT_CHECK(one.find("frame")->hash() == other.find("frame")->hash());
    UT_CHECK(i % 3 == 2 || one.find("pick")->hash() == other.find("pick")->hash());
  }
  UT_CHECK(cells_text(*b.coll(0).find("pick")).find(" b") != std::string::npos);
}

/** A station in front changes nothing for the others. */
void test_new_row()
{
  DefMaker few = root_def(), more = root_def();
  add_line(few, long_line(2, 6));
  add_line(more, long_line(1, 6));
  PlaceBench a({&few}), b({&more});
  a.run_ok();
  b.run_ok();
  for (int i = 0; i < 3; i++) {
    const Collection &before = a.coll(i), &after = b.coll(i);
    const int shift = after.size() - before.size();
    UT_CHECK(shift == (i == 1 ? 2 : 1));
    for (int row = 0; row < before.size(); row++) {
      UT_CHECK((*before.ids())[row] == (*after.ids())[row + shift]);
      UT_CHECK((*before.draw_keys())[row] == (*after.draw_keys())[row + shift]);
      UT_CHECK(frame_text(b.placements(i).frame(row + shift)) == frame_text(a.placements(i).frame(row)));
      UT_CHECK(i == 2 || before.find("pick")->text(row) == after.find("pick")->text(row + shift));
    }
  }
}

/** Ids and draw keys of connectors come from the instance and the name, and not from the place. */
void test_connector_names()
{
  const auto run = [](const std::vector<ConnectorEntry> &connectors) {
    DefMaker d = root_def();
    d.out("coll", add_connectors(d, add_instances(d, add_stations(d, {{1}}), add_part(d, 1, connectors))));
    PlaceBench b({&d});
    b.run_ok();
    return b.coll(0);
  };
  const Collection two = run({{"b"}, {"c"}}), three = run({{"a"}, {"b", "kind", {1, 2, 3}}, {"d"}});
  UT_CHECK((*two.ids())[0] == (*three.ids())[1] && (*two.draw_keys())[0] == (*three.draw_keys())[1]);
  UT_CHECK((*two.ids())[1] != (*three.ids())[2] && (*two.draw_keys())[1] != (*three.draw_keys())[2]);
  UT_CHECK((*two.draw_keys())[0] != (*two.draw_keys())[1]);
}

void test_table()
{
  OpTable t = collection_table();
  string why;
  UT_CHECK(!add_placement_ops(t, why));
  UT_CHECK(is_text(why.c_str(), "placements need the types coll, frame and proto in the table first"));
  for (const char *name : {"place.set", "place.at", "place.connectors", "place.move"}) {
    UT_CHECK(table().op(table().find_op(name))->tier == OpTier::Exact);
  }
  const Value &mirror = table().op(table().find_op("place.at"))->inputs[2].default_value;
  UT_CHECK(mirror.type == kBool && mirror.b);
}

/* ---- Times ---- */

OpFn timed_fn = nullptr;
double timed_ms = 0;
void timed(OpCall &call)
{
  const auto start = std::chrono::steady_clock::now();
  timed_fn(call);
  timed_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

/** The op alone, and a run in which only it runs and the cache has the rest. */
void print_time(const char *name, const char *what, std::map<std::string, From> given)
{
  constexpr int kRows = 100'000, kRuns = 15;
  OpTable t = placement_table();
  OpDef op = *t.op(t.find_op(name));
  timed_fn = op.fn;
  op.name = "timed";
  op.inputs.append(InputDef{"again", kInt, false, Value()}); /* another number makes it run again */
  const int again = int(op.inputs.size()) - 1;
  op.fn = timed;
  string why;
  UT_CHECK(t.add_op(std::move(op), why) >= 0);

  DefMaker d(t, "d1");
  std::string items = d.add("x.next", {{"items", d.add("series", {{"count", whole(kRows)}})}});
  const std::string x = get_column(d, items, "number");
  const std::string at = d.add("column.vec3", {{"x", x}, {"y", x}, {"z", x}});
  items = set_column(d, items, "frame", d.add("column.frame", {{"at", at}}));
  const std::string part = add_part(d, 1, kArmConnectors), by = d.add("frame.make", {{"at", vector_value(1, 2, 3)}});
  const bool places = !strcmp(name, "place.at");
  given.emplace(places ? "frames" : "items", places ? items : add_instances(d, items, part));
  if (places) {
    given.emplace("prototype", part);
  }
  if (!strcmp(name, "place.move")) {
    given.emplace("by", by);
  }
  const std::string made = d.add("timed", given);
  d.out("coll", made);
  PlaceBench b;
  b.table = &t;
  use_defs(b, {&d});
  std::vector<double> alone, all;
  for (int i = 0; i <= kRuns; i++) {
    b.set("d1", std::stoi(made), whole(i), ValueSlot::Kind::Input, again);
    const auto start = std::chrono::steady_clock::now();
    b.run_ok();
    if (i > 0) { /* the first one makes the inputs too */
      all.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
      alone.push_back(timed_ms);
      UT_CHECK(b.r.stats.op_runs == 1);
    }
  }
  std::sort(alone.begin(), alone.end());
  std::sort(all.begin(), all.end());
  printf("  %-17s %-20s %8.2f ms in the op, %8.2f ms the run\n", name, what, alone[kRuns / 2], all[kRuns / 2]);
}

void print_times()
{
  print_time("place.at", "", {});
  print_time("place.connectors", "one", {{"name", text_value("inner")}});
  print_time("place.connectors", "all three", {{"name", text_value("")}});
  print_time("place.move", "", {});
  print_time("place.move", "mirrored", {{"mirrored", flag_value(true)}});
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--measure")) {
    print_times();
    return ut_test_end();
  }
  test_check_types();
  test_check_missing();
  test_check_reserved();
  test_matrix();
  test_ops_check();
  test_set();
  test_at_prototype();
  test_at_rows();
  test_levels();
  test_connectors_in_general();
  test_connector_errors();
  test_too_far();
  test_move();
  test_second_frame();
  test_mirror_assembly();
  test_wires();
  test_other_refs();
  test_mixed_prototypes();
  test_depths();
  test_new_row();
  test_connector_names();
  test_table();
  return ut_test_end();
}
