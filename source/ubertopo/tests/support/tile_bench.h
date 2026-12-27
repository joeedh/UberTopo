#pragma once

/* Runs the proof graphs of plan 7 from their texts, without coredcc, and finds the surface under a point of what they
 * make. */

#include "placed_road.h"
#include "proc_run_times.h"
#include "proc_terrain_proof.h"

#include "ubertopo/proc/value/data_source.h"
#include "ubertopo/shape/draw/placed_mesh.h"

namespace ubertopo::test {

/** A graph's text with two more outputs, 101 and 102, which none of the files has: the ground without the road, and
 * the corridor. */
inline std::string with_parts(std::string text)
{
  const size_t root = text.find(" root\n");
  const size_t node = text.find("\n  node ", root) + 1;
  text.insert(node, "  out 101 body \"ground\"\n  out 102 corridor \"corridor\"\n");
  text.insert(text.rfind("end\n"), "  result 101 = " + std::to_string(int(tile::kGround)) +
                                       " body\n  result 102 = " + std::to_string(int(tile::kFit)) + " corridor\n");
  return text;
}

/** One of the graphs with the values of a file. */
struct TileBench : Bench {
  std::string root;

  /** @p values_of names the values, if they aren't the graph's own. @p parts: see with_parts(). */
  explicit TileBench(const std::string &graph, const std::string &values_of = "", bool parts = false,
                     const OpTable &ops = product_table())
  {
    table = &ops;
    options.tier = RunTier::Strict;
    const std::string text = read_file(graph + ".graph.txt");
    use(parts ? with_parts(text) : text);
    const std::string of = read_file((values_of.empty() ? graph : values_of) + ".values.txt");
    Error error;
    if (!read_values(of, program, *table, layout, hash_graph_text(text), Limits(), values, error)) {
      fprintf(stderr, "%s\n", error.describe().c_str());
      UT_CHECK(false);
      exit(1);
    }
    root = view(program.defs[program.root].label);
  }
  const OpDef &op_of(int64_t node) const
  {
    for (const Node &n : program.defs[program.root].nodes) {
      if (n.id == node && n.group < 0) {
        return *table->op(n.op);
      }
    }
    UT_CHECK(false);
    exit(1);
  }
  /** Another value for an input of an op in the root, by its name. */
  TileBench &give(int64_t node, std::string_view input, Value v)
  {
    const auto &inputs = op_of(node).inputs;
    for (int i = 0; i < int(inputs.size()); i++) {
      if (view(inputs[i].name) == input) {
        set(root.c_str(), node, std::move(v), ValueSlot::Kind::Input, i);
        return *this;
      }
    }
    UT_CHECK(false);
    return *this;
  }
  /** For an input of a group. */
  TileBench &give(int64_t node, int input, Value v)
  {
    set(root.c_str(), node, std::move(v), ValueSlot::Kind::Input, input);
    return *this;
  }
  /** For a parameter of an op, by its name. */
  TileBench &param(int64_t node, std::string_view name, Value v)
  {
    const auto &params = op_of(node).params;
    for (int i = 0; i < int(params.size()); i++) {
      if (view(params[i].name) == name) {
        set(root.c_str(), node, std::move(v), ValueSlot::Kind::Param, i);
        return *this;
      }
    }
    UT_CHECK(false);
    return *this;
  }
  TileBench &heights(const Heights &h)
  {
    return param(tile::kGrid, "heights", heights_value(h));
  }

  const Collection &rows(int output) const
  {
    return static_cast<const Collection &>(*r.outputs[output].object());
  }
  Placements placed(int output) const
  {
    Placements p;
    string why;
    if (!read_placements(rows(output), "items", PlacementRows::Instances, p, why)) {
      fprintf(stderr, "%s\n", why.c_str());
      UT_CHECK(false);
      exit(1);
    }
    return p;
  }
  /** The ground with the road. */
  ObjectPtr tile_body() const
  {
    return placed(tile::kTile).prototype(0).content().shared_object();
  }
  /** Only with the two more outputs, which are the last ones. */
  const Body &ground() const
  {
    return static_cast<const Body &>(*r.outputs[int(r.outputs.size()) - 2].object());
  }
  const Corridor &corridor() const
  {
    return static_cast<const Corridor &>(*r.outputs[int(r.outputs.size()) - 1].object());
  }
};

/** The triangles of one body, as a host draws them. */
inline shape::PlacedMesh mesh_of(ObjectPtr body)
{
  shape::PlacedBody one;
  one.body = std::move(body);
  shape::PlacedMesh mesh;
  string why;
  if (!shape::build_placed_mesh(std::span(&one, 1), shape::MeshLimits(), mesh, why)) {
    fprintf(stderr, "%s\n", why.c_str());
    UT_CHECK(false);
  }
  return mesh;
}

/** The highest triangle above or below a place: its height there and its material. */
struct OnTop {
  double z = -1e30;
  std::string material;
};
inline OnTop top_at(const shape::PlacedMesh &m, double x, double y)
{
  OnTop out;
  for (size_t p = 0; p < m.parts.size(); p++) {
    for (uint32_t i = m.parts[int(p)].first_index; i < m.index_end(p); i += 3) {
      const float *v[3];
      for (int c = 0; c < 3; c++) {
        v[c] = m.positions.data() + 3 * size_t(m.indices[int(i) + c]);
      }
      const auto area = [](const float *a, const float *b, double px, double py) {
        return (double(b[0]) - a[0]) * (py - a[1]) - (double(b[1]) - a[1]) * (px - a[0]);
      };
      const double w0 = area(v[1], v[2], x, y), w1 = area(v[2], v[0], x, y), w2 = area(v[0], v[1], x, y);
      const double all = w0 + w1 + w2;
      if (w0 < 0 || w1 < 0 || w2 < 0 || all <= 0) {
        continue;
      }
      const double z = (w0 * v[0][2] + w1 * v[1][2] + w2 * v[2][2]) / all;
      if (z > out.z) {
        out = {z, m.materials[int(m.parts[int(p)].material)].c_str()};
      }
    }
  }
  return out;
}

} // namespace ubertopo::test
