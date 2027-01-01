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

#include "ubertopo/proc/text/text.h"
#include "ubertopo/shape/body/body_curves.h"
#include "ubertopo/shape/units.h"

#include <algorithm>

#include <functional>
namespace ubertopo::shape {
std::function<ident::PersistentId(std::string_view, uint64_t)> g_make;

using namespace proc;
using ident::PersistentId;
using implicit::Pieces;
using implicit::TriangleMesh;

/* The id of a vertex, a triangle or a space. @p key is one of those in TriangleMesh. */
static PersistentId id_of(const ImplicitBodyNames &names, std::string_view what, uint64_t key)
{
  return g_make ? g_make(what, key) : ident::derive_generator(names.id, what, key);
}

/* One of the two texts of each part, for BodyParts: @p list gets those that are used, sorted and each once, and
 * @p number the place of each part's. The last part is the whole. */
static void number_texts(const Vector<const PartNames *> &parts, const Vector<uint8_t> &used,
                         string PartNames::*which, Vector<string, 1> &list, Vector<uint32_t> &number)
{
  Vector<std::string_view> sorted;
  for (int i = 0; i < int(parts.size()); i++) {
    if (used[i]) {
      sorted.append(view(parts[i]->*which));
    }
  }
  std::sort(sorted.begin(), sorted.end());
  const auto end = std::unique(sorted.begin(), sorted.end());
  for (auto it = sorted.begin(); it != end; ++it) {
    list.append(make_string(*it));
  }
  for (int i = 0; i < int(parts.size()); i++) {
    number.append(uint32_t(std::lower_bound(sorted.begin(), end, view(parts[i]->*which)) - sorted.begin()));
  }
}

/* The space inside each piece. */
static Vector<PersistentId> spaces_of(const TriangleMesh &mesh, const Pieces &pieces, const ImplicitBodyNames &names)
{
  Vector<uint64_t> smallest;
  for (int i = 0; i < int(pieces.list.size()); i++) {
    smallest.append(~uint64_t(0));
  }
  for (int i = 0; i < int(mesh.corners.size()); i++) {
    uint64_t &key = smallest[int(pieces.of_triangle[i / 3])];
    key = std::min(key, mesh.vertex_keys[int(mesh.corners[i])]);
  }
  Vector<PersistentId> spaces;
  for (const uint64_t key : smallest) {
    spaces.append(id_of(names, "space", key));
  }
  return spaces;
}

static BodyParts parts_of(const TriangleMesh &mesh, const Pieces &pieces, const ImplicitBodyNames &names)
{
  BodyParts out;
  const int triangles = int(mesh.triangle_count()), whole = int(names.parts.size());
  const auto part_of = [&](int triangle) { return mesh.owner[triangle] < 0 ? whole : int(mesh.owner[triangle]); };

  Vector<const PartNames *> parts;
  for (const PartNames &p : names.parts) {
    parts.append(&p);
  }
  parts.append(&names.whole);
  Vector<uint8_t> used;
  used.resize(parts.size());
  std::fill(used.begin(), used.end(), uint8_t(0));
  for (int t = 0; t < triangles; t++) {
    used[part_of(t)] = 1;
  }
  Vector<uint32_t> name, material;
  number_texts(parts, used, &PartNames::name, out.classes, name);
  number_texts(parts, used, &PartNames::material, out.materials, material);

  const Vector<PersistentId> spaces = spaces_of(mesh, pieces, names);
  for (int i = 0; i < int(spaces.size()); i++) {
    out.inside.append({spaces[i], pieces.list[i].solid ? topo::Occupancy::Solid : topo::Occupancy::Empty});
  }
  out.vertices.reserve_exact(mesh.vertices.size());
  for (int v = 0; v < int(mesh.vertices.size()); v++) {
    out.vertices.append({id_of(names, "vertex", mesh.vertex_keys[v]), mesh.vertices[v]});
  }
  out.faces.reserve_exact(size_t(triangles));
  out.loop_sizes.reserve_exact(size_t(triangles));
  for (int t = 0; t < triangles; t++) {
    const int piece = int(pieces.of_triangle[t]), around = pieces.list[piece].inside;
    const PersistentId inner = spaces[piece], outer = around < 0 ? ident::kNoId : spaces[around];
    BodyParts::Face face;
    face.id = id_of(names, "triangle", mesh.face_keys[t]);
    /* Fronts face away from the solid, so those of a hollow face its middle. */
    face.side[0] = pieces.list[piece].solid ? outer : inner;
    face.side[1] = pieces.list[piece].solid ? inner : outer;
    face.loops = 1;
    face.name = name[part_of(t)];
    face.material = material[part_of(t)];
    face.draw_key = ident::derive(ident::tag::ProcDraw, "triangle", mesh.face_keys[t]);
    out.faces.append(face);
    out.loop_sizes.append(3);
  }
  out.corners = mesh.corners;
  return out;
}

bool body_of_mesh_2(const TriangleMesh &mesh, const Pieces &pieces, const ImplicitBodyNames &names, bool full_check,
                  double meters_per_unit, Body &out, ImplicitBodyFault &fault)
{
  fault = {};
  const auto fail = [&](int triangle, const string &text) {
    fault.text = text;
    for (int a = 0; a < 3 && triangle >= 0; a++) {
      fault.at[a] = double(mesh.vertices[int(mesh.corners[3 * triangle])][a].raw) * kStep / meters_per_unit;
    }
    return false;
  };
  const int triangles = int(mesh.triangle_count());
  for (int t = 0; t < triangles; t++) {
    if (mesh.owner[t] >= int32_t(names.parts.size())) {
      return fail(t, "a part of the model has no name and no material");
    }
  }
  uint32_t bent = 0; /* always 0: triangles are flat */
  BodyFault refused;
  if (!build_body(parts_of(mesh, pieces, names), out, bent, refused)) {
    return fail(refused.faces.size() ? int(refused.faces[0]) : -1,
                refused.text.size() ? refused.text : string("the spaces of the body don't fit its faces"));
  }
  BodyIssue issue;
  if (full_check && !check_body(out, issue)) {
    int triangle = -1;
    for (int t = 0; t < triangles && triangle < 0 && issue.faces.size(); t++) {
      triangle = id_of(names, "triangle", mesh.face_keys[t]) == issue.faces[0] ? t : -1;
    }
    return fail(triangle, issue.text);
  }
  return true;
}

} // namespace

using namespace ubertopo::implicit;
using litestl::math::double3;
using Clock = std::chrono::steady_clock;
using namespace ubertopo;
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
  const bool ok = shape::body_of_mesh_2(mesh, pieces, names, false, g_options.meters_per_unit, body, refused);
  g_body = since(t);
  return ok;
}
static void op_fn(proc::OpCall &call)
{
  g_calls++;
  shape::Body body; MeshReport report; shape::g_make = [&](std::string_view w, uint64_t k) { return call.make_id(w, k); };
  const proc::string &s = call.param(0).s;
  if (!make(std::string(s.c_str(), s.size()), body, report)) { call.fail("refused"); return; }
  /* body_of_mesh() makes its own ids, which a run refuses. So each gets one from make_id(), by a renamed copy */
  shape::g_make = nullptr; call.give(0, proc::make_object(std::move(body))); return;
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
    proc::Cache cache; run("run_first", g_text, cache); run("run_again", g_text, cache); run("run_edited", g_text + "\n# a comment\n", cache); run("run_undone", g_text, cache); printf("parts of the last run: mesh %.3f body %.3f\n", g_mesh, g_body);
  }
  return 0;
}
