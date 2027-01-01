/* The values of a graph at a batch of points. A node's loop runs over the whole batch before the next node's, and has
 * no branches except in floor and the functions of detmath. */

#include <algorithm>
#include <cmath>
#include <cstring>

#include "litestl/math/detmath.h"
#include "ubertopo/implicit/eval/evaluator.h"
#include "ubertopo/implicit/eval/rounding.h"

namespace ubertopo::implicit {

namespace detmath = litestl::math::detmath;

namespace {

/* One cache line more than a batch. With 4096 bytes, the same place in all slots would be in the same set of the
 * cache. */
constexpr int kStride = Evaluator::kBatch + 8;

struct Operand {
  const double *p; /* null: the constant v */
  double v;
};

template <typename F> void unary(double *__restrict out, const double *__restrict a, int n, F f)
{
  for (int i = 0; i < n; i++) {
    out[i] = f(a[i]);
  }
}

template <typename F> void binary(double *__restrict out, const Operand &a, const Operand &b, int n, F f)
{
  const double *__restrict p = a.p;
  const double *__restrict q = b.p;
  const double u = a.v, v = b.v;
  if (p && q) {
    for (int i = 0; i < n; i++) {
      out[i] = f(p[i], q[i]);
    }
  }
  else if (p) {
    for (int i = 0; i < n; i++) {
      out[i] = f(p[i], v);
    }
  }
  else if (q) {
    for (int i = 0; i < n; i++) {
      out[i] = f(u, q[i]);
    }
  }
  else {
    std::fill(out, out + n, f(u, v));
  }
}

template <typename F>
void ternary(double *__restrict out, const double *__restrict a, const double *__restrict b, const double *__restrict c,
             int n, F f)
{
  for (int i = 0; i < n; i++) {
    out[i] = f(a[i], b[i], c[i]);
  }
}

void mod_loop(double *__restrict out, const double *__restrict a, double q, int n)
{
  double large = 0;
  for (int i = 0; i < n; i++) {
    const double t = a[i] / q;
    out[i] = mod_remainder(a[i], floor_small(t), q);
    large += std::fabs(t) < kMostQuotient ? 0.0 : 1.0;
  }
  if (large != 0) {
    for (int i = 0; i < n; i++) {
      if (!(std::fabs(a[i] / q) < kMostQuotient)) {
        out[i] = mod_large(a[i], q);
      }
    }
  }
}

} // namespace

Evaluator::Evaluator(const Model &model) : model_(model)
{
  const Graph &graph = model.graph();
  const size_t count = graph.nodes.size();
  pointers_.resize<false>(count);
  intervals_.reserve_exact(count);
  list_bounds_.reserve_exact(graph.lists.size());
  part_distances_.reserve_exact(graph.parts.size());
  needed_.reserve_exact(count);
  replaced_by_.reserve_exact(count);
  new_index_.reserve_exact(count);
  last_use_.reserve_exact(count);
  free_slots_.reserve_exact(count);

  /* A shorter graph never needs more slots than the whole one: a node that replaces another takes over its need. After
   * the slots come 3 for constants. */
  slot_capacity_ = graph.slot_count;
  slot_memory_.resize<false>(size_t(slot_capacity_ + 3) * kStride + 8);
  const uintptr_t address = reinterpret_cast<uintptr_t>(slot_memory_.data());
  slots_ = slot_memory_.data() + ((64 - address % 64) % 64) / sizeof(double);
}

void Evaluator::values(const Graph &graph, const double *x, const double *y, const double *z, int count, double *out)
{
  for (int first = 0; first < count; first += kBatch) {
    batch(graph, x + first, y + first, z + first, std::min(count - first, kBatch), out + first, nullptr);
  }
}

void Evaluator::all_values(const Graph &graph, const double *x, const double *y, const double *z, int count,
                           double *out)
{
  if (count <= kBatch) {
    batch(graph, x, y, z, count, nullptr, out);
    return;
  }
  /* each batch by itself, then moved to its place in the rows of all points */
  const size_t nodes = graph.nodes.size();
  util::Vector<double> part;
  part.resize<false>(nodes * kBatch);
  for (int first = 0; first < count; first += kBatch) {
    const int n = std::min(count - first, kBatch);
    batch(graph, x + first, y + first, z + first, n, nullptr, part.data());
    for (size_t i = 0; i < nodes; i++) {
      std::copy_n(part.data() + i * n, n, out + i * count + first);
    }
  }
}

void Evaluator::batch(const Graph &graph, const double *x, const double *y, const double *z, int n, double *out,
                      double *all)
{
  const GraphNode *nodes = graph.nodes.data();
  const int32_t count = int32_t(graph.nodes.size());
  const double **pointers = pointers_.data();

  const auto operand = [&](int32_t node) -> Operand { return {pointers[node], nodes[node].value}; };
  /* The values of argument j as an array, also if it is a constant. */
  const auto array = [&](const GraphNode &node, int j) -> const double * {
    const int32_t a = node.arg[j];
    if (pointers[a]) {
      return pointers[a];
    }
    double *constant = slots_ + size_t(slot_capacity_ + j) * kStride;
    std::fill(constant, constant + n, nodes[a].value);
    return constant;
  };

  for (int32_t i = 0; i < count; i++) {
    const GraphNode &node = nodes[i];
    double *to = all ? all + size_t(i) * n : i == count - 1 ? out : slots_ + size_t(node.slot) * kStride;
    if (node.op <= Op::constant) {
      const double *from = node.op == Op::x ? x : node.op == Op::y ? y : node.op == Op::z ? z : nullptr;
      pointers[i] = from;
      if (all || i == count - 1) {
        if (from) {
          std::copy(from, from + n, to);
        }
        else {
          std::fill(to, to + n, node.value);
        }
      }
      continue;
    }

    const auto two = [&](auto f) { binary(to, operand(node.arg[0]), operand(node.arg[1]), n, f); };
    const auto one = [&](auto f) { unary(to, array(node, 0), n, f); };
    const auto three = [&](auto f) { ternary(to, array(node, 0), array(node, 1), array(node, 2), n, f); };
    switch (node.op) {
      case Op::add:
        two([](double a, double b) { return a + b; });
        break;
      case Op::sub:
        two([](double a, double b) { return a - b; });
        break;
      case Op::mul:
        two([](double a, double b) { return a * b; });
        break;
      case Op::div:
        two([](double a, double b) { return a / b; });
        break;
      case Op::min:
        two([](double a, double b) { return smaller(a, b); });
        break;
      case Op::max:
        two([](double a, double b) { return larger(a, b); });
        break;
      case Op::less:
        two([](double a, double b) { return a < b ? 1.0 : 0.0; });
        break;
      case Op::less_equal:
        two([](double a, double b) { return a <= b ? 1.0 : 0.0; });
        break;
      case Op::both:
        two([](double a, double b) { return smaller(a, b); });
        break;
      case Op::either:
        two([](double a, double b) { return larger(a, b); });
        break;
      case Op::norm2:
        two([](double a, double b) { return std::sqrt(a * a + b * b); });
        break;
      case Op::atan2:
        two([](double a, double b) { return detmath::atan2(a, b); });
        break;
      case Op::abs:
        one([](double a) { return std::fabs(a); });
        break;
      case Op::floor:
        one([](double a) { return std::floor(a); });
        break;
      case Op::sqrt:
        one([](double a) { return std::sqrt(a); });
        break;
      case Op::sin:
        one([](double a) { return detmath::sin(a); });
        break;
      case Op::cos:
        one([](double a) { return detmath::cos(a); });
        break;
      case Op::exp:
        one([](double a) { return detmath::exp(a); });
        break;
      case Op::log:
        one([](double a) { return detmath::log(a); });
        break;
      case Op::pow: {
        const double exponent = node.value;
        one([exponent](double a) { return power(a, exponent); });
        break;
      }
      case Op::mod:
        mod_loop(to, array(node, 0), nodes[node.arg[1]].value, n);
        break;
      case Op::norm3:
        three([](double a, double b, double c) { return std::sqrt(a * a + b * b + c * c); });
        break;
      case Op::where:
        three([](double a, double b, double c) { return a != 0 ? b : c; });
        break;
      case Op::smooth_union:
        three([](double a, double b, double k) { return smooth_union(a, b, k); });
        break;
      case Op::mark:
        one([](double a) { return a; });
        break;

      case Op::sphere: {
        const double r = model_.shapes()[node.shape].number[0];
        three([r](double a, double b, double c) { return sphere_distance(r, a, b, c); });
        break;
      }
      case Op::ellipsoid:
        ellipsoid_distances(model_.shapes()[node.shape].number, array(node, 0), array(node, 1), array(node, 2), to, n);
        break;
      case Op::box: {
        const Shape shape = model_.shapes()[node.shape];
        three([&shape](double a, double b, double c) { return box_distance(shape.number, a, b, c); });
        break;
      }
      case Op::cylinder: {
        const Shape shape = model_.shapes()[node.shape];
        three([&shape](double a, double b, double c) { return cylinder_distance(shape.number, a, b, c); });
        break;
      }
      case Op::cone: {
        const Cone cone = model_.cones()[model_.shapes()[node.shape].first_part];
        three([&cone](double a, double b, double c) { return cone_distance(cone, a, b, c); });
        break;
      }
      case Op::sweep: {
        const PartList &list = graph.lists[node.list];
        const double *__restrict px = array(node, 0);
        const double *__restrict py = array(node, 1);
        const double *__restrict pz = array(node, 2);
        double *__restrict least = to;
        std::fill(least, least + n, std::numeric_limits<double>::infinity());
        for (int32_t part = 0; part < list.count; part++) {
          const Cone cone = model_.cones()[graph.parts[list.first + part]];
          for (int j = 0; j < n; j++) {
            least[j] = smaller(cone_distance(cone, px[j], py[j], pz[j]), least[j]);
          }
        }
        break;
      }
      case Op::extrude: {
        const PartList &list = graph.lists[node.list];
        const double *__restrict px = array(node, 0);
        const double *__restrict py = array(node, 1);
        const double *__restrict pz = array(node, 2);
        double *__restrict least = to;
        double side[kBatch];
        std::fill(least, least + n, std::numeric_limits<double>::infinity());
        std::fill(side, side + n, 1.0);
        for (int32_t part = 0; part < list.count; part++) {
          const Edge edge = model_.edges()[graph.parts[list.first + part]];
          for (int j = 0; j < n; j++) {
            least[j] = smaller(edge_distance2(edge, px[j], py[j]), least[j]);
          }
        }
        for (int32_t part = 0; part < list.inside_count; part++) {
          const Edge edge = model_.edges()[graph.parts[list.inside_first + part]];
          for (int j = 0; j < n; j++) {
            side[j] = crosses(edge, px[j], py[j]) ? -side[j] : side[j];
          }
        }
        const double height = model_.shapes()[node.shape].number[0];
        for (int j = 0; j < n; j++) {
          least[j] = extrude_distance(least[j], side[j], pz[j], height);
        }
        break;
      }
      case Op::x:
      case Op::y:
      case Op::z:
      case Op::constant:
        break;
    }
    pointers[i] = to;
  }
}

} // namespace ubertopo::implicit
