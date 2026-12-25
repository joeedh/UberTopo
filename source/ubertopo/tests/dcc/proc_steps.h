#pragma once

/* What the graphs of the tests share when they are written as recipes (proc_author.h): lists with links in them, parts
 * with connectors, and nodes that get their ids one after another. */

#include "proc_author.h"

#include <array>

namespace {

/* ---- Lists and parts ---- */

/* An entry of a list, by field. An enum's literal is the name of its item. */
using Entry = std::vector<NamedArg>;

/* A list as an author gives it to a node: the entries up to the last one with a link are nodes in a
 * chain, and the others are the parameter. */
struct EntryList {
  std::vector<NamedArg> before; /* the input for the chain, or nothing */
  NamedValue rest;
};
/* @p first is the id of the first entry's node. The fields of enums must be parameters of `NAME.add`:
 * none of these lists has one in an entry with a link. */
inline EntryList entry_list(RecipeDef &d, int64_t first, const std::string &type, const char *param,
                            const std::vector<Entry> &entries, const char *input = "before")
{
  auto linked = [](const NamedArg &field) { return field.arg.kind != Arg::Kind::Literal; };
  size_t nodes = entries.size();
  while (nodes > 0 && std::none_of(entries[nodes - 1].begin(), entries[nodes - 1].end(), linked)) {
    nodes--;
  }
  EntryList out;
  for (size_t i = 0; i < nodes; i++) {
    std::vector<NamedArg> in = entries[i];
    if (i > 0) {
      in.push_back({"before", at(first + int64_t(i) - 1, "items")});
    }
    d.node(first + int64_t(i), (type + ".add").c_str(), in);
    out.before = {{input, at(first + int64_t(i), "items")}};
  }
  litestl::util::Vector<cd::PropValue> rest;
  for (size_t i = nodes; i < entries.size(); i++) {
    litestl::util::Vector<cd::PropValue::Field> fields;
    for (const NamedArg &f : entries[i]) {
      fields.append(cd::PropValue::Field{f.name.c_str(), f.arg.value});
    }
    rest.append(cd::PropValue::ofStruct(std::move(fields)));
  }
  out.rest = {param, cd::PropValue::ofList(std::move(rest))};
  return out;
}

inline std::vector<NamedArg> joined(std::vector<NamedArg> inputs, const std::vector<NamedArg> &more)
{
  inputs.insert(inputs.end(), more.begin(), more.end());
  return inputs;
}

/* An entry of proto.make's list of connectors. */
inline Entry connector(const char *name, const char *kind, const Arg &at, const Arg &x, const Arg &z)
{
  return {{"name", lit(name)}, {"kind", lit(kind)}, {"at", at}, {"x", x}, {"z", z}};
}
/* proto.make.body with its connectors. Those that have a link become nodes from @p first on. */
inline void make_part(RecipeDef &d, int64_t node, int64_t first, const Arg &body, const std::vector<Entry> &connectors)
{
  const EntryList list = entry_list(d, first, "connector", "connectors", connectors);
  d.node(node, "proto.make.body", joined({{"content", body}}, list.before), {list.rest});
}

/* ---- Nodes ---- */

/* Adds nodes to a definition, with ids from 101 up. */
struct Steps {
  RecipeDef &d;
  int64_t last = 100;

  Arg add(const char *op, const char *output, std::vector<NamedArg> inputs, std::vector<NamedValue> params = {})
  {
    d.node(++last, op, std::move(inputs), std::move(params));
    return at(last, output);
  }
  Arg get(const Arg &items, const char *name)
  {
    return add("attr.get", "values", {{"items", items}}, {text("name", name)});
  }
  Arg set(const Arg &items, const char *name, const Arg &values)
  {
    return add("attr.set", "items", {{"items", items}, {"values", values}}, {text("name", name)});
  }
  Arg is(const Arg &column, const Arg &value)
  {
    return add("column.is", "flags", {{"a", column}, {"text", value}});
  }
  Arg equal(const Arg &column, const Arg &number)
  {
    return add("column.compare", "flags", {{"a", column}, {"number", number}}, {text("op", "equal")});
  }
  Arg logic(const char *kind, const Arg &a, const Arg &b)
  {
    return add("logic", "flags", {{"a", a}, {"b", b}}, {text("kind", kind)});
  }
  /* The rows whose class is one of these. */
  Arg any(const Arg &classes, const std::vector<const char *> &names)
  {
    Arg out = is(classes, lit(names[0]));
    for (size_t i = 1; i < names.size(); i++) {
      out = logic("or", out, is(classes, lit(names[i])));
    }
    return out;
  }
  /* @p no and @p yes are the names of two inputs of select, and what they get. */
  Arg choose(const Arg &choice, const NamedArg &no, const NamedArg &yes)
  {
    return add("select", "values", {{"choice", choice}, no, yes});
  }
  /* Whether the number of the level of detail is above @p level. */
  Arg above(const Arg &detail, int level)
  {
    return add("math.compare", "flag", {{"a", detail}, {"b", lit(level)}}, {text("op", "greater")});
  }
  Arg detail(const Arg &flag, const Arg &no, const Arg &yes)
  {
    return add("switch.shape", "value", {{"choice", flag}, {"no", no}, {"yes", yes}});
  }
  static NamedValue text(const char *name, const char *v)
  {
    return {name, cd::PropValue::ofString(v)};
  }
};

struct ProofInput {
  int id;
  const char *name, *type;
  Arg value;
};
/* A node with the id @p id that runs @p group and gives it these values. The group gets its inputs from them too. */
inline void add_group(RecipeDef &d, int64_t id, RecipeDef &group, const std::vector<ProofInput> &inputs)
{
  std::vector<NamedArg> given;
  for (const ProofInput &in : inputs) {
    group.in(in.id, in.name, in.type);
    given.push_back({key(in.id), in.value});
  }
  d.group(id, group.name.c_str(), given);
}

} // namespace
