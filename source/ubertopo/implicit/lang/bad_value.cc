#include "ubertopo/implicit/lang/read.h"

#include <cmath>

#include "ubertopo/implicit/eval/evaluator.h"

namespace ubertopo::implicit {

int line_of_bad_value(const Model &model, const ModelText &text, const double (&at)[3])
{
  const util::Vector<GraphNode> &nodes = model.graph().nodes;
  if (nodes.size() == 0 || text.lines.size() < nodes.size()) {
    return 0;
  }
  util::Vector<double> values;
  values.resize(nodes.size());
  Evaluator evaluator(model);
  evaluator.all_values(model.graph(), &at[0], &at[1], &at[2], 1, values.data());

  const auto is_bad = [&](int32_t node) { return node >= 0 && !std::isfinite(values[node]); };
  int32_t node = int32_t(nodes.size()) - 1;
  if (!is_bad(node)) {
    return 0;
  }
  while (true) {
    const GraphNode &n = nodes[node];
    int32_t next = -1;
    if (n.op == Op::where && !is_bad(n.arg[0])) {
      /* The other branch can be bad without being the reason, as in np.where(r < 3, np.sqrt(9 - r**2), 0). */
      next = n.arg[values[n.arg[0]] != 0 ? 1 : 2];
    }
    else {
      for (int i = 0; i < 3 && next < 0; i++) {
        next = is_bad(n.arg[i]) ? n.arg[i] : -1;
      }
    }
    if (!is_bad(next)) {
      return text.lines[node];
    }
    node = next;
  }
}

} // namespace ubertopo::implicit
