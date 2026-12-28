#pragma once

/* Runs the graph data/proc/buildings.*: a table of buildings on flat ground, from one group that runs once for each row
 * (docs/plans/2026-12-28-small-site.md, stage 1). d1 is the group `building` of building.graph.txt with its prototype as
 * one more output, d2 makes one building from a row, and the root d3 has the table. */

#include "proc_building_proof.h"
#include "proc_graph_maker.h"

#include "ubertopo/proc/nodes/columns/text_ops.h"
#include "ubertopo/proc/nodes/place/points.h"

namespace ubertopo::test {

/** A row of the table: the corner of a rectangle, its sizes, and what differs inside. */
struct Lot {
  std::string key;
  double x = 0, y = 0;
  double width = 10, depth = 8, storeys = 2;
  /** Between the middles of two windows. */
  double spacing = 2.5;
};

/** @p count buildings in rows of 20. No two have the same width and depth. */
inline std::vector<Lot> many_lots(int count)
{
  std::vector<Lot> out;
  for (int i = 0; i < count; i++) {
    out.push_back({"b" + std::to_string(i), 30.0 * (i % 20), 30.0 * (i / 20), 8 + 0.5 * (i % 20), 7 + 0.25 * (i / 20),
                   1.0 + i % 4, 2 + 0.25 * (i % 5)});
  }
  return out;
}

/** The nodes of the root. */
namespace lots {
constexpr int64_t kPoints = 10, kWidths = 12, kDepths = 13, kStoreys = 14, kSpacings = 15, kGroup = 28;
constexpr int64_t kSeed = 2, kWallMaterial = 3; /* inputs of the group */
constexpr const char *kRoot = "d3";
} // namespace lots

struct BuildingsBench : Bench {
  /** With the values of the file, or without any for another text. */
  explicit BuildingsBench(const OpTable &ops = product_table(), const std::string &other_text = "")
  {
    table = &ops;
    options.tier = RunTier::Strict;
    const std::string text = read_file("buildings.graph.txt"), numbers = read_file("buildings.values.txt");
    use(other_text.empty() ? text : other_text);
    Error error;
    if (other_text.empty() &&
        !read_values(numbers, program, *table, layout, hash_graph_text(text), Limits(), values, error))
    {
      fprintf(stderr, "%s\n", error.describe().c_str());
      UT_CHECK(false);
      exit(1);
    }
  }

  void set_lots(const std::vector<Lot> &all)
  {
    const TypeId point = table->find_type(kPlacePointType), named = table->find_type(kTextNumberType);
    ListBuilder points(table->type(point)->list);
    for (const Lot &lot : all) {
      const Value v[4] = {text(lot.key), number(lot.x), number(lot.y), number(0)};
      points.append(v);
    }
    set(lots::kRoot, lots::kPoints, list_value(point, points.finish()));
    const std::pair<int64_t, double Lot::*> columns[] = {{lots::kWidths, &Lot::width},
                                                         {lots::kDepths, &Lot::depth},
                                                         {lots::kStoreys, &Lot::storeys},
                                                         {lots::kSpacings, &Lot::spacing}};
    for (const auto &[node, member] : columns) {
      ListBuilder numbers(table->type(named)->list);
      for (const Lot &lot : all) {
        const Value v[2] = {text(lot.key), number(lot.*member)};
        numbers.append(v);
      }
      set(lots::kRoot, node, list_value(named, numbers.finish()));
    }
  }
  void set_wall_material(const char *name)
  {
    set(lots::kRoot, lots::kGroup, text(name), ValueSlot::Kind::Input, lots::kWallMaterial);
  }
  void set_seed(int64_t seed)
  {
    set(lots::kRoot, lots::kGroup, whole(seed), ValueSlot::Kind::Input, lots::kSeed);
  }

  const Collection &items(int output = 0) const
  {
    return static_cast<const Collection &>(*r.outputs[output].object());
  }
  const Prototype &building(int row) const
  {
    return prototype_in(*items().find("prototype"), row);
  }
  const Body &body(int row) const
  {
    return static_cast<const Body &>(*building(row).content().object());
  }
  /** The hash of each building by its key. */
  std::map<std::string, Hash128> hashes() const
  {
    std::map<std::string, Hash128> out;
    for (int i = 0; i < items().size(); i++) {
      out[std::string(items().find("key")->text(i))] = building(i).hash();
    }
    return out;
  }
  /** Ops that make or finish bodies in this run. */
  int64_t bodies_made() const
  {
    return runs("extrude") + runs("face.openings") + runs("body.finish");
  }

private:
  static Value text(const std::string &s)
  {
    Value v;
    v.type = kString;
    v.s = s.c_str();
    return v;
  }
};

} // namespace ubertopo::test
