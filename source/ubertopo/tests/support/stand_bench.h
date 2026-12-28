#pragma once

/* Runs the proof graphs of plan 8 (proc_stand_proof.h) from their texts, with other outputs and changes. */

#include "proc_building_proof.h"
#include "proc_stand_proof.h"

namespace ubertopo::test {

inline std::string without_lines(const std::string &text, size_t from, const char *start)
{
  std::string out = text.substr(0, from);
  for (size_t at = from; at < text.size();) {
    const size_t end = text.find('\n', at) + 1;
    if (text.compare(at, strlen(start), start) != 0) {
      out.append(text, at, end - at);
    }
    at = end;
  }
  return out;
}

/** product_table() with the op `x.reverse`, which reverses the order of the rows. */
inline const OpTable &reverse_table()
{
  static const OpTable table = [] {
    OpTable t = product_table();
    OpDef op;
    op.name = "x.reverse";
    op.inputs.append(InputDef{"items", t.find_type(kCollType), false, Value()});
    op.outputs.append(OutputDef{"items", t.find_type(kCollType)});
    op.fn = detail::reverse_rows;
    op.tier = OpTier::Exact;
    string why;
    UT_CHECK(t.add_op(std::move(op), why) >= 0);
    return t;
  }();
  return table;
}

/** A graph with the values of a file and changes in its text. The root comes last in a text, so the lines before the
 * end belong to it. */
struct StandBench : Bench {
  struct Out {
    const char *type, *from;
  };
  struct Change {
    std::string from, to;
  };

  /** @p more_values go before the end, or before the grids. The values are those of @p values_name, or of @p name.
   * @p ops is another table than that of the product. */
  StandBench(const std::string &name, const std::vector<Out> &outs, const std::vector<Change> &changes = {},
            const std::string &more_nodes = "", const std::string &more_values = "",
            const std::string &values_name = "", const OpTable &ops = product_table())
  {
    table = &ops;
    options.tier = RunTier::Strict;
    std::string text = read_file(name + ".graph.txt");
    const Hash128 hash = hash_graph_text(text);
    const auto root = [&] { return text.find(" root\n") + 6; };
    if (!outs.empty()) {
      text = without_lines(without_lines(text, root(), "  out "), root(), "  result ");
      std::string first, last;
      for (size_t i = 0; i < outs.size(); i++) {
        const std::string id = std::to_string(i + 1);
        first += "  out " + id + " " + outs[i].type + " \"part " + id + "\"\n";
        last += "  result " + id + " = " + outs[i].from + "\n";
      }
      text.insert(root(), first);
      text.insert(text.rfind("end\n"), more_nodes + last);
    }
    for (const Change &c : changes) {
      text = replaced(text, c.from, c.to);
    }
    use(text);
    std::string numbers = read_file((values_name.empty() ? name : values_name) + ".values.txt");
    const size_t grids = numbers.find("\ngrid ");
    numbers.insert(grids == std::string::npos ? numbers.rfind("end\n") : grids + 1, more_values);
    Error error;
    if (!read_values(numbers, program, *table, layout, hash, Limits(), values, error)) {
      fprintf(stderr, "%s\n", error.describe().c_str());
      UT_CHECK(false);
      exit(1);
    }
  }

  void heights()
  {
    set(program.defs[program.root].label.c_str(), tile::kGrid, heights_value(stand_heights(), *table));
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
};

} // namespace ubertopo::test
