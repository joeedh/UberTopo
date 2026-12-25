#pragma once

/* The line of poles of docs/plans/2026-12-24-placement-record/proof.md made in a document, node by node and without
 * reading any file. A node's id is 100 and its number in the plan's tables. */

#include "proc_spike_dcc.h"
#include "proc_steps.h"

#include "../support/proc_placement_proof.h"

namespace {

inline NamedValue text_param(const char *name, const char *v)
{
  return {name, cd::PropValue::ofString(v)};
}

inline Recipe proof_recipe()
{
  Recipe r("root");
  const Arg along = lit(1.0, 0.0, 0.0), left = lit(0.0, 1.0, 0.0), up = lit(0.0, 0.0, 1.0);
  const Arg down = lit(0.0, 0.0, -1.0), back = lit(-1.0, 0.0, 0.0);
  const auto box = [](RecipeDef &d, double x, double y, const Arg &z) {
    d.node(101, "body.box", {{"size_x", lit(x)}, {"size_y", lit(y)}, {"size_z", z}});
  };

  RecipeDef &pole = r.def("pole");
  pole.in(1, "height", "float");
  pole.out(2, "prototype", "proto");
  box(pole, 0.25, 0.25, from_in(1));
  pole.node(102, "math.sub", {{"a", from_in(1)}, {"b", lit(0.25)}});
  pole.node(103, "vec.make3", {{"x", lit(0.0)}, {"y", lit(0.125)}, {"z", at(102, "value")}});
  make_part(pole, 105, 104, at(101, "body"), {connector("seat", "arm", at(103, "value"), up, left)});
  pole.result(2, at(105, "prototype"));

  RecipeDef &arm = r.def("arm");
  arm.out(1, "prototype", "proto");
  box(arm, 2.5, 0.25, lit(0.25));
  make_part(arm, 102, 0, at(101, "body"),
            {connector("base", "base", lit(-1.25, 0.0625, 0.125), up, back),
             connector("inner", "insulator", lit(-0.5, 0.0, 0.25), along, up),
             connector("outer", "insulator", lit(1.0, 0.0, 0.25), along, up)});
  arm.result(1, at(102, "prototype"));

  RecipeDef &insulator = r.def("insulator");
  insulator.out(1, "prototype", "proto");
  box(insulator, 0.125, 0.125, lit(0.5));
  make_part(insulator, 102, 0, at(101, "body"),
            {connector("foot", "base", lit(0.0, 0.0, 0.0), along, down),
             connector("wire", "wire", lit(0.0, 0.0, 0.5), along, up)});
  insulator.result(1, at(102, "prototype"));

  RecipeDef &line = r.def("line");
  line.in(1, "types", "coll");
  line.in(2, "seed", "int");
  line.out(3, "poles", "coll");
  line.out(4, "arms", "coll");
  line.out(5, "insulators", "coll");
  const auto items = [](int row) { return at(100 + row, "items"); };
  const auto values = [](int row) { return at(100 + row, "values"); };
  const auto mate = [&](int row, int part, int parents, const char *own, double offset) {
    line.node(100 + row, "place.mate",
              {{"items", items(part)}, {"parents", items(parents)}, {"connector", lit(own)},
               {"parent_connector", lit("")}, {"offset", lit(offset)}},
              {text_param("type", "fastened")});
  };
  line.node(101, "test.stations", {{"count", lit(4)}, {"gap", lit(10.0)}, {"turn_at", lit(2)}});
  const std::vector<Entry> types = {{{"item", lit("timber")}, {"weight", lit(1.0)}},
                                    {{"item", lit("steel")}, {"weight", lit(1.0)}}};
  line.node(102, "random.pick", {{"items", items(1)}, {"seed", from_in(2)}},
            {text_param("name", "type"), entry_list(line, 0, "choice", "choices", types).rest});
  line.node(103, "column.lookup", {{"keys", values(2)}, {"from", from_in(1)}},
            {text_param("key", "name"), text_param("value", "prototype")});
  line.node(104, "attr.set", {{"items", items(1)}, {"values", values(3)}}, {text_param("name", "prototype")});
  line.node(105, "attr.get", {{"items", items(4)}}, {text_param("name", "number")});
  line.node(106, "column.compare", {{"a", values(5)}, {"number", lit(1.0)}}, {text_param("op", "equal")});
  line.node(107, "attr.set", {{"items", items(4)}, {"values", at(106, "flags")}}, {text_param("name", "mirrored")});
  line.node(108, "place.at", {{"frames", items(7)}, {"mirror", lit(true)}});
  line.node(109, "place.connectors", {{"items", items(8)}, {"name", lit("seat")}});
  line.group(110, "arm");
  line.node(111, "place.at", {{"frames", items(9)}, {"prototype", at(110, 1)}, {"mirror", lit(true)}});
  mate(12, 11, 8, "base", 0.125);
  line.node(113, "place.connectors", {{"items", items(12)}, {"name", lit("")}});
  line.node(114, "attr.get", {{"items", items(13)}}, {text_param("name", "connector_kind")});
  line.node(115, "column.is", {{"a", values(14)}, {"text", lit("insulator")}});
  line.node(116, "filter", {{"items", items(13)}, {"flags", at(115, "flags")}});
  line.group(117, "insulator");
  line.node(118, "place.at", {{"frames", at(116, "match")}, {"prototype", at(117, 1)}, {"mirror", lit(true)}});
  mate(19, 18, 12, "foot", 0.0625);
  line.result(3, items(8));
  line.result(4, items(12));
  line.result(5, items(19));

  RecipeDef &wires = r.def("wires");
  wires.in(1, "insulators", "coll");
  wires.out(2, "pairs", "coll");
  wires.node(101, "place.connectors", {{"items", from_in(1)}, {"name", lit("wire")}});
  wires.node(102, "attr.get", {{"items", items(1)}}, {text_param("name", "is_last")});
  wires.node(103, "filter", {{"items", items(1)}, {"flags", values(2)}});
  wires.node(104, "attr.join", {{"items", at(103, "rest")}, {"from", items(1)}},
             {text_param("by", "next"), text_param("prefix", "to_")});
  wires.result(2, items(4));

  RecipeDef &site = r.def("site");
  site.in(1, "types", "coll");
  site.in(2, "seed", "int");
  const char *const tables[] = {"poles", "arms", "insulators"};
  site.group(101, "line", {{key(1), from_in(1)}, {key(2), from_in(2)}});
  site.node(102, "frame.make", {{"at", lit(0.0, 50.0, 0.0)}, {"x", along}, {"z", up}});
  for (int i = 0; i < 3; i++) {
    site.out(3 + i, tables[i], "coll");
    site.node(103 + i, "place.move", {{"items", at(101, 3 + i)}, {"by", at(102, "frame")}, {"mirrored", lit(true)}});
    site.result(3 + i, items(3 + i));
  }
  site.out(6, "pairs", "coll");
  site.group(106, "wires", {{key(1), items(5)}});
  site.result(6, at(106, 2));

  RecipeDef &root = r.def("root");
  root.in(1, "seed", "int", lit(1));
  root.group(101, "pole", {{key(1), lit(8.0)}});
  root.group(102, "pole", {{key(1), lit(10.0)}});
  root.node(103, "proto.entry", {{"name", lit("timber")}, {"prototype", at(101, 2)}});
  root.node(104, "proto.entry", {{"before", items(3)}, {"name", lit("steel")}, {"prototype", at(102, 2)}});
  root.group(105, "line", {{key(1), items(4)}, {key(2), from_in(1)}});
  root.group(106, "wires", {{key(1), at(105, 5)}});
  root.group(107, "site", {{key(1), items(4)}, {key(2), from_in(1)}});
  for (int i = 0; i < 3; i++) {
    root.node(108 + i, "body.realize", {{"items", at(105, 3 + i)}});
  }
  root.node(111, "body.merge", {{"a", at(108, "body")}, {"b", at(109, "body")}});
  root.node(112, "body.merge", {{"a", at(111, "body")}, {"b", at(110, "body")}});
  const Arg results[] = {at(105, 3), at(105, 4), at(105, 5), at(106, 2), at(107, 3),
                         at(107, 4), at(107, 5), at(107, 6), at(112, "body")};
  for (int i = 0; i < ubertopo::test::kProofOutputs; i++) {
    root.out(2 + i, ubertopo::test::kProofNames[i], i == ubertopo::test::kProofBody ? "body" : "coll");
    root.result(2 + i, results[i]);
  }
  return r;
}

} // namespace
