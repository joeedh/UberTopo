/* A question is a node together with the minus signs on the way to it from the root (even or odd), and whether the part
 * that was cut is asked for. So there are at most 4 for each node, however many ways lead to it. They are listed once,
 * then answered for a batch of points at a time, arguments first. */

#include "ubertopo/implicit/eval/owner.h"

#include <algorithm>

#include "ubertopo/implicit/eval/evaluator.h"

namespace ubertopo::implicit {

namespace {

constexpr int64_t kMostNumbers = 1 << 20; /* in one batch: values of all nodes, and as many answers */

struct Answer {
  int32_t part = -1;
  bool mixed = false; /* two different owners met on the way to this one */
};

struct Question {
  int32_t node;
  bool odd;      /* an odd number of minus signs */
  bool cut_part; /* asks for the part that was cut, so marks of tools don't count */
  /* Who answers for the operands: other questions, or 0 for nobody. */
  int32_t operand[3] = {0, 0, 0};
  int32_t if_cut[2] = {0, 0}; /* for operand i, if the other one decides and has no owner */
};

bool chooses(Op op)
{
  return op == Op::min || op == Op::max || op == Op::smooth_union || op == Op::where;
}

class Finder {
public:
  explicit Finder(const Model &model) : graph_(model.graph())
  {
    find_marks();
    list_questions();
  }
  /** 0 if no mark can own the surface. */
  int64_t question_count() const
  {
    return int64_t(order_.size());
  }

  /** @p values: those of all nodes at @p n points. */
  void answer(const double *values, int n)
  {
    answers_.resize<false>(questions_.size() * size_t(n));
    std::fill_n(answers_.data(), n, Answer()); /* nobody's */
    for (size_t i = order_.size(); i-- > 0;) {
      const Question &question = questions_[order_[i]];
      Answer *out = answers_.data() + size_t(order_[i]) * n;
      const Op op = graph_.nodes[question.node].op;
      if (op == Op::mark) {
        answer_mark(question, n, out);
      }
      else if (chooses(op)) {
        answer_choice(question, values, n, out);
      }
      else {
        answer_mix(question, n, out);
      }
    }
  }
  /** The root's answers. @p cut_part: the part that was cut there. */
  const Answer *root(bool cut_part, int n) const
  {
    return row(root_[cut_part], n);
  }

private:
  struct Operands {
    int first, count;
  };
  /** The arguments that can own the result. A condition and the size of a blend can't. */
  static Operands operands(Op op)
  {
    return op == Op::where ? Operands{1, 2} : op == Op::smooth_union ? Operands{0, 2} : Operands{0, argument_count(op)};
  }

  bool negative_constant(int32_t node) const
  {
    return graph_.nodes[node].op == Op::constant && graph_.nodes[node].value < 0;
  }
  bool minus_sign(const GraphNode &node, int argument) const
  {
    switch (node.op) {
      case Op::sub:
        return argument == 1;
      case Op::mul:
        return negative_constant(node.arg[1 - argument]);
      case Op::div:
        return argument == 0 && negative_constant(node.arg[1]);
      default:
        return false;
    }
  }

  void find_marks()
  {
    marked_.resize(graph_.nodes.size());
    for (size_t i = 0; i < marked_.size(); i++) {
      const GraphNode &node = graph_.nodes[i];
      const Operands in = operands(node.op);
      marked_[i] = node.op == Op::mark;
      for (int j = in.first; j < in.first + in.count; j++) {
        marked_[i] |= marked_[node.arg[j]];
      }
    }
  }

  int32_t ask(int32_t node, bool odd, bool cut_part)
  {
    if (!marked_[node]) {
      return 0;
    }
    int32_t &index = index_[4 * size_t(node) + 2 * odd + cut_part];
    if (index == 0) {
      index = int32_t(questions_.size());
      questions_.append({node, odd, cut_part});
    }
    return index;
  }

  void list_questions()
  {
    const int32_t root = int32_t(graph_.nodes.size()) - 1;
    questions_.append({-1, false, false}); /* nobody */
    if (root < 0 || !marked_[root]) {
      return;
    }
    index_.resize(4 * graph_.nodes.size());
    root_[0] = ask(root, false, false);
    root_[1] = ask(root, false, true);
    for (int32_t i = root; i >= 0; i--) {
      for (int kind = 0; kind < 4; kind++) {
        if (const int32_t index = index_[4 * size_t(i) + kind]) {
          order_.append(index);
          questions_[index] = ask_operands(questions_[index]);
        }
      }
    }
  }

  Question ask_operands(Question question)
  {
    const GraphNode &node = graph_.nodes[question.node];
    const Operands in = operands(node.op);
    const bool cut = node.op == Op::max ? !question.odd : (node.op == Op::min || node.op == Op::smooth_union) && question.odd;
    for (int i = 0; i < in.count; i++) {
      const int32_t argument = node.arg[in.first + i];
      const bool odd = question.odd != minus_sign(node, in.first + i);
      question.operand[i] = ask(argument, odd, question.cut_part);
      if (cut) {
        question.if_cut[i] = ask(argument, odd, true);
      }
    }
    return question;
  }

  const Answer *row(int32_t question, int n) const
  {
    return answers_.data() + size_t(question) * n;
  }

  void answer_mark(const Question &question, int n, Answer *out) const
  {
    const Answer *from = row(question.operand[0], n);
    const bool counts = !(question.cut_part && question.odd);
    const Answer own{counts ? int32_t(graph_.nodes[question.node].value) : -1, false};
    for (int i = 0; i < n; i++) {
      out[i] = from[i].part >= 0 ? from[i] : own;
    }
  }

  void answer_choice(const Question &question, const double *values, int n, Answer *out) const
  {
    const GraphNode &node = graph_.nodes[question.node];
    const auto values_of = [&](int argument) { return values + size_t(node.arg[argument]) * n; };
    const double *a = values_of(0), *b = values_of(1);
    const Answer *operand[2] = {row(question.operand[0], n), row(question.operand[1], n)};
    const Answer *if_cut[2] = {row(question.if_cut[0], n), row(question.if_cut[1], n)};
    const auto choose = [&](auto first_decides) {
      for (int i = 0; i < n; i++) {
        const int decides = first_decides(a[i], b[i]) ? 0 : 1;
        const Answer &answer = operand[decides][i];
        out[i] = answer.part >= 0 ? answer : if_cut[1 - decides][i];
      }
    };
    /* Not-a-number is false in a comparison, here as in the calculation of the value. */
    if (node.op == Op::where) {
      choose([](double condition, double) { return condition != 0; });
    }
    else if (node.op == Op::max) {
      choose([](double u, double v) { return u >= v; });
    }
    else {
      choose([](double u, double v) { return u <= v; });
    }
  }

  void answer_mix(const Question &question, int n, Answer *out) const
  {
    std::copy_n(row(question.operand[0], n), n, out);
    for (int j = 1; j < 3; j++) {
      if (question.operand[j] == 0) {
        continue;
      }
      const Answer *more = row(question.operand[j], n);
      for (int i = 0; i < n; i++) {
        if (out[i].part < 0) {
          out[i] = more[i];
        }
        else if (more[i].part >= 0) {
          out[i].mixed |= more[i].mixed || more[i].part != out[i].part;
        }
      }
    }
  }

  const Graph &graph_;
  util::Vector<uint8_t> marked_; /* for each node: whether it could have an owner */
  util::Vector<int32_t> index_;  /* for each node and kind: its question, or 0 */
  util::Vector<Question> questions_;
  int32_t root_[2] = {0, 0};
  util::Vector<int32_t> order_; /* a question comes before those that it asks */
  util::Vector<Answer> answers_;
};

} // namespace

int find_owners(const Model &model, const double *x, const double *y, const double *z, int count, int32_t *owner,
                const uint8_t *cut_off)
{
  std::fill_n(owner, count, -1);
  Finder finder(model);
  if (finder.question_count() == 0) {
    return -1;
  }
  const Graph &graph = model.graph();
  Evaluator evaluator(model);
  const int64_t nodes = int64_t(graph.nodes.size());
  const int batch = int(std::clamp<int64_t>(kMostNumbers / std::max(nodes, finder.question_count()), 1, Evaluator::kBatch));
  util::Vector<double> values;
  values.resize<false>(size_t(nodes) * batch);
  int first_mixed = -1;
  for (int first = 0; first < count; first += batch) {
    const int n = std::min(count - first, batch);
    evaluator.all_values(graph, x + first, y + first, z + first, n, values.data());
    finder.answer(values.data(), n);
    const Answer *answers[2] = {finder.root(false, n), finder.root(true, n)};
    for (int i = 0; i < n; i++) {
      const Answer &answer = answers[cut_off && cut_off[first + i]][i];
      owner[first + i] = answer.part;
      if (answer.mixed && first_mixed < 0) {
        first_mixed = first + i;
      }
    }
  }
  return first_mixed;
}

} // namespace ubertopo::implicit
