/* scene_cost <program.py> lox loy loz hix hiy hiz cell meters_per_unit threads : times and memory of the ways to show and query an implicit model */
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>
#include "litestl/io/bytes.h"
#include "ubertopo/implicit/eval/evaluator.h"
#include "ubertopo/implicit/lang/read.h"
#include "ubertopo/implicit/mesh/mesher.h"
#include "ubertopo/proc/run/op_call.h"
#include "ubertopo/proc/run/run.h"
#include "ubertopo/shape/all_ops.h"
#include "ubertopo/shape/draw/body_search.h"
#include "ubertopo/shape/draw/placed_mesh.h"
#include "ubertopo/shape/implicit/implicit_body.h"
#include "ubertopo/topo/io.h"
#include "ubertopo/topo/query/clearance.h"
#include "ubertopo/topo/query/shape.h"
#include "ubertopo/topo/query/thickness.h"
using namespace ubertopo;
using namespace ubertopo::implicit;
using litestl::math::double3;
using Clock = std::chrono::steady_clock;
static double since(Clock::time_point t) { return std::chrono::duration<double>(Clock::now() - t).count(); }

static std::string g_text;
static MeshOptions g_options;
static MeshReport g_report;
static double g_read = 0, g_mesh = 0, g_body = 0;
static int g_calls = 0;

static bool make(const std::string &text, shape::Body &body, MeshReport &report)
{
  auto t = Clock::now();
  ModelText made; ReadFault fault; Model model;
  if (!read_model(text, {.overlap = g_options.cell * 1e-6}, made, fault) || model.build(made.formula)) { printf("refused %s\n", fault.text.c_str()); return false; }
  g_read = since(t); t = Clock::now();
  TriangleMesh mesh; Pieces pieces; MeshFault bad;
  if (!make_mesh(model, g_options, mesh, pieces, report, bad)) { printf("refused %s\n", bad.message()); return false; }
  g_mesh = since(t); t = Clock::now();
  shape::ImplicitBodyNames names; names.whole = {"model", "stone"};
  std::vector<shape::PartNames> parts;
  for (const PartText &p : made.parts) parts.push_back({p.name, p.material});
  names.parts = {parts.data(), parts.size()};
  shape::ImplicitBodyFault refused;
  const bool ok = shape::body_of_mesh(mesh, pieces, names, false, g_options.meters_per_unit, body, refused);
  g_body = since(t);
  return ok;
}
static void op_fn(proc::OpCall &call)
{
  g_calls++;
  shape::Body body; MeshReport report;
  const proc::string &s = call.param(0).s;
  if (!make(std::string(s.c_str(), s.size()), body, report)) { call.fail("refused"); return; }
  /* body_of_mesh() makes its own ids, which a run refuses. So each gets one from make_id(), by a renamed copy */
  const auto t = Clock::now(); const auto fns = shape::body_fns(); proc::ObjectPtr made = proc::make_object(std::move(body));
  proc::IdList ids; fns.ids(*made, ids); proc::IdMap map; proc::string why; map.reserve(ids.elements.size() + 16);
  for (const auto &id : ids.elements) map.set(id, call.make_id(id));
  for (const auto &id : ids.mentions) if (map(id) == id) map.set(id, call.make_id(id));
  proc::ObjectPtr renamed = fns.rename(*made, map, why); if (!renamed) { call.fail(why); return; }
  printf("op_rename_s %.3f ids %zu\n", since(t), size_t(map.size()));
  call.give(0, renamed);
}

/* ---- the implicit tree ---- */
struct TreeNode { Box box; int child[8]; std::unique_ptr<Graph> graph; bool leaf = false; };
struct Tree {
  std::vector<TreeNode> nodes; double least; size_t leaves = 0; double bytes = 0; int64_t bounds = 0;
  int add(Evaluator &e, const Graph &g, const Box &b)
  {
    bounds++;
    if (!e.bound(g, b).has_zero()) return -1;
    auto own = std::make_unique<Graph>(); e.shorten(*own);
    const int at = int(nodes.size()); nodes.emplace_back(); nodes[at].box = b;
    if (b.hi[0] - b.lo[0] <= least * 1.0001) {
      leaves++; nodes[at].leaf = true;
      /* as a tight copy would be */
      bytes += sizeof(Box) + 32 + sizeof(Graph) + own->nodes.size() * sizeof(GraphNode) + own->parts.size() * 4 + own->lists.size() * sizeof(PartList);
      nodes[at].graph = std::move(own); return at;
    }
    bytes += sizeof(Box) + 32;
    const double m[3] = {(b.lo[0] + b.hi[0]) / 2, (b.lo[1] + b.hi[1]) / 2, (b.lo[2] + b.hi[2]) / 2};
    for (int c = 0; c < 8; c++) {
      Box q; for (int i = 0; i < 3; i++) { q.lo[i] = c >> i & 1 ? m[i] : b.lo[i]; q.hi[i] = c >> i & 1 ? b.hi[i] : m[i]; }
      const int k = add(e, *own, q); nodes[at].child[c] = k;
    }
    return at;
  }
};
static bool slab(const double *lo, const double *hi, const double *o, const double *inv, double &t0, double &t1)
{
  for (int i = 0; i < 3; i++) {
    double a = (lo[i] - o[i]) * inv[i], b = (hi[i] - o[i]) * inv[i]; if (a > b) std::swap(a, b);
    t0 = std::max(t0, a); t1 = std::min(t1, b);
  }
  return t0 <= t1;
}
static int64_t g_samples = 0;
struct Caster {
  const Tree &tree; Evaluator &e; double step;
  double in_leaf(const TreeNode &n, const double *o, const double *d, double t0, double t1)
  {
    double x[64], y[64], z[64], v[64];
    const int count = std::clamp(int(std::ceil((t1 - t0) / step)) + 1, 2, 64);
    const auto eval = [&](double a, double b, int c) {
      for (int i = 0; i < c; i++) { const double t = a + (b - a) * i / (c - 1);
        x[i] = std::clamp(o[0] + t * d[0], n.box.lo[0], n.box.hi[0]); y[i] = std::clamp(o[1] + t * d[1], n.box.lo[1], n.box.hi[1]); z[i] = std::clamp(o[2] + t * d[2], n.box.lo[2], n.box.hi[2]); }
      e.values(*n.graph, x, y, z, c, v); g_samples += c; };
    eval(t0, t1, count);
    if (v[0] <= 0) return t0;
    for (int i = 1; i < count; i++) if (v[i] <= 0) {
      double a = t0 + (t1 - t0) * (i - 1) / (count - 1), b = t0 + (t1 - t0) * i / (count - 1);
      for (int r = 0; r < 3; r++) { eval(a, b, 9); int k = 1; while (k < 8 && v[k] > 0) k++; const double w = (b - a) / 8; b = a + w * k; a = b - w; }
      return (a + b) / 2;
    }
    return -1;
  }
  double cast(const double *o, const double *d)
  {
    const double inv[3] = {1 / d[0], 1 / d[1], 1 / d[2]};
    struct Item { double t0, t1; int node; }; Item stack[256]; int n = 0;
    double t0 = 0, t1 = 1e300;
    if (tree.nodes.empty() || !slab(tree.nodes[0].box.lo, tree.nodes[0].box.hi, o, inv, t0, t1)) return -1;
    stack[n++] = {t0, t1, 0};
    while (n) {
      const Item it = stack[--n]; const TreeNode &node = tree.nodes[it.node];
      if (node.leaf) { const double t = in_leaf(node, o, d, it.t0, it.t1); if (t >= 0) return t; continue; }
      Item found[8]; int m = 0;
      for (int c = 0; c < 8; c++) if (node.child[c] >= 0) { double a = 0, b = 1e300; const TreeNode &q = tree.nodes[node.child[c]]; if (slab(q.box.lo, q.box.hi, o, inv, a, b)) found[m++] = {a, b, node.child[c]}; }
      std::sort(found, found + m, [](const Item &a, const Item &b) { return a.t0 > b.t0; });
      for (int i = 0; i < m; i++) stack[n++] = found[i];
    }
    return -1;
  }
};
static double mesh_cast(const shape::BodySearch &s, const double *o, const double *d)
{
  const double inv[3] = {1 / d[0], 1 / d[1], 1 / d[2]}; double best = 1e300; const double3 O(o[0], o[1], o[2]), D(d[0], d[1], d[2]);
  s.for_each_triangle([&](const spatial::Box &b) { double a = 0, c = best; return slab(b.lo, b.hi, o, inv, a, c); },
    [&](uint32_t, const double3 (&p)[3]) {
      const double3 e1 = p[1] - p[0], e2 = p[2] - p[0], h = D.cross(e2); const double det = e1.dot(h); if (det == 0) return;
      const double3 w = O - p[0]; const double u = w.dot(h) / det; if (u < 0 || u > 1) return;
      const double3 q = w.cross(e1); const double v = D.dot(q) / det; if (v < 0 || u + v > 1) return;
      const double t = e2.dot(q) / det; if (t >= 0 && t < best) best = t; });
  return best < 1e299 ? best : -1;
}

int main(int argc, char **argv)
{
  if (argc != 11) return 2;
  FILE *f = fopen(argv[1], "rb"); char part[4096]; while (const size_t n = fread(part, 1, sizeof part, f)) g_text.append(part, n); fclose(f);
  for (int i = 0; i < 3; i++) { g_options.lo[i] = atof(argv[2 + i]); g_options.hi[i] = atof(argv[5 + i]); }
  g_options.cell = atof(argv[8]); g_options.meters_per_unit = atof(argv[9]); g_options.threads = atoi(argv[10]); g_options.most_triangles = 20'000'000;
  const double cell = g_options.cell;
  shape::Body body;
  if (!make(g_text, body, g_report)) return 1;
  printf("text_bytes %zu\ntriangles %u\nread_s %.4f\nmesh_s %.3f\nbody_s %.3f\n", g_text.size(), unsigned(body.k.faces.live_count()), g_read, g_mesh, g_body);
  { MeshReport r; shape::Body b; g_options.find_small = false; make(g_text, b, r); printf("mesh_without_small_s %.3f\n", g_mesh); g_options.find_small = true; }
  const auto fns = shape::body_fns();
  printf("body_MB %.1f\n", fns.bytes(body) / 1e6);
  auto t = Clock::now();
  { litestl::io::ByteWriter w; const char *err = nullptr; topo::try_write(body.k, w, &err); printf("stream_MB %.1f\nstream_s %.3f\n", w.size() / 1e6, since(t)); }

  /* through the runner of graphs */
  const proc::ObjectPtr shared = proc::make_object(std::move(body));
  const shape::Body &B = static_cast<const shape::Body &>(*shared);
  {
    proc::OpTable table; proc::string why; if (!shape::add_all_ops(table, why)) { printf("table %s\n", why.c_str()); return 1; }
    proc::OpDef op; op.name = "body.implicit"; op.fn = op_fn; op.outputs.append({"body", table.find_type(shape::kBodyType)});
    proc::ParamDef text; text.name = "text"; text.type = proc::kString; text.structural = true; text.default_value.type = proc::kString; op.params.append(text);
    const int index = table.add_op(op, why); if (index < 0) { printf("op %s\n", why.c_str()); return 1; }
    const auto run = [&](const char *name, const std::string &s, proc::Cache &cache) {
      proc::Program p; p.defs.resize(1); p.root = 0; auto &d = p.defs[0]; d.outs.append({1, table.find_type(shape::kBodyType), "body"});
      proc::Node n; n.id = 2; n.op = index; proc::Param q; q.index = 0; q.value.type = proc::kString; q.value.s = proc::make_string(s); n.params.append(q); d.nodes.append(n);
      d.results.append({1, proc::Source::node(2, 0)});
      proc::Layout layout; proc::Error error; proc::Limits limits;
      if (!proc::check(p, table, limits, layout, error)) { printf("check %s\n", error.message.c_str()); return; }
      proc::RunValues v; v.defs.resize(1); proc::RunResult r; proc::RunOptions o; o.each_output = true; const int before = g_calls; const auto t = Clock::now();
      const bool ok = proc::run(p, table, layout, v, proc::State(), cache, o, r);
      printf("%s_s %.3f calls %d ok %d cache_MB %.1f %s\n", name, since(t), g_calls - before, int(ok), cache.bytes() / 1e6, r.error.message.c_str());
    };
    proc::Cache cache; run("run_first", g_text, cache); run("run_again", g_text, cache); run("run_edited", g_text + "\n# a comment\n", cache); run("run_undone", g_text, cache);
  }
  { /* what the block draws, and the first pick */
    shape::PlacedMesh m; proc::string why; proc::Vector<shape::PlacedBody, 1> bodies; shape::PlacedBody one; one.body = shared; bodies.append(one);
    t = Clock::now(); const bool ok = shape::build_placed_mesh({bodies.data(), bodies.size()}, {}, m, why); printf("drawn_mesh_s %.3f ok %d\ndrawn_mesh_MB %.1f\n", since(t), int(ok), (m.bytes() - fns.bytes(B)) / 1e6);
  }
  shape::BodySearch search; t = Clock::now(); search.build(B); printf("pick_tree_s %.3f\npick_tree_MB %.1f\n", since(t), search.bytes() / 1e6);
  { /* analysis that exists */
    t = Clock::now(); topo::TessCache<geom::Lattice> tess; tess.build(B.k); const auto set = topo::surface_of_solid(topo::solid_of_occupancy(B.k, tess)); printf("surface_set_s %.3f\n", since(t));
    topo::FaceBvh<geom::Lattice> bvh; t = Clock::now(); bvh.build(B.k, tess); printf("bvh_s %.3f\n", since(t));
    topo::Placement a, b; b.m[0][3] = 1.7 * (g_options.hi[0] - g_options.lo[0]) * g_options.meters_per_unit;
    t = Clock::now(); const topo::Clearance c = topo::clearance(set, a, set, b, {}, &bvh, &bvh);
    printf("clearance_s %.3f distance %.5f low %.5f high %.5f gap_known %d\n", since(t), c.distance, c.low, c.high, int(c.gap_known));
  }
  /* the program's own tree */
  ModelText made; ReadFault fault; Model model; read_model(g_text, {.overlap = cell * 1e-6}, made, fault); (void)model.build(made.formula);
  Evaluator e(model); Tree tree; double side = 0; for (int i = 0; i < 3; i++) side = std::max(side, g_options.hi[i] - g_options.lo[i]);
  tree.least = 4 * cell; double top = tree.least; while (top < side) top *= 2;
  Box root; for (int i = 0; i < 3; i++) { const double m = (g_options.lo[i] + g_options.hi[i]) / 2; root.lo[i] = m - top / 2; root.hi[i] = m + top / 2; }
  t = Clock::now(); tree.add(e, model.graph(), root);
  double left = 0; for (const TreeNode &n : tree.nodes) if (n.leaf) left += double(n.graph->nodes.size());
  printf("program_nodes %zu\nfield_tree_s %.3f (1 thread)\nfield_tree_MB %.1f\nfield_leaves %zu\nnodes_per_leaf %.1f\n", model.graph().nodes.size(), since(t), tree.bytes / 1e6, tree.leaves, left / double(std::max<size_t>(1, tree.leaves)));
  /* rays: an oblique view and the front, orthographic, about 200 x 200 over the model's space */
  const double unit = 8192 * g_options.meters_per_unit; Caster caster{tree, e, cell / 2};
  double mid[3]; for (int i = 0; i < 3; i++) mid[i] = (g_options.lo[i] + g_options.hi[i]) / 2;
  const double dirs[2][3] = {{0.5773, 0.6123, -0.5401}, {0.0123, 0.9998, -0.0151}};
  double mt = 0, ft = 0; int64_t rays = 0, both = 0, only_mesh = 0, only_field = 0; std::vector<double> gap;
  for (const auto &d : dirs) {
    const double3 D(d[0], d[1], d[2]); double3 U = D.cross(double3(0, 0, 1)); U = U * (1 / std::sqrt(U.dot(U))); const double3 V = U.cross(D);
    std::vector<double> o, a, b; const int N = 200;
    for (int i = 0; i < N; i++) for (int j = 0; j < N; j++) for (int k = 0; k < 3; k++) o.push_back(mid[k] + ((i + .5) / N - .5) * side * U[k] + ((j + .5) / N - .5) * side * V[k] - 2 * side * d[k]);
    a.resize(N * N); b.resize(N * N);
    t = Clock::now(); for (int i = 0; i < N * N; i++) { const double p[3] = {o[3 * i] * unit, o[3 * i + 1] * unit, o[3 * i + 2] * unit}; const double h = mesh_cast(search, p, d); a[i] = h < 0 ? -1 : h / unit; } mt += since(t);
    t = Clock::now(); for (int i = 0; i < N * N; i++) b[i] = caster.cast(&o[3 * i], d); ft += since(t);
    for (int i = 0; i < N * N; i++) { rays++; if (a[i] >= 0 && b[i] >= 0) { both++; gap.push_back(std::fabs(a[i] - b[i]) / cell); } else if (a[i] >= 0) only_mesh++; else if (b[i] >= 0) only_field++; }
  }
  std::sort(gap.begin(), gap.end()); const auto q = [&](double p) { return gap.empty() ? 0 : gap[size_t(p * double(gap.size() - 1))]; }; size_t far = 0; for (double g : gap) far += g > 1;
  printf("rays %lld hits %lld\nmesh_us_per_ray %.2f\nfield_us_per_ray %.2f\nsamples_per_ray %.1f\n", (long long)rays, (long long)both, mt / rays * 1e6, ft / rays * 1e6, double(g_samples) / rays);
  printf("only_mesh %lld only_field %lld\ngap_cells median %.4f p99 %.3f over_1_cell %.3f%%\n", (long long)only_mesh, (long long)only_field, q(.5), q(.99), 100. * far / std::max<size_t>(1, gap.size()));
  return 0;
}
