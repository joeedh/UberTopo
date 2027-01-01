#include "ubertopo/dcc/proc/generators.h"

#include "ubertopo/shape/draw/partial_faces.h"

#include "coredcc/graph/provider.h"

#include <algorithm>
#include <atomic>
#include <chrono>

namespace ubertopo::dcc {

namespace cd = coredcc;
using Code = ProcError::Code;
using MeshPtr = std::shared_ptr<const shape::PlacedMesh>;
using proc::Hash128;
using proc::string;
using proc::Vector;

namespace {

/* One count for the process, so that a new Generators, or the same document loaded again, never gives a number that a
 * renderer knows from something else. 1 is that of a block that has never shown anything. */
double next_version()
{
  static std::atomic<uint64_t> last{1};
  return double(last.fetch_add(1, std::memory_order_relaxed) + 1);
}

/* Milliseconds since the last call. */
class Watch {
public:
  double lap()
  {
    const Clock::time_point now = Clock::now();
    const double ms = std::chrono::duration<double, std::milli>(now - last_).count();
    last_ = now;
    return ms;
  }

private:
  using Clock = std::chrono::steady_clock;
  Clock::time_point last_ = Clock::now();
};

/* The graph @p id and every group below it, and the blocks that parameters in them point to, each once. One that isn't
 * there is listed too: it can come back. */
void list_used(const cd::Library &lib, cd::BlockId id, Vector<UsedGraph> &out, Vector<UsedHeights, 1> &heights)
{
  Vector<cd::BlockId> open;
  const auto add = [&](cd::BlockId one) {
    /* a search is enough: a building has a handful of groups */
    if (!one.isNull() && std::find(open.begin(), open.end(), one) == open.end()) {
      open.append(one);
    }
  };
  add(id);
  for (size_t i = 0; i < open.size(); i++) {
    const UsedGraph used = used_graph(lib, open[i]);
    out.append(used);
    if (used.live) {
      cd::graphDefOf(lib, lib.find(used.id))->forEachNode([&](const cd::GraphNode &n) {
        add(n.group().target);
        for (const cd::NodeBlockRef &ref : n.blockRefs()) {
          const UsedHeights one = used_heights(lib, ref.cell.target);
          if (!one.id.isNull() && std::find(heights.begin(), heights.end(), one) == heights.end()) {
            heights.append(one);
          }
        }
      });
    }
  }
}

/* The outputs of the root that @p results has no value for. */
Vector<FailedOutput, 1> failures_of(const cd::Library &lib, const ProcOps &ops, const ProcGraph &graph,
                                    const proc::RunResult &results)
{
  Vector<FailedOutput, 1> out;
  const proc::Definition &root = graph.program.defs[graph.program.root];
  for (size_t i = 0; i < results.errors.size(); i++) {
    if (results.errors[i].code == proc::ErrorCode::None) {
      continue;
    }
    FailedOutput one;
    one.name = root.outs[i].name;
    Vector<shape::PlacedBody, 1> none;
    string why;
    /* the value is none, so the type decides */
    one.drawable = shape::add_bodies(ops.table, root.outs[i].type, results.outputs[i], proc::view(one.name), none,
                                     why) != shape::BodyList::NotDrawable;
    one.error = run_error(lib, graph, results.errors[i]);
    out.append(std::move(one));
  }
  return out;
}

/* The outputs of the root that are text or a number, without those that failed. */
Vector<OutputText, 1> texts_of(const ProcGraph &graph, const proc::RunResult &results)
{
  Vector<OutputText, 1> out;
  const proc::Definition &root = graph.program.defs[graph.program.root];
  for (size_t i = 0; i < root.outs.size() && i < results.outputs.size(); i++) {
    const proc::Value &v = results.outputs[i].value();
    OutputText one;
    if (v.type == proc::kString) {
      one.text = v.s;
    }
    else if (v.type == proc::kInt) {
      proc::append_int(one.text, v.i);
    }
    else if (v.type == proc::kFloat) {
      proc::append_float(one.text, v.f[0]);
    }
    else {
      continue;
    }
    one.name = root.outs[i].name;
    out.append(std::move(one));
  }
  return out;
}

/* Of the names and the blocks of the definitions. An error of a run has the number of a definition, and its message can
 * have names, so the same error in a graph with another hash is told differently. */
Hash128 places_hash(const ProcGraph &graph)
{
  ident::Hasher128 h(ident::tag::ProcValue);
  for (const proc::Definition &def : graph.program.defs) {
    h.str(proc::view(def.label));
  }
  for (const cd::BlockId &id : graph.blocks) {
    h.u64(id.client.value).u64(id.local.hi).u64(id.local.lo);
  }
  return h.finish();
}

/* Null if there are no copies. */
ident::PersistentId copies_content(const GeneratedOutput *shown)
{
  return shown && shown->copies ? shown->copies->content() : ident::PersistentId();
}

shape::MeshLimits mesh_limits()
{
  shape::MeshLimits out;
  out.vertices = cd::kGeometryMaxVertices;
  out.indices = cd::kGeometryMaxIndices;
  out.faces = uint64_t(cd::kGeometryMaxFace) + 1;
  out.materials = cd::kGeometryMaxMaterials;
  return out;
}

} // namespace

struct Generators::SharedRuns {
  /** Those without an error, by the hash of both texts. Those with one are in Generators::failed_. */
  litestl::util::Map<Hash128, std::shared_ptr<const proc::RunResult>> good;
};

Generators::Generators(cd::Library &lib) : lib_(lib) {}

ProcBridge &Generators::bridge_of(const ProcOps &ops, cd::BlockId root)
{
  if (std::shared_ptr<ProcBridge> *found = bridges_.lookup_ptr(root)) {
    return **found;
  }
  auto made = std::make_shared<ProcBridge>(lib_, ops.table, ops.snapshots);
  bridges_.add(root, made);
  return *made;
}

/* Drops the bridges and failed runs of graphs that no live block names any more, the meshes that nobody has, and the
 * triangles of bodies that no live block shows. */
void Generators::forget_unused()
{
  litestl::util::Map<cd::BlockId, std::shared_ptr<ProcBridge>> bridges;
  litestl::util::Map<cd::BlockId, FailedRun> failed;
  Vector<const shape::PlacedMesh *> shown;
  lib_.forEachOfType(cd::TypeId::of(kGeneratedType), [&](cd::BlockHandle h) {
    const Generated *g = generated_of(lib_, h);
    if (g && g->shown && g->shown->mesh) {
      shown.append(g->shown->mesh.get());
    }
    if (const std::shared_ptr<ProcBridge> *used = g ? bridges_.lookup_ptr(g->graph()) : nullptr) {
      bridges.add(g->graph(), *used);
    }
    if (const FailedRun *run = g ? failed_.lookup_ptr(g->graph()) : nullptr) {
      failed.add(g->graph(), *run);
    }
  });
  bridges_ = std::move(bridges);
  failed_ = std::move(failed);
  kept_.keep_only({shown.data(), shown.size()});
  litestl::util::Map<Hash128, std::weak_ptr<const GeneratedPicking>> meshes;
  for (const auto &m : meshes_) {
    if (!m.value.expired()) {
      meshes.add(m.key, m.value);
    }
  }
  meshes_ = std::move(meshes);
}

/* What the node of `next.error` had made when it failed. */
void Generators::show_partial(const proc::PartialMesh &partial, GeneratedOutput &next)
{
  ident::Hasher128 h(ident::tag::ProcValue);
  h.str("partial result").h128(partial.hash);
  const Hash128 shown = h.finish();
  if (const std::weak_ptr<const GeneratedPicking> *made = meshes_.lookup_ptr(shown)) {
    next.picking = made->lock();
  }
  if (!next.picking) {
    auto mesh = std::make_unique<shape::PlacedMesh>();
    string why;
    counts_.meshes++;
    if (!shape::build_partial_mesh(partial, mesh_limits(), *mesh, why)) {
      next.partial_available = false;
      return;
    }
    next.picking = std::make_shared<GeneratedPicking>(std::move(mesh));
    meshes_.add_overwrite(shown, next.picking);
  }
  next.shown = shown;
  next.mesh = MeshPtr(next.picking, &next.picking->mesh());
  next.tables = std::make_shared<GeneratedTables>(std::span<const shape::PlacedBody>(), *next.mesh);
  ProcPlace says = next.error;
  says.message = partial.shows;
  next.warnings.append(std::move(says));
}

/* The mesh, the copies, the rows' keys and the tables' names of the outputs that the block asks for. False if there can't
 * be a mesh or its copies, with the reason in @p next. That has the failures already. */
bool Generators::show(const ProcOps &ops, const ProcGraph &graph, const proc::RunResult &results, GeneratedOutput &next,
                      GeneratedRun &run)
{
  const proc::Definition &root = graph.program.defs[graph.program.root];
  const auto fail = [&](string why) {
    next.error.code = Code::Output;
    next.error.block = next.graph;
    next.error.graph = root.label;
    next.error.message = std::move(why);
    return false;
  };
  ident::Hasher128 h(ident::tag::ProcValue);
  h.u64(shape::kPlacedMeshVersion);
  if (next.list_bodies) {
    h.str("bodies as copies").u32(shape::kBodyMeshVersion);
  }
  Vector<shape::PlacedBody, 1> bodies;
  bool found = false, drawable = false;
  string wrong;
  for (size_t i = 0; i < root.outs.size(); i++) {
    const bool wanted = next.output.size() == 0 || next.output == root.outs[i].name;
    Vector<shape::PlacedBody, 1> here;
    string why;
    const shape::BodyList got =
        shape::add_bodies(ops.table, root.outs[i].type, results.outputs[i], proc::view(root.outs[i].name), here, why);
    found = found || (wanted && next.output.size() > 0);
    if (got == shape::BodyList::NotDrawable) {
      continue;
    }
    next.outputs.append(root.outs[i].name);
    if (!wanted) {
      continue;
    }
    drawable = true;
    if (got == shape::BodyList::Wrong) {
      wrong = wrong.size() > 0 ? wrong : why;
      continue;
    }
    h.h128(results.outputs[i].content_hash());
    if (next.list_bodies) {
      h.i64(root.outs[i].id); /* it is in the keys of the copies */
    }
    for (shape::PlacedBody &b : here) {
      b.output = root.outs[i].id;
      bodies.append(std::move(b));
    }
  }
  size_t failure = 0;
  for (const proc::Error &e : results.errors) {
    if (e.code == proc::ErrorCode::None) {
      continue;
    }
    const FailedOutput &f = next.failures[failure++]; /* failures_of() has one for each, in the same order */
    if (f.shown_by(next.output)) {
      next.error = f.error;
      next.partial_available = e.partial_available;
      if (e.partial && next.partial_results) {
        show_partial(*e.partial, next);
      }
      return false;
    }
  }
  if (wrong.size() > 0) {
    return fail(std::move(wrong));
  }
  if (next.output.size() > 0 && !drawable) {
    string why = found ? "the output \"" : "there is no output \"";
    why += next.output;
    why += found ? "\" can't be drawn" : "\"";
    why += next.outputs.size() > 0 ? "; these can be drawn: " : "; no output can be drawn";
    for (size_t i = 0; i < next.outputs.size(); i++) {
      why += i > 0 ? ", " : "";
      why += next.outputs[i];
    }
    return fail(std::move(why));
  }
  next.shown = h.finish();
  if (const std::weak_ptr<const GeneratedPicking> *made = meshes_.lookup_ptr(next.shown)) {
    next.picking = made->lock();
  }
  if (!next.picking) {
    auto mesh = std::make_unique<shape::PlacedMesh>();
    string why;
    counts_.meshes++;
    const shape::CopyRule rule{next.list_bodies, shape::kMostCopies};
    if (!shape::build_placed_mesh({bodies.data(), bodies.size()}, mesh_limits(), *mesh, why, rule, &kept_)) {
      next.shown = Hash128();
      return fail(std::move(why));
    }
    next.picking = std::make_shared<GeneratedPicking>(std::move(mesh));
    meshes_.add_overwrite(next.shown, next.picking);
  }
  const shape::PlacedMesh &mesh = next.picking->mesh();
  shape::WireList wires;
  shape::BodyCopyList copies;
  string why;
  if (!shape::build_wire_list({mesh.placements.data(), mesh.placements.size()}, cd::kInstancesMax, wires, why) ||
      !shape::build_body_copies(mesh, wires.count() > 0 ? wires.origin : nullptr, copies, why)) {
    next.shown = Hash128();
    next.picking.reset();
    return fail(std::move(why));
  }
  if (wires.count() > 0) {
    next.wires = std::make_shared<GeneratedWires>(std::move(wires));
  }
  if (next.wires || copies.count() > 0) {
    next.copies = std::make_shared<GeneratedCopies>(next.wires, std::move(copies));
  }
  /* It keeps the search structures alive too, so while somebody has the old mesh, an undo finds both. */
  next.mesh = MeshPtr(next.picking, &next.picking->mesh());
  /* Made anew also if the mesh was found: another graph can have made it, or this one with other keys. */
  const std::span<const shape::PlacedBody> parts(bodies.data(), bodies.size());
  auto row_keys = std::make_shared<GeneratedRowKeys>(parts, results.copy_row_keys);
  if (row_keys->size() > 0) {
    next.row_keys = std::move(row_keys);
  }
  next.tables = std::make_shared<GeneratedTables>(parts, mesh);
  run.wires = next.mesh->wires;
  run.body_copies = next.mesh->copies.size();
  run.kinds_with_rooms = next.mesh->kinds_with_rooms;
  return true;
}

/* The results for the texts in @p next: those of another block in this update, of an earlier run that failed, or of a
 * new run. */
std::shared_ptr<const proc::RunResult> Generators::results_of(const ProcOps &ops, const ProcGraph &graph,
                                                              const GeneratedOutput &next, SharedRuns &runs,
                                                              GeneratedRun &run)
{
  ident::Hasher128 h(ident::tag::ProcValue);
  h.h128(next.graph_text);
  h.h128(next.values_text);
  const Hash128 texts = h.finish();
  if (const std::shared_ptr<const proc::RunResult> *good = runs.good.lookup_ptr(texts)) {
    failed_.remove(next.graph);
    return *good;
  }
  const Hash128 places = places_hash(graph);
  const FailedRun *failed = failed_.lookup_ptr(next.graph);
  if (failed && failed->texts == texts && failed->places == places &&
      (failed->partial_results || !next.partial_results)) {
    return failed->results;
  }
  auto results = std::make_shared<proc::RunResult>();
  proc::RunOptions options;
  options.each_output = true;
  options.copy_row_keys = true;
  options.partial_results = next.partial_results;
  counts_.runs++;
  /* Feedback starts from its initial state each time, or what is shown would depend on more than the document. */
  const bool ran =
      proc::run(graph.program, ops.table, graph.layout, graph.values, proc::State(), cache_, options, *results);
  run.op_runs = results->stats.op_runs;
  run.cache_hits = results->stats.cache_hits;
  if (ran) {
    runs.good.add_overwrite(texts, results);
    failed_.remove(next.graph);
  }
  else {
    failed_.add_overwrite(next.graph, FailedRun{texts, places, next.partial_results, results});
  }
  return results;
}

/* Translates and runs. @p same: the texts are those of what the block shows, so it keeps that. Of @p next only the
 * failures, the used blocks and the epoch are new then. Partial results don't matter to that: what is kept has no error
 * of a run. */
void Generators::make(const ProcOps &ops, const Generated &block, SharedRuns &runs, GeneratedOutput &next,
                      GeneratedRun &run, bool &same)
{
  Watch watch;
  next.state = GeneratedState::Failed;
  ProcBridge &bridge = bridge_of(ops, next.graph);
  counts_.translations++;
  const bool translated = bridge.translate(lib_.find(next.graph));
  run.translate_ms = watch.lap();
  next.warnings = bridge.warnings();
  if (!translated) {
    next.error = bridge.error();
    return;
  }
  const ProcGraph &graph = bridge.graph();
  next.graph_text = graph.graph.hash; /* no text says that the function of an op was replaced: `revision` does */
  ident::Hasher128 values(ident::tag::ProcValue);
  values.str(proc::view(graph.run));
  next.values_text = values.finish();
  const GeneratedOutput *old = block.shown.get();
  const bool settled = old && (old->state == GeneratedState::Ready ||
                               (old->state == GeneratedState::Failed && old->error.code == Code::Output));
  same = settled && old->revision == next.revision && old->graph == next.graph && old->output == next.output &&
         old->list_bodies == next.list_bodies && old->graph_text == next.graph_text &&
         old->values_text == next.values_text;
  /* The place of an error is worked out again, because it may be in another group now. */
  if (same && old->failures.size() == 0) {
    return;
  }
  const std::shared_ptr<const proc::RunResult> results = results_of(ops, graph, next, runs, run);
  run.run_ms = watch.lap();
  next.failures = failures_of(lib_, ops, graph, *results);
  next.texts = texts_of(graph, *results);
  if (same) {
    return;
  }
  if (results->error.code != proc::ErrorCode::None && results->errors.size() == 0) {
    next.error = run_error(lib_, graph, results->error); /* a graph without outputs */
    return;
  }
  if (show(ops, graph, *results, next, run)) {
    next.state = GeneratedState::Ready;
  }
  run.mesh_ms = watch.lap();
}

cd::Status Generators::update_block(cd::Context &ctx, const ProcOps &ops, cd::BlockHandle h, Generated &block,
                                    SharedRuns &runs, Vector<GeneratedRun> &out)
{
  const GeneratedOutput *old = block.shown.get();
  if (old && old->epoch == lib_.epoch() && old->list_bodies == list_bodies_ &&
      generated_state(lib_, block) != GeneratedState::Stale) {
    return cd::Status();
  }
  auto next = std::make_shared<GeneratedOutput>();
  next->epoch = lib_.epoch();
  next->graph = block.graph();
  next->output = block.output;
  next->partial_results = block.partial_results;
  next->list_bodies = list_bodies_;
  next->revision = ops.revision;
  list_used(lib_, next->graph, next->used, next->heights);
  GeneratedRun run;
  bool same = false;
  if (next->used.size() > 0 && next->used[0].live) {
    make(ops, block, runs, *next, run, same);
  }
  if (same) {
    auto kept = std::make_shared<GeneratedOutput>(*old);
    kept->used = std::move(next->used);
    kept->heights = std::move(next->heights);
    kept->failures = std::move(next->failures);
    kept->warnings = std::move(next->warnings);
    kept->epoch = next->epoch;
    kept->partial_results = next->partial_results;
    block.shown = std::move(kept);
    return cd::Status();
  }
  /* The same trouble as before isn't listed again, whatever moves the epoch. */
  const bool known = old && next->state != GeneratedState::Ready && old->state == next->state &&
                     same_error(old->error, next->error);
  const bool changed = next->shown != (old ? old->shown : Hash128());
  next->version = changed ? next_version() : block.version();
  /* The same list keeps its version, so that a renderer keeps what it has made of it. */
  if (copies_content(next.get()) == copies_content(old)) {
    next->copies = old ? old->copies : nullptr;
    next->wires = old ? old->wires : nullptr;
    next->copies_version = block.instancesVersion();
  }
  else {
    next->copies_version = next_version();
  }
  run.block = lib_.get(h)->id();
  run.name = lib_.get(h)->name();
  run.state = next->state;
  run.error = next->error;
  run.changed = changed;
  block.shown = std::move(next);
  if (!known || changed) {
    out.append(std::move(run));
  }
  if (!changed) {
    return cd::Status();
  }
  counts_.versions++;
  return cd::invalidateData(ctx, h,
                            cd::InvalidateKinds::Topology | cd::InvalidateKinds::Positions |
                                cd::InvalidateKinds::Attributes | cd::InvalidateKinds::Materials);
}

cd::Result<Vector<GeneratedRun>> Generators::update(cd::Context &ctx)
{
  if (ctx.library() != &lib_) {
    return cd::Status::error(cd::StatusCode::FailedPrecondition,
                             "Generators::update: the context is of another document");
  }
  if (cd::Status s = ctx.runtime().busyIfEvaluating("Generators::update"); !s.ok()) {
    return s;
  }
  if (lib_.busy()) {
    return cd::Status::error(cd::StatusCode::Busy, "Generators::update: the document is being loaded, saved or swept");
  }
  const ProcOps *ops = kit_ops(ctx.runtime());
  if (!ops) {
    return cd::Status::error(cd::StatusCode::FailedPrecondition,
                             "Generators::update: the kit ubertopo.procedural isn't loaded");
  }
  const ProcOpsInUse in_use(ctx.runtime()); /* so all runs of this update are of one revision */
  if (revision_ != ops->revision) {
    bridges_ = {}; /* they keep indices of ops and socket types */
    failed_ = {};  /* an op may work now */
    revision_ = ops->revision;
  }
  Vector<cd::BlockHandle> blocks;
  lib_.forEachOfType(cd::TypeId::of(kGeneratedType), [&](cd::BlockHandle h) {
    if (generated_of(lib_, h)) {
      blocks.append(h);
    }
  });
  Vector<GeneratedRun> out;
  SharedRuns runs;
  const int64_t before = counts_.translations;
  cd::Status failed;
  for (cd::BlockHandle h : blocks) {
    /* A watcher that hears of the block before may have changed the document. */
    if (Generated *block = const_cast<Generated *>(generated_of(lib_, h))) {
      failed = update_block(ctx, *ops, h, *block, runs, out);
      if (!failed.ok()) {
        break;
      }
    }
  }
  if (counts_.translations > before || cleaned_at_ != lib_.epoch()) {
    forget_unused();
    cleaned_at_ = lib_.epoch();
  }
  if (!failed.ok()) {
    return failed;
  }
  return out;
}

} // namespace ubertopo::dcc
