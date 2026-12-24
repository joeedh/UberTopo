#pragma once

/* The ops that generators G2 (barriers and power lines) and G3 (terrain with a road) need, after
 * docs/design/procedural-generators.md, sections 3 and 4. Each has a signature and no function, so a graph
 * can be translated, checked and written, but not run. Plans 3 to 7 write the real ones.
 *
 * One line is an op: its name, inputs, outputs and parameters, as "name:type". A ? after an input says
 * that it may be none, a ! after a parameter that it is structural. */

#include "ubertopo/proc/number_ops.h"
#include "ubertopo/proc/op_table.h"

#include "../../ut_test.h"

#include <string>
#include <string_view>

namespace ubertopo::proc_generators {

struct OpLine {
  const char *name, *inputs, *outputs, *params;
};

/* Values that only nodes make. The design's Coll is `coll`, one of its columns `column`. The five after
 * `rules` are lists that the design has as one input and that a graph has to build node by node. */
inline constexpr const char *kOpaque[] = {"coll",  "column",  "profile", "curve",    "body",   "proto",
                                          "place", "terrain", "section", "corridor", "rules",  "corners",
                                          "segments", "grades", "widths", "lanes"};
inline constexpr const char *kConnector = "ref.connector";

struct EnumLine {
  const char *name;
  std::initializer_list<const char *> items;
};
inline const EnumLine kEnums[] = {
    {"math_op", {"add", "sub", "mul", "div"}},
    {"compare_op", {"less", "equal", "greater"}},
    {"corner", {"mitre", "round"}},
    {"plane", {"xy", "yz", "zx"}},
    {"mate", {"fastened", "revolute", "slider"}},
    {"occupancy", {"solid", "empty"}},
    {"segment", {"line", "clothoid", "arc"}},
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
    {"switch.body", "choice:bool yes:body? no:body?", "body:body", ""},
    /* stage 1 */
    {"profile.corner", "before:corners? at:vec2 key:int", "corners:corners", ""},
    {"profile.make", "corners:corners closed:bool", "profile:profile", ""},
    {"profile.from_curve", "curve:curve", "profile:profile", ""},
    {"extrude", "profile:profile levels:coll cap_bottom:bool cap_top:bool", "body:body", ""},
    {"body.tag", "body:body name:string value:float", "body:body", ""},
    {"body.merge", "a:body b:body", "body:body", ""},
    {"occupancy.rule", "before:rules? tag:string", "rules:rules", "state:occupancy"},
    {"body.finish", "body:body rules:rules?", "body:body", ""},
    /* stage 2 */
    {"doc.path", "", "points:coll", "block:path"},
    {"curve.polyline", "points:coll closed:bool", "curve:curve", ""},
    {"curve.stations", "curve:curve spacing:float anchor:float corners:bool marks:coll?", "frames:coll", ""},
    {"sweep", "profile:profile curve:curve", "body:body", "corner:corner!"},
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
    {"terrain.grid", "origin:vec3 spacing:float columns:int", "terrain:terrain", "samples:samples"},
    {"terrain.body", "terrain:terrain block:int", "body:body", ""},
    {"alignment.segment", "before:segments? extent:float start_radius:float end_radius:float key:int",
     "segments:segments", "kind:segment!"},
    {"alignment.grade", "before:grades? station:float height:float curve:float", "grades:grades", ""},
    {"curve.alignment", "segments:segments grades:grades start:vec2 heading:float", "curve:curve", ""},
    {"road.width", "before:widths? station:float width:float", "widths:widths", ""},
    {"road.lane", "before:lanes? key:string material:string widths:widths crossfall:float side:int", "lanes:lanes", ""},
    {"lanes.merge", "a:lanes b:lanes", "lanes:lanes", ""},
    {"road.section", "lanes:lanes", "section:section", ""},
    {"corridor.fit", "alignment:curve section:section terrain:terrain stations:coll cut:float fill:float limit:float?",
     "corridor:corridor", ""},
    {"corridor.place", "ground:body corridor:corridor", "body:body", ""},
};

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
  UT_CHECK(proc::add_number_ops(t, why));
  auto add_type = [&](const char *name, proc::TypeKind kind) {
    proc::TypeDef def;
    def.name = name;
    def.kind = kind;
    if (kind == proc::TypeKind::Snapshot) { /* a sample's row, its column and its height */
      def.row = std::string_view(name) == "path" ? "point" : "sample";
      def.columns = 3;
    }
    check(t.add_type(def, why));
  };
  for (const char *name : kOpaque) {
    add_type(name, proc::TypeKind::Opaque);
  }
  add_type(kConnector, proc::TypeKind::Ref);
  add_type("path", proc::TypeKind::Snapshot);
  add_type("samples", proc::TypeKind::Snapshot);
  for (const EnumLine &e : kEnums) {
    proc::TypeDef def;
    def.name = e.name;
    def.kind = proc::TypeKind::Enum;
    for (const char *item : e.items) {
      def.items.append(item);
    }
    check(t.add_type(def, why));
  }
  for (const OpLine &line : kOps) {
    proc::OpDef op;
    op.name = line.name;
    proc::string name;
    proc::TypeId type;
    char mark;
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
