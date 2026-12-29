#include "ubertopo/dcc/proc/generated_overlaps.h"

#include "ubertopo/dcc/proc/generated_block.h"
#include "ubertopo/shape/overlap/part_overlaps.h"

#include "coredcc/command/block_commands.h"
#include "coredcc/scene/commands.h"
#include "coredcc/scene/object.h"
#include "coredcc/scene/scene.h"

#include "litestl/binding/binding.h"
#include "litestl/math/matrix.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ubertopo::dcc {

namespace cd = coredcc;
using cd::PropertyDef;
using cd::PropValue;
using cd::StatusCode;
using shape::PartOverlaps;

namespace {

using Fields = litestl::util::Vector<PropValue::Field>;
using Values = litestl::util::Vector<PropValue>;

cd::Status refused(StatusCode code, const std::string &why)
{
  return cd::Status::error(code, (std::string(kGeneratedOverlapsCommand) + ": " + why).c_str());
}

/** An object that shows a generated block. */
struct Item {
  cd::BlockHandle handle;
  std::string name;
  const Generated *block = nullptr;
  proc::FrameMatrix world;
  /** One of the input's, or all are. */
  bool asked = false;
  /** Why it isn't compared. Empty if it is. */
  std::string why;
};

struct Table {
  int item = 0;
  std::string name;
  int parts = 0;
};

std::string quoted(std::string_view name)
{
  return "\"" + std::string(name) + "\"";
}
std::string counted(uint64_t n, const char *one, const char *many)
{
  return std::to_string(n) + " " + (n == 1 ? one : many);
}
/** `"trees" of "Site"` */
std::string table_of(std::string_view table, const Item &item)
{
  return quoted(table) + " of " + quoted(item.name);
}

/** Why a block isn't compared, or nothing if it is. */
std::string why_not(const cd::Library &lib, const Generated &block)
{
  const GeneratedState state = generated_state(lib, block);
  const std::string name = generated_state_name(state);
  switch (state) {
  case GeneratedState::Ready:
    return std::string();
  case GeneratedState::NotRun:
    return name + ": its graph hasn't been run yet";
  case GeneratedState::NoGraph:
    return name + ": it has no graph";
  case GeneratedState::Stale:
    return name + ": the document has changed since its graph was run";
  case GeneratedState::Failed:
    break;
  }
  return name + ": " + generated_error(lib, block).describe().c_str();
}

/** False if @p h isn't an object that shows a generated block. */
bool item_of(cd::Context &ctx, cd::BlockHandle h, Item &out)
{
  cd::Library &lib = *ctx.library();
  const cd::Transformable t = lib.query<cd::Transformable>(h);
  if (!t) {
    return false;
  }
  cd::ObjectInfo info;
  cd::ChannelBlock channels;
  t.read(info, channels);
  out.block = generated_of(lib, lib.find(info.data));
  if (!out.block) {
    return false;
  }
  out.handle = h;
  out.name = lib.get(h)->name().c_str();
  out.why = why_not(lib, *out.block);
  const cd::Scene *scene = ctx.scene() ? cd::Scene::of(lib, ctx.scene()) : nullptr;
  const cd::Result<cd::TransformState> state = cd::computeState(lib, h, scene ? scene->time() : 0.0);
  litestl::math::mat4d inverse;
  if (!state.ok()) {
    out.why = std::string("Its place isn't known: ") + state.status().message();
  }
  else if (!litestl::math::tryInverse(state->world, inverse)) {
    out.why = "Its matrix can't be inverted: a scale of 0, say";
  }
  else {
    const double *w = state->world;
    for (int r = 0; r < 3; r++) {
      for (int c = 0; c < 4; c++) {
        out.world.m[r][c] = w[4 * c + r];
      }
    }
  }
  return true;
}

/** @p a after @p b. */
proc::FrameMatrix product(const proc::FrameMatrix &a, const proc::FrameMatrix &b)
{
  proc::FrameMatrix out;
  for (int r = 0; r < 3; r++) {
    for (int c = 0; c < 4; c++) {
      out.m[r][c] = a.m[r][0] * b.m[0][c] + a.m[r][1] * b.m[1][c] + a.m[r][2] * b.m[2][c] + (c == 3 ? a.m[r][3] : 0);
    }
  }
  return out;
}

struct Input {
  /** Those of the scene in its order, then those that were given and aren't in it. So the numbers stay the same,
   * whichever are given. */
  std::vector<Item> items;
  /** Sorted by item and name: the tables of all items that are compared. */
  std::vector<Table> tables;
  std::vector<std::string> leave_out;
  /** Names in leave_out that no known table has, while there are blocks whose tables aren't known. */
  std::vector<std::string> unknown;
  double tolerance = 0;
  int pairs_per_group = 0;
  bool all = true;
};

bool leaves_out(const Input &in, std::string_view table)
{
  return std::find(in.leave_out.begin(), in.leave_out.end(), table) != in.leave_out.end();
}

cd::Status read_objects(cd::Context &ctx, Input &out)
{
  cd::Library &lib = *ctx.library();
  const cd::Scene *scene = ctx.scene() ? cd::Scene::of(lib, ctx.scene()) : nullptr;
  if (!scene) {
    return refused(StatusCode::FailedPrecondition, "no scene");
  }
  for (const cd::BlockHandle h : scene->objects(lib)) {
    Item item;
    if (item_of(ctx, h, item)) {
      out.items.push_back(std::move(item));
    }
  }
  const PropValue *given = ctx.inputs()->get("objects");
  const size_t count = given && !given->isUndefined() ? given->listSize() : 0;
  out.all = count == 0;
  for (size_t i = 0; i < count; i++) {
    const std::string name = "objects[" + std::to_string(i) + "]";
    const PropValue one = given->listItem(i);
    const cd::StableRef *ref = one.tryPointer();
    if (!ref || ref->isNull()) {
      return refused(StatusCode::InvalidArgument, name + ": no object given");
    }
    const cd::BlockHandle h =
        ref->owner.kind == cd::OwnerKey::Kind::Block ? lib.find(ref->owner.block) : cd::BlockHandle();
    const cd::Datablock *d = h ? lib.get(h) : nullptr;
    if (!d || d->state() != cd::BlockState::Live) {
      return refused(StatusCode::FailedPrecondition, name + ": no such object");
    }
    auto at = std::find_if(out.items.begin(), out.items.end(),
                           [&](const Item &item) { return lib.get(item.handle) == d; });
    if (at == out.items.end()) {
      Item item;
      if (!item_of(ctx, h, item)) {
        return refused(StatusCode::TypeMismatch, name + ": this isn't an object that shows generated parts");
      }
      at = out.items.insert(out.items.end(), std::move(item));
    }
    at->asked = true;
  }
  for (Item &item : out.items) {
    item.asked = item.asked || out.all;
  }
  return cd::Status();
}

/** The tables of the objects that are compared, and whether `leaveOut` names only such. */
cd::Status read_tables(cd::Context &ctx, Input &out)
{
  bool all_known = true;
  std::vector<std::string> names;
  for (int i = 0; i < int(out.items.size()); i++) {
    const Item &item = out.items[i];
    all_known = all_known && item.why.empty();
    if (!item.why.empty() || !item.block->shown->mesh) {
      continue;
    }
    const GeneratedOutput &shown = *item.block->shown;
    std::vector<std::string_view> of_parts;
    for (size_t p = 0; p < shown.mesh->placements.size(); p++) {
      of_parts.push_back(shown.tables->table(p));
    }
    std::sort(of_parts.begin(), of_parts.end());
    for (size_t p = 0; p < of_parts.size(); p++) {
      if (p == 0 || of_parts[p] != of_parts[p - 1]) {
        out.tables.push_back({i, std::string(of_parts[p]), 0});
        names.push_back(out.tables.back().name);
      }
      out.tables.back().parts++;
    }
  }
  std::sort(names.begin(), names.end());
  names.erase(std::unique(names.begin(), names.end()), names.end());

  const PropValue *given = ctx.inputs()->get("leaveOut");
  for (size_t i = 0; given && !given->isUndefined() && i < given->listSize(); i++) {
    const std::string name(given->listItem(i).asString());
    if (leaves_out(out, name)) {
      continue;
    }
    out.leave_out.push_back(name);
    if (std::binary_search(names.begin(), names.end(), name)) {
      continue;
    }
    if (!all_known) {
      out.unknown.push_back(name);
      continue;
    }
    std::string why = "leaveOut[" + std::to_string(i) + "]: no table is called " + quoted(name) + ". ";
    if (names.empty()) {
      why += "There are no tables";
    }
    for (size_t n = 0; n < names.size(); n++) {
      why += (n == 0 ? "There are: " : ", ") + names[n];
    }
    return refused(StatusCode::InvalidArgument, why);
  }
  return cd::Status();
}

cd::Status read_input(cd::Context &ctx, Input &out)
{
  if (!ctx.library()) {
    return refused(StatusCode::FailedPrecondition, "there is no document open");
  }
  out.tolerance = ctx.inputs()->get("tolerance")->asFloat();
  if (!(out.tolerance >= 0) || !std::isfinite(out.tolerance)) {
    return refused(StatusCode::InvalidArgument, "tolerance: it must be 0 or more, and finite");
  }
  out.pairs_per_group = int(ctx.inputs()->get("pairsPerGroup")->asInt());
  CDCC_TRY(read_objects(ctx, out));
  return read_tables(ctx, out);
}

std::vector<shape::OverlapPart> parts_of(const Input &in)
{
  std::vector<shape::OverlapPart> out;
  for (int i = 0; i < int(in.items.size()); i++) {
    const Item &item = in.items[i];
    if (!item.why.empty() || !item.block->shown->mesh) {
      continue;
    }
    const GeneratedOutput &shown = *item.block->shown;
    for (size_t p = 0; p < shown.mesh->placements.size(); p++) {
      const std::string_view table = shown.tables->table(p);
      if (leaves_out(in, table)) {
        continue;
      }
      const shape::PlacedMesh::Placement &at = shown.mesh->placements[p];
      shape::OverlapPart part;
      part.object = i;
      part.table = std::string(table).c_str();
      if (shown.row_keys) {
        part.row_key = std::string(shown.row_keys->row_key(at.id)).c_str();
        part.copy_row_key = std::string(shown.row_keys->copy_row_key(at.id)).c_str();
      }
      part.id = at.id;
      part.body = at.body;
      part.matrix = product(item.world, at.matrix);
      part.material = at.material;
      part.asked = item.asked;
      out.push_back(std::move(part));
    }
  }
  return out;
}

/* ---- the answer ---- */

/** @p x with no more digits than a reader needs, so that the answer stays short. The change is much smaller than a ball
 * of @p diameter: a point in the ball stays in it. */
double rounded(double x, double diameter)
{
  double steps = 1000;
  while (steps * diameter < 10 && steps < 1e12) {
    steps *= 10;
  }
  const double scaled = x * steps;
  /* + 0: not -0 */
  return std::fabs(scaled) < 1e15 ? std::round(scaled) / steps + 0.0 : x;
}

struct Answer {
  const cd::Library &lib;
  const Input &in;
  const std::vector<shape::OverlapPart> &parts;
  const PartOverlaps &found;
  Values notes;

  void note(const std::string &text)
  {
    notes.append(PropValue::ofString(text));
  }
  /** How many of @p size entries are listed. Notes the others. */
  int listed(size_t size, const char *output)
  {
    const size_t most = size_t(kGeneratedOverlapsListed);
    if (size > most) {
      note(std::string(output) + ": " + std::to_string(size - most) + " more aren't listed. Give objects or leaveOut " +
           "to see fewer at once");
    }
    return int(std::min(size, most));
  }
  const Item &item(int table) const
  {
    return in.items[found.tables[table].object];
  }
  static std::string field(const char *name, int side)
  {
    return std::string(name) + (side ? "B" : "A");
  }
  void add_table(Fields &f, int table, int side) const
  {
    f.append({field("object", side).c_str(), cd::detail::pointerTo(lib, item(table).handle)});
    f.append({field("name", side).c_str(), PropValue::ofString(item(table).name)});
    f.append({field("table", side).c_str(), PropValue::ofString(found.tables[table].name.c_str())});
  }
  static void add_key(Fields &f, const char *name, int side, const proc::string &key)
  {
    if (key.size()) {
      f.append({field(name, side).c_str(), PropValue::ofString(key.c_str())});
    }
  }

  PropValue not_compared()
  {
    std::vector<const Item *> which;
    for (const Item &item : in.items) {
      if (!item.why.empty()) {
        which.push_back(&item);
      }
    }
    Values out;
    const int n = listed(which.size(), "notCompared");
    for (int i = 0; i < n; i++) {
      Fields f;
      f.append({"object", cd::detail::pointerTo(lib, which[i]->handle)});
      f.append({"name", PropValue::ofString(which[i]->name)});
      f.append({"reason", PropValue::ofString(which[i]->why)});
      out.append(PropValue::ofStruct(std::move(f)));
    }
    return PropValue::ofList(std::move(out));
  }

  PropValue pair(const PartOverlaps::Pair &p) const
  {
    Fields f;
    for (int side = 0; side < 2; side++) {
      add_key(f, "rowKey", side, parts[p.part[side]].row_key);
      add_key(f, "copyRowKey", side, parts[p.part[side]].copy_row_key);
    }
    f.append({"ballDiameter", PropValue::ofFloat(rounded(p.diameter, p.diameter))});
    f.append({"point", PropValue::ofVec3(rounded(p.at[0], p.diameter), rounded(p.at[1], p.diameter),
                                         rounded(p.at[2], p.diameter))});
    return PropValue::ofStruct(std::move(f));
  }
  PropValue groups()
  {
    Values out;
    const int n = listed(found.groups.size(), "groups");
    for (int i = 0; i < n; i++) {
      const PartOverlaps::Group &g = found.groups[i];
      Fields f;
      for (int side = 0; side < 2; side++) {
        const PartOverlaps::Side &s = g.side[side];
        add_table(f, s.table, side);
        Values materials;
        for (const proc::string &m : s.crossed) {
          materials.append(PropValue::ofString(m.c_str()));
        }
        f.append({field("materials", side).c_str(), PropValue::ofList(std::move(materials))});
        f.append({field("parts", side).c_str(), PropValue::ofInt(s.parts)});
        f.append({field("allParts", side).c_str(), PropValue::ofInt(found.tables[s.table].parts)});
        if (s.inside > 0) {
          f.append({field("inside", side).c_str(), PropValue::ofInt(s.inside)});
        }
      }
      f.append({"pairCount", PropValue::ofInt(g.pairs)});
      f.append({"ballDiameter", PropValue::ofFloat(rounded(g.widest, g.widest))});
      Values pairs;
      for (const PartOverlaps::Pair &p : g.examples) {
        pairs.append(pair(p));
      }
      f.append({"pairs", PropValue::ofList(std::move(pairs))});
      out.append(PropValue::ofStruct(std::move(f)));
    }
    return PropValue::ofList(std::move(out));
  }

  PropValue rest(uint64_t PartOverlaps::Rest::*count, const char *output)
  {
    std::vector<const PartOverlaps::Rest *> which;
    for (const PartOverlaps::Rest &r : found.rest) {
      if (r.*count > 0) {
        which.push_back(&r);
      }
    }
    Values out;
    const int n = listed(which.size(), output);
    for (int i = 0; i < n; i++) {
      Fields f;
      add_table(f, which[i]->table[0], 0);
      add_table(f, which[i]->table[1], 1);
      f.append({"pairCount", PropValue::ofInt(int64_t(which[i]->*count))});
      out.append(PropValue::ofStruct(std::move(f)));
    }
    return PropValue::ofList(std::move(out));
  }

  void note_left_out()
  {
    std::string hidden;
    for (const Table &t : in.tables) {
      if (leaves_out(in, t.name)) {
        hidden += (hidden.empty() ? "" : ", ") + table_of(t.name, in.items[t.item]) + " (" +
                  counted(t.parts, "part", "parts") + ")";
      }
    }
    if (!hidden.empty()) {
      note("leaveOut hides every overlap with " + hidden);
    }
    for (const std::string &name : in.unknown) {
      note("leaveOut: no table that was compared is called " + quoted(name) + ". A block in notCompared may have one");
    }
  }
  void note_tables()
  {
    std::string open, broken, wires;
    const auto add = [](std::string &list, const std::string &count, const std::string &table) {
      list += (list.empty() ? "" : ", ") + count + " in " + table;
    };
    for (int t = 0; t < int(found.tables.size()); t++) {
      const PartOverlaps::Table &table = found.tables[t];
      const std::string name = table_of(table.name.c_str(), item(t));
      const std::string of = " of " + std::to_string(table.parts);
      if (table.open > 0) {
        add(open, std::to_string(table.open) + of, name);
      }
      if (table.broken > 0) {
        add(broken, std::to_string(table.broken) + of, name);
      }
      if (table.wires > 0) {
        add(wires, std::to_string(table.wires), name);
      }
    }
    if (!open.empty()) {
      note("Parts that enclose nothing aren't compared, such as a single sheet or a building with an open window: " +
           open);
    }
    if (!broken.empty()) {
      note("Parts with a face that couldn't be split into triangles or placed aren't compared: " + broken);
    }
    if (!wires.empty()) {
      note("Wires aren't compared: " + wires);
    }
  }
  void note_the_rest()
  {
    if (in.items.empty()) {
      note("No object of the scene shows generated parts");
    }
    for (const PartOverlaps::SamePlace &s : found.same_place) {
      note(quoted(in.items[s.object[0]].name) + " and " + quoted(in.items[s.object[1]].name) + " show " +
           counted(s.parts, "part that is the same in the same place. It wasn't compared with itself",
                   "parts that are the same in the same place. They weren't compared with themselves"));
    }
    if (found.tolerance > in.tolerance) {
      char text[200];
      std::snprintf(text, sizeof(text),
                    "The tolerance was raised to %.3g m, because the numbers are too coarse for a smaller one here",
                    found.tolerance);
      note(text);
    }
  }
};

/** Changes nothing. */
struct GeneratedOverlaps {
  cd::Status canRun(cd::Context &ctx) const
  {
    Input in;
    return read_input(ctx, in);
  }
  cd::Status exec(cd::Context &ctx)
  {
    Input in;
    CDCC_TRY(read_input(ctx, in));
    const std::vector<shape::OverlapPart> parts = parts_of(in);
    shape::PartOverlapOptions options;
    options.tolerance = in.tolerance;
    options.total_work = kGeneratedOverlapsWork;
    options.pairs_per_group = in.pairs_per_group;
    const PartOverlaps found = shape::find_part_overlaps(parts, options);

    Answer answer{*ctx.library(), in, parts, found, {}};
    answer.note_left_out();
    cd::PropertyBag &out = *ctx.outputs();
    CDCC_TRY(out.set("notCompared", answer.not_compared()));
    CDCC_TRY(out.set("groups", answer.groups()));
    CDCC_TRY(out.set("undecided", answer.rest(&PartOverlaps::Rest::undecided, "undecided")));
    CDCC_TRY(out.set("skipped", answer.rest(&PartOverlaps::Rest::skipped, "skipped")));
    answer.note_tables();
    answer.note_the_rest();
    return out.set("notes", PropValue::ofList(std::move(answer.notes)));
  }
  /* coredcc wants these of every command. NoUndo keeps this one out of the history. */
  void undo(cd::Context &) {}
  uint64_t byteSize() const
  {
    return sizeof(*this);
  }
  void discard() {}

  static cd::lbt::Struct<GeneratedOverlaps> *defineBindings()
  {
    auto *st =
        new cd::lbt::Struct<GeneratedOverlaps>("ubertopo::dcc::GeneratedOverlaps", sizeof(GeneratedOverlaps));
    BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, byteSize, MARGS());
    BIND_STRUCT_METHOD(st, discard, MARGS());
    return st;
  }
};

/* ---- what the catalog says ---- */

using Defs = litestl::util::Vector<PropertyDef>;

PropertyDef pointer_field(const char *name, const char *what)
{
  return PropertyDef::pointerProp(name, cd::StructId()).access(cd::PropAccess::Optional).description(what);
}
PropertyDef text_field(const char *name, const char *what)
{
  return PropertyDef::stringProp(name).description(what);
}
PropertyDef count_field(const char *name, const char *what)
{
  return PropertyDef::intProp(name).description(what);
}
PropertyDef text_list(const char *name, const char *item)
{
  return PropertyDef::listProp(name, PropertyDef::stringProp(item));
}

/** The fields of one side. The other side's say only which side they are of. */
void add_table_defs(Defs &out, bool b)
{
  out.append(pointer_field(b ? "objectB" : "objectA", b ? "As objectA, of the other side" : "An object"));
  out.append(text_field(b ? "nameB" : "nameA", b ? "The name of objectB" : "The name of objectA"));
  out.append(text_field(b ? "tableB" : "tableA",
                        b ? "A table of parts in objectB. Can be the same table" : "A table of parts in objectA"));
}
void add_side_defs(Defs &out, bool b)
{
  add_table_defs(out, b);
  out.append(text_list(b ? "materialsB" : "materialsA", "material")
                 .description(b ? "As materialsA, of tableB's parts"
                                : "The materials of tableA's faces that parts of tableB go through. Empty: none is "
                                  "crossed. A name can be empty if the face has no material"));
  out.append(count_field(b ? "partsB" : "partsA", b ? "How many parts of tableB overlap here"
                                                    : "How many parts of tableA overlap here"));
  out.append(count_field(b ? "allPartsB" : "allPartsA",
                         b ? "How many parts tableB has" : "How many parts tableA has"));
  out.append(count_field(b ? "insideB" : "insideA",
                         b ? "As insideA, of partsB"
                           : "How many of partsA stand wholly inside the other part, such as a chair in a room. "
                             "Absent: none")
                 .access(cd::PropAccess::Optional));
}
PropertyDef pair_def()
{
  const auto key = [](const char *name, const char *what) {
    return text_field(name, what).access(cd::PropAccess::Optional);
  };
  Defs f;
  f.append(key("rowKeyA", "The key of the table row that made the part of tableA. Absent: it has none"));
  f.append(key("copyRowKeyA", "The key of the row on which the copy stands that the part belongs to, such as the "
                              "building of a wall. Absent: it has none"));
  f.append(key("rowKeyB", "As rowKeyA, of the part of tableB"));
  f.append(key("copyRowKeyB", "As copyRowKeyA, of the part of tableB"));
  f.append(PropertyDef::floatProp("ballDiameter")
               .description("The widest ball found inside both parts, in metres. It isn't how far to move one"));
  f.append(PropertyDef::vecProp("point", 3).description("A point in both parts, in the world"));
  return PropertyDef::structProp("pair", std::move(f));
}
PropertyDef groups_def()
{
  Defs f;
  add_side_defs(f, false);
  add_side_defs(f, true);
  f.append(count_field("pairCount", "How many pairs of parts overlap"));
  f.append(PropertyDef::floatProp("ballDiameter")
               .description("The widest ball found inside both parts of a pair, in metres"));
  f.append(PropertyDef::listProp("pairs", pair_def())
               .description("The pairs with the widest balls, at most pairsPerGroup"));
  return PropertyDef::listProp("groups", PropertyDef::structProp("group", std::move(f)))
      .description("One entry for two tables and the materials that are crossed. Those in which few of a table's parts "
                   "overlap come first (1 of 6 lamps), as they are the likely mistakes. Those with all parts come last "
                   "(95 of 95 posts), as they are likely meant");
}
PropertyDef rest_def(const char *name, const char *what)
{
  Defs f;
  add_table_defs(f, false);
  add_table_defs(f, true);
  f.append(count_field("pairCount", "How many pairs of parts"));
  return PropertyDef::listProp(name, PropertyDef::structProp("tables", std::move(f))).description(what);
}

} // namespace

cd::Status register_generated_overlaps(cd::Runtime &rt)
{
  using cd::PropAccess;
  Defs block;
  block.append(pointer_field("object", "The object"));
  block.append(text_field("name", "Its name"));
  block.append(text_field("reason", "Why it wasn't compared"));

  cd::CommandDef def(kGeneratedOverlapsCommand);
  def.uiName("Overlaps of generated parts")
      .description("Lists generated parts that stand in each other, such as a lamp in a wall, in all objects of the "
                   "scene and within each. Call it after moving something. The list also has overlaps that are meant, "
                   "such as posts in the ground: you decide which are mistakes. It doesn't run the graph: a block that "
                   "isn't up to date is in notCompared, so look there first. A body counts as solid with its rooms. It "
                   "can't find: objects that aren't generated, wires, parts that enclose nothing (see notes), parts "
                   "that only touch, or parts that stand in the air or are missing. Changes nothing")
      .flags(cd::CommandFlags::NoUndo)
      .input(PropertyDef::listProp("objects",
                                   PropertyDef::pointerProp("object", cd::StructId()).access(PropAccess::Optional))
                 .defaultValue(PropValue::ofList({}))
                 .description("Only overlaps with a part of one of these objects. Empty: all objects of the scene, "
                              "hidden ones too")
                 .access(PropAccess::NotRemembered))
      .input(text_list("leaveOut", "table")
                 .defaultValue(PropValue::ofList({}))
                 .description("Names of tables to leave out, such as trees. This also hides mistakes with them")
                 .access(PropAccess::NotRemembered))
      .input(PropertyDef::floatProp("tolerance")
                 .defaultValue(PropValue::ofFloat(0.001))
                 .description("Ignore overlaps in which no ball wider than this fits, in metres")
                 .access(PropAccess::NotRemembered))
      .input(PropertyDef::intProp("pairsPerGroup")
                 .range(0, 100)
                 .defaultValue(PropValue::ofInt(3))
                 .description("How many pairs each group names")
                 .access(PropAccess::NotRemembered))
      .output(PropertyDef::listProp("notCompared", PropertyDef::structProp("block", std::move(block)))
                  .description("Objects whose parts weren't compared, and why. If this isn't empty, the list of groups "
                               "isn't complete"))
      .output(groups_def())
      .output(rest_def("undecided", "Pairs of parts that were given up without an answer. A larger tolerance can help"))
      .output(rest_def("skipped", "Pairs of parts that weren't compared because the call reached its limit of work. "
                                  "Give objects or leaveOut to compare fewer"))
      .output(text_list("notes", "note")
                  .description("What was left out: by leaveOut, wires, and parts that enclose nothing"));
  return cd::addNativeCommand<GeneratedOverlaps>(rt, std::move(def)).status();
}

} // namespace ubertopo::dcc
