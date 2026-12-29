#pragma once

/* A gate with two leaves in a fence, made with the ops of the product (docs/plans/2026-12-28-small-site.md, stage 3).
 * One place.joint turns both leaves: the left one by the angle, and the right one by the same angle the other way.
 * The pales and the top rail of a leaf are attached to it, so they turn with it. */

#include "proc_placements.h"
#include "shape_bench.h"
#include "terrain_ground.h"

#include "ubertopo/proc/nodes/columns/text_ops.h"
#include "ubertopo/proc/nodes/place/points.h"

namespace ubertopo::test {

/** The outputs of the graph. */
namespace gate {
constexpr int kPosts = 0, kLeaves = 1, kPales = 2, kRails = 3, kFencePosts = 4, kFencePales = 5, kFenceRails = 6,
              kFence = 7, kOutputs = 8;
constexpr double kLeaf = 1.98; /**< The length of a leaf in metres. */
constexpr int kPalesOfLeaf = 8;
} // namespace gate

struct GateNodes {
  /** The node whose input `number` is the angle in degrees by which the gate is open. */
  int64_t open = 0;
  int64_t joint = 0;
};

/** A solid box whose lowest corner is at (0, 0, @p base), as a body. */
inline std::string add_box_body(DefMaker &d, std::array<double, 3> size, double base)
{
  const auto times = [&](const std::string &values, const char *op, double by) {
    return d.add("column.math", {{"a", values}, {"op", op}, {"number", number(by)}});
  };
  const std::string plan = d.add("profile.rect", {{"width", number(size[0])}, {"depth", number(size[1])}});
  const std::string storey = d.add("series", {{"first", whole(0)}, {"count", whole(1)}});
  const std::string height = times(times(get_column(d, storey, "number"), "mul", 0), "add", size[2]);
  const std::string shape = d.add(
      "extrude", {{"profile", plan}, {"storeys", set_column(d, storey, "height", height)}, {"base", number(base)}});
  Value solid, quick;
  solid.i = 1;
  return d.add("body.finish", {{"shape", shape}, {"inside", solid}, {"check", quick}});
}
/** The same box as a prototype. */
inline std::string add_box_part(DefMaker &d, std::array<double, 3> size, double base,
                                const std::vector<ConnectorEntry> &connectors)
{
  return d.add("proto.make.body", {{"content", add_box_body(d, size, base)},
                                   {"connectors", connector_list(connectors, product_table())}});
}

/** Adds the graph and its outputs to @p d, which has to have the ops of product_table(). */
inline GateNodes add_gate(DefMaker &d, double open)
{
  const OpTable &t = product_table();
  const auto numbers = [&](const std::string &keys, double left, double right) {
    const TypeId type = t.find_type(kTextNumberType);
    ListBuilder b(t.type(type)->list);
    const Value of_left[2] = {text_value("left"), number(left)}, of_right[2] = {text_value("right"), number(right)};
    b.append(of_left);
    b.append(of_right);
    return d.add("column.by_text", {{"keys", keys}, {"numbers", list_value(type, b.finish())}});
  };
  const auto points = [&](const std::vector<std::array<double, 3>> &places, const std::vector<const char *> &keys) {
    const TypeId type = t.find_type(kPlacePointType);
    ListBuilder b(t.type(type)->list);
    for (size_t i = 0; i < places.size(); i++) {
      const Value v[4] = {text_value(keys[i]), number(places[i][0]), number(places[i][1]), number(places[i][2])};
      b.append(v);
    }
    return d.add("place.points", {{"points", list_value(type, b.finish())}});
  };
  const auto node_of = [](const std::string &output) { return int64_t(std::stoll(output)); };

  /* a leaf lies along x from its hinge */
  std::vector<ConnectorEntry> on_leaf = {{"hinge", "hinge", {0, 0.03, 0.1}, {1, 0, 0}, {0, 0, -1}},
                                         {"rail", "rail", {0, 0.03, 1.2}}};
  static const char *const kNames[gate::kPalesOfLeaf] = {"p0", "p1", "p2", "p3", "p4", "p5", "p6", "p7"};
  for (int i = 0; i < gate::kPalesOfLeaf; i++) {
    on_leaf.push_back({kNames[i], "pale", {0.0975 + 0.255 * i, 0.03, 0.2}});
  }
  const std::string post = add_box_part(d, {0.2, 0.2, 1.5}, 0, {{"hinge", "hinge", {0.25, 0.1, 0.1}}});
  const std::string leaf = add_box_part(d, {gate::kLeaf, 0.06, 0.1}, 0.1, on_leaf);
  const std::string pale =
      add_box_part(d, {0.08, 0.03, 1}, 0, {{"foot", "foot", {0.04, 0.015, 0}, {1, 0, 0}, {0, 0, -1}}});

  /* the gate: from 0.25 m to 4.25 m */
  const std::string posts = add_instances(d, points({{0, 0, 0}, {4.5, 0.2, 180}}, {"left", "right"}), post);
  const std::string hung = add_instances(d, add_connectors(d, posts, "hinge"), leaf);
  const std::string keys = get_column(d, hung, "key");
  GateNodes nodes;
  const std::string angles =
      d.add("column.math", {{"a", numbers(keys, 1, -1)}, {"op", "mul"}, {"number", number(open)}});
  nodes.open = node_of(angles);
  const std::string leaves = d.add("place.joint", {{"items", hung},
                                                   {"parents", posts},
                                                   {"connector", text_value("hinge")},
                                                   {"type", "revolute"},
                                                   {"values", angles},
                                                   {"leasts", numbers(keys, 0, -100)},
                                                   {"mosts", numbers(keys, 100, 0)},
                                                   {"names", keys}});
  nodes.joint = node_of(leaves);

  /* the fence: two bays on each side, each with a post at the far end */
  const std::vector<std::array<double, 3>> bays = {{-4.16, 0.07, 0}, {-1.98, 0.07, 0}, {4.5, 0.07, 0}, {6.68, 0.07, 0}};
  const std::vector<std::array<double, 3>> ends = {{-4.36, 0, 0}, {-2.18, 0, 0}, {6.48, 0, 0}, {8.66, 0, 0}};
  const std::vector<const char *> names = {"w2", "w1", "e1", "e2"};
  const std::string fence = add_instances(d, points(bays, names), leaf);
  const std::string fence_posts = add_instances(d, points(ends, names), post);

  const auto add_on = [&](const std::string &items) {
    const std::string feet = add_filter(d, add_connectors(d, items), kConnectorKindColumn, "pale");
    const std::string pales = add_mate(d, add_instances(d, feet, pale), items, "foot");
    const std::string rail = add_mate(d, add_instances(d, add_connectors(d, items, "rail"), leaf), items, "hinge");
    return std::pair(pales, rail);
  };
  const auto on_gate = add_on(leaves), on_fence = add_on(fence);
  for (const std::string &items :
       {posts, leaves, on_gate.first, on_gate.second, fence_posts, on_fence.first, on_fence.second, fence})
  {
    d.out("coll", items);
  }
  return nodes;
}

} // namespace ubertopo::test
