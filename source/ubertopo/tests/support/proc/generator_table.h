#pragma once

/* The ops that generators G2 (barriers and power lines) and G3 (terrain with a road) need, after
 * docs/design/procedural-generators.md, sections 3 and 4. Each has a signature and no function, so a graph
 * can be translated, checked and written, but not run. Plans 3 to 7 write the real ones. Those of proc/ itself
 * are real: math.*, switch.body and NAME.add.
 *
 * One line is an op: its name, inputs, outputs and parameters, as "name:type". A ? after an input says
 * that it may be none, a ! after a parameter that it is structural. An op that takes a list has it as a
 * parameter, and an input for the entries that come from nodes and stand before the parameter's. */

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

/* Values that only nodes make. The design's Coll is `coll`, one of its columns `column`. `lanes` is a list
 * that a graph builds node by node, as each lane has a list of widths (PD-014). */
inline constexpr const char *kOpaque[] = {"coll",  "column",  "profile", "curve",    "body", "proto",
                                          "place", "terrain", "section", "corridor", "lanes"};
inline constexpr const char *kConnector = "ref.connector";

struct EnumLine {
  const char *name;
  std::initializer_list<const char *> items;
};
inline const EnumLine kEnums[] = {
    {"math_op", {"add", "sub", "mul", "div"}},
    {"corner_style", {"mitre", "round"}},
    {"plane", {"xy", "yz", "zx"}},
    {"mate", {"fastened", "revolute", "slider"}},
    {"occupancy", {"solid", "empty"}},
    {"segment_kind", {"line", "clothoid", "arc"}},
};

/* A list type: its fields, and the one that is the key. */
struct ListLine {
  const char *name, *fields, *key;
};
inline const ListLine kLists[] = {
    {"corner", "at:vec2 key:int", "key"},
    {"rule", "tag:string state:occupancy", "tag"},
    {"segment", "kind:segment_kind extent:float start_radius:float end_radius:float key:int", "key"},
    {"grade", "station:float height:float curve:float", ""},
    {"width", "station:float width:float", ""},
};

inline const OpLine kOps[] = {
    /* stage 0 */
    {"vec.make2", "x:float y:float", "value:vec2", ""},
    {"vec.make3", "x:float y:float z:float", "value:vec3", ""},
    {"vec.split3", "value:vec3", "x:float y:float z:float", ""},
    {"series", "first:int count:int", "items:coll", ""},
    {"attr.get", "items:coll", "values:column", "name:string!"},
    {"attr.set", "items:coll values:column", "items:coll", "name:string!"},
    {"attr.join", "items:coll from:coll", "items:coll", "by:string! prefix:string!"},
    {"column.math", "a:column b:column", "values:column", "op:math_op!"},
    {"column.scale", "values:column factor:float offset:float", "values:column", ""},
    {"column.vec3", "x:column y:column z:column", "values:column", ""},
    {"column.compare", "a:column b:float", "flags:column", "op:compare_op!"},
    {"filter", "items:coll flags:column", "match:coll rest:coll", ""},
    {"resolve", "proto:proto name:string", "connector:ref.connector status:int", ""},
    /* stage 1 */
    {"body.empty", "", "body:body", ""},
    {"profile.make", "before:corner? closed:bool", "profile:profile", "corners:corner"},
    {"profile.from_curve", "curve:curve", "profile:profile", ""},
    {"extrude", "profile:profile levels:coll cap_bottom:bool cap_top:bool", "body:body", ""},
    {"body.tag", "body:body name:string value:float", "body:body", ""},
    {"body.merge", "a:body b:body", "body:body", ""},
    {"body.finish", "body:body before:rule?", "body:body", "rules:rule"},
    /* stage 2 */
    {"doc.path", "", "points:coll", "block:path"},
    {"curve.polyline", "points:coll closed:bool", "curve:curve", ""},
    {"curve.stations", "curve:curve spacing:float anchor:float corners:bool marks:coll?", "frames:coll", ""},
    {"sweep", "profile:profile curve:curve", "body:body", "corner:corner_style!"},
    {"revolve", "profile:profile segments:int", "body:body", ""},
    {"body.mirror", "body:body", "body:body", "plane:plane!"},
    {"proto.make", "body:body material:string", "proto:proto", ""},
    {"connector.add", "proto:proto name:string at:vec3 turn:vec4", "proto:proto", ""},
    {"place.at", "frames:coll proto:proto parent:place? heights:column?", "place:place", ""},
    {"place.mate", "part:place connector:ref.connector parent:place parent_connector:ref.connector offset:float",
     "place:place", "type:mate"},
    {"place.connectors", "place:place name:string", "frames:coll", ""},
    {"wire.span", "pairs:coll sag:float radius:float", "body:body", ""},
    {"body.realize", "place:place", "body:body", ""},
    /* stage 3 */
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
  UT_CHECK(proc::add_number_ops(t, why) && proc::add_compare_op(t, why));
  auto add_type = [&](const char *name, proc::TypeKind kind) {
    proc::TypeDef def;
    def.name = name;
    def.kind = kind;
    if (kind == proc::TypeKind::Snapshot) {
      def.row = "point";
      def.columns = 3;
    }
    check(t.add_type(def, why));
  };
  for (const char *name : kOpaque) {
    add_type(name, proc::TypeKind::Opaque);
  }
  add_type(kConnector, proc::TypeKind::Ref);
  add_type("path", proc::TypeKind::Snapshot);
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
  check(t.add_switch(t.find_type("body"), why));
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
