#pragma once

/* The ops that generator G3 (terrain with a road) needs, after docs/design/procedural-generators/nodes.md, sections 3
 * and 4. Each has a signature and no function, so a graph can be translated, checked and written, but not run. Plan 7
 * writes the real ones. Two have the names of real ops, but other inputs: curve.stations has to take a road's curve,
 * and body.finish has to know which regions are solid. The ops of proc/ are the real ones.
 *
 * One line is an op: its name, inputs, outputs and parameters, as "name:type". A ? after an input says
 * that it may be none, a ! after a parameter that it is structural. An op that takes a list has it as a
 * parameter, and an input for the entries that come from nodes and stand before the parameter's. */

#include "ubertopo/proc/nodes/collection_ops.h"
#include "ubertopo/proc/nodes/compare.h"
#include "ubertopo/proc/number_ops.h"
#include "ubertopo/proc/op_table.h"

#include "../../ut_test.h"

#include <string>
#include <string_view>

namespace ubertopo::proc_generators {

struct OpLine {
  const char *name, *inputs, *outputs, *params;
};

/* Values that only nodes make. `lanes` is a list that a graph builds node by node, as each lane has a list of
 * widths (PD-014). */
inline constexpr const char *kOpaque[] = {"curve", "body", "terrain", "section", "corridor", "lanes"};

struct EnumLine {
  const char *name;
  std::initializer_list<const char *> items;
};
inline const EnumLine kEnums[] = {
    {"occupancy", {"solid", "empty"}},
    {"segment_kind", {"line", "clothoid", "arc"}},
};

/* A list type: its fields, and the one that is the key. */
struct ListLine {
  const char *name, *fields, *key;
};
inline const ListLine kLists[] = {
    {"rule", "tag:string state:occupancy", "tag"},
    {"segment", "kind:segment_kind extent:float start_radius:float end_radius:float key:int", "key"},
    {"grade", "station:float height:float curve:float", ""},
    {"width", "station:float width:float", ""},
};

inline const OpLine kOps[] = {
    {"body.finish", "body:body before:rule?", "body:body", "rules:rule"},
    {"curve.stations", "curve:curve spacing:float anchor:float corners:bool marks:coll?", "frames:coll", ""},
    {"terrain.grid", "origin:vec3 spacing:float", "terrain:terrain", "samples:samples"},
    {"terrain.body", "terrain:terrain block:int", "body:body", ""},
    {"curve.alignment", "segments_before:segment? grades_before:grade? start:vec2 heading:float", "curve:curve",
     "segments:segment grades:grade"},
    {"road.lane", "before:lanes? key:string material:string widths_before:width? crossfall:float side:int",
     "lanes:lanes", "widths:width"},
    {"lanes.merge", "a:lanes b:lanes", "lanes:lanes", ""},
    {"road.section", "lanes:lanes", "section:section", ""},
    {"corridor.fit", "alignment:curve section:section terrain:terrain stations:coll cut:float fill:float limit:float?",
     "corridor:corridor", ""},
    {"corridor.place", "ground:body corridor:corridor", "body:body", ""},
};

/* The heights of G3's terrain at any size: the same in every program and on every machine. */
inline double terrain_height(int64_t row, int64_t column)
{
  return 100 + 0.25 * double((row * 7 + column * column) % 23);
}

/* The next "name:type" of a line, or false at its end. @p mark gets a ? or ! that follows. */
inline bool next_socket(std::string_view &line, const proc::OpTable &table, proc::string &name, proc::TypeId &type, char &mark)
{
  if (line.empty()) {
    return false;
  }
  std::string_view word = line.substr(0, line.find(' '));
  line.remove_prefix(word.size() < line.size() ? word.size() + 1 : line.size());
  mark = word.back() == '?' || word.back() == '!' ? word.back() : 0;
  word.remove_suffix(mark ? 1 : 0);
  const size_t colon = word.find(':');
  name = proc::string(std::string(word.substr(0, colon)).c_str());
  type = table.find_type(word.substr(colon + 1));
  if (type == proc::kNoType) {
    fprintf(stderr, "no type %s\n", std::string(word).c_str());
    UT_CHECK(false);
  }
  return true;
}

inline proc::OpTable make_table()
{
  proc::OpTable t;
  proc::string why;
  auto check = [&](int index) {
    if (index < 0) {
      fprintf(stderr, "%s\n", why.c_str());
      UT_CHECK(false);
    }
  };
  UT_CHECK(proc::add_number_ops(t, why) && proc::add_compare_op(t, why) && proc::add_collection_ops(t, why));
  auto add_type = [&](const char *name, proc::TypeKind kind) {
    proc::TypeDef def;
    def.name = name;
    def.kind = kind;
    check(t.add_type(def, why));
  };
  for (const char *name : kOpaque) {
    add_type(name, proc::TypeKind::Opaque);
  }
  add_type("samples", proc::TypeKind::Grid);
  for (const EnumLine &e : kEnums) {
    proc::TypeDef def;
    def.name = e.name;
    def.kind = proc::TypeKind::Enum;
    for (const char *item : e.items) {
      def.items.append(item);
    }
    check(t.add_type(def, why));
  }
  proc::string name;
  proc::TypeId type;
  char mark;
  for (const ListLine &line : kLists) {
    proc::ListDef def;
    def.name = line.name;
    def.key = line.key;
    for (std::string_view l = line.fields; next_socket(l, t, name, type, mark);) {
      def.fields.append(proc::FieldDef{name, type, proc::Value()});
    }
    check(t.add_list(def, why));
  }
  for (const OpLine &line : kOps) {
    proc::OpDef op;
    op.name = line.name;
    for (std::string_view l = line.inputs; next_socket(l, t, name, type, mark);) {
      op.inputs.append(proc::InputDef{name, type, mark == '?', proc::Value()});
    }
    for (std::string_view l = line.outputs; next_socket(l, t, name, type, mark);) {
      op.outputs.append(proc::OutputDef{name, type});
    }
    for (std::string_view l = line.params; next_socket(l, t, name, type, mark);) {
      op.params.append(proc::ParamDef{name, type, mark == '!', proc::Value()});
    }
    check(t.add_op(op, why));
  }
  return t;
}

} // namespace ubertopo::proc_generators
