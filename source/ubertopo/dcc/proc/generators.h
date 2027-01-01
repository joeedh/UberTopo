#pragma once

/** \file
 * Generators: runs the graphs of a document's `ubertopo.Generated` blocks (generated_block.h) and gives each block what
 * it shows (docs/plans/2026-12-24-generated-output.md, section 4).
 *
 * coredcc has no place where a graph could run: a renderer asks a block for its version and its mesh, and may change
 * nothing then. So the host keeps one Generators for each document, and calls update() before it evaluates the scene
 * or draws it. An update after which nothing changed costs a few lookups for each block.
 *
 * What a block needs to say whether it is up to date is in the block (GeneratedOutput). So a second Generators for the
 * same document runs nothing that the first one has done, and two documents in one process can't mix.
 */

#include "ubertopo/dcc/proc/bridge.h"
#include "ubertopo/dcc/proc/generated_block.h"
#include "ubertopo/dcc/proc/kit.h"
#include "ubertopo/proc/run/run.h"

#include "coredcc/api/context.h"

#include "litestl/util/map.h"

#include <memory>

namespace ubertopo::dcc {

/** What an update did for a block whose graph it ran, or that has no graph that can be run. */
struct GeneratedRun {
  coredcc::BlockId block;
  proc::string name;
  /** NoGraph, Failed or Ready. */
  GeneratedState state = GeneratedState::Ready;
  /** If it is Failed. */
  ProcError error;
  /** It shows something else now, and has a new version. */
  bool changed = false;
  /** Wires in what it shows. */
  uint64_t wires = 0;
  /** Bodies that it shows as copies. 0 unless the host asked for that. */
  uint64_t body_copies = 0;
  /** Kinds of bodies that would be copies too, if none of their spaces were stated to be empty. `body.finish` states
   * that if the graph doesn't say what is inside. */
  uint32_t kinds_with_rooms = 0;
  /** Calls of an op, and results that the cache had instead. Both 0 if the graph couldn't be run, or if the update had
   * run it for another block already. */
  int64_t op_runs = 0, cache_hits = 0;
  /** In milliseconds. The mesh, with the list of the copies. */
  double translate_ms = 0, run_ms = 0, mesh_ms = 0;
};

/** What a Generators has done since it was made. */
struct GeneratorCounts {
  /** Blocks for which the first comparison found a change. */
  int64_t translations = 0;
  /** Runs of a graph. One serves all blocks of an update that show the graph. */
  int64_t runs = 0;
  /** Meshes that were made. One that another block shows is found instead. */
  int64_t meshes = 0;
  /** New versions of blocks. */
  int64_t versions = 0;
};

class Generators {
public:
  /** For the document @p lib. The host destroys it before the document. */
  explicit Generators(coredcc::Library &lib);
  Generators(const Generators &) = delete;
  Generators &operator=(const Generators &) = delete;

  /** Brings every live block of the document up to date, and lists those that it had to run. A block that has no
   * graph or an error is listed once, and again when that changes. Its member `error` always says why.
   *
   * - Blocks whose graphs have the same text and the same values share one run. Its result is dropped at the end.
   * - An error fails only the blocks that show an output which needs the failed node. The errors that no block shows
   *   are those of generated_unshown_errors().
   * - The results of a run with an error are kept as long as a block names the graph and nothing in the graph changes,
   *   also none of the names and groups that the error's text may mention. So an edit somewhere else in the document
   *   runs nothing. The cache couldn't see to that, because it doesn't keep failures.
   * - A block with Generated::partial_results shows the partial result of its first error, if the failed node gives one.
   *   Switching that on runs the failed nodes of its graph again.
   * - It writes nothing that is saved or undone. The scene is told of a block's new mesh (invalidateData).
   * - After a plugin with nodes was loaded, replaced or removed (ProcOps::revision), every graph is translated and run
   *   again. The cache has the results of all ops that didn't change, and a block whose content comes out the same keeps
   *   its version. While update() runs, such a change is Busy.
   * - Busy while coredcc evaluates a graph or a scene, or while the document is loaded, saved or swept. coredcc doesn't
   *   know when a host draws, so the host must not call it from a function that a render calls.
   * - FailedPrecondition for a Context of another document, or without the kit `ubertopo.procedural`. */
  coredcc::Result<proc::Vector<GeneratedRun>> update(coredcc::Context &ctx);

  /** Whether bodies that are repeated and detailed are given as copies (RenderInstances) instead of in the mesh; which
   * ones is in shape/draw/body_mesh.h. Off at first.
   *
   * - The next update() brings every block over, also if nothing else has changed.
   * - A host that asks for it has to know copies that aren't wires: generated_copy(), generated_copy_face() and
   *   docs/design/procedural-generated-block.md, "Bodies as copies".
   * - All Generators of a document need the same setting. Otherwise each update makes again what the other one made. */
  void set_list_bodies(bool on)
  {
    list_bodies_ = on;
  }
  bool list_bodies() const
  {
    return list_bodies_;
  }

  const GeneratorCounts &counts() const
  {
    return counts_;
  }
  /** Results of ops, for all graphs of the document. Its limit can be set. Those of a plugin's op that was replaced or
   * removed stay until the limit throws them out. */
  proc::Cache &cache()
  {
    return cache_;
  }
  /** The triangles of the large bodies that the blocks show, so that a change of something else doesn't make them
   * again. After an update there are none of other bodies. The blocks' own sizes (byteSize) don't have them. */
  shape::KeptTriangles &kept_triangles()
  {
    return kept_;
  }
  /** How many graphs have a bridge. */
  size_t bridges() const
  {
    return bridges_.size();
  }

private:
  /** The runs of one update. */
  struct SharedRuns;
  /** The last run of a graph, which had an error. */
  struct FailedRun {
    /** Hashes of both texts of the graph, and of the names and blocks of its definitions. */
    proc::Hash128 texts, places;
    /** With RunOptions::partial_results. Such a run serves every block. One without is made again for a block that wants
     * them, and then replaced. */
    bool partial_results = false;
    /** With the values of the outputs that worked, which the cache's limit doesn't count. */
    std::shared_ptr<const proc::RunResult> results;
  };

  coredcc::Status update_block(coredcc::Context &ctx, const ProcOps &ops, coredcc::BlockHandle h, Generated &block,
                               SharedRuns &runs, proc::Vector<GeneratedRun> &out);
  void make(const ProcOps &ops, const Generated &block, SharedRuns &runs, GeneratedOutput &next, GeneratedRun &run,
            bool &same);
  std::shared_ptr<const proc::RunResult> results_of(const ProcOps &ops, const ProcGraph &graph,
                                                    const GeneratedOutput &next, SharedRuns &runs, GeneratedRun &run);
  void show_partial(const proc::PartialMesh &partial, GeneratedOutput &next);
  bool show(const ProcOps &ops, const ProcGraph &graph, const proc::RunResult &results, GeneratedOutput &next,
            GeneratedRun &run);
  ProcBridge &bridge_of(const ProcOps &ops, coredcc::BlockId root);
  void forget_unused();

  coredcc::Library &lib_;
  proc::Cache cache_;
  /** By the id of the root graph. */
  litestl::util::Map<coredcc::BlockId, std::shared_ptr<ProcBridge>> bridges_;
  /** By the id of the root graph. */
  litestl::util::Map<coredcc::BlockId, FailedRun> failed_;
  /** By GeneratedOutput::shown. A mesh, and what finds its faces, live as long as a block shows them. */
  litestl::util::Map<proc::Hash128, std::weak_ptr<const GeneratedPicking>> meshes_;
  /** For all blocks, as several can show the same body. */
  shape::KeptTriangles kept_;
  GeneratorCounts counts_;
  bool list_bodies_ = false;
  /** ProcOps::revision that the bridges were made for. */
  uint64_t revision_ = 0;
  /** Library::epoch() at the last forget_unused(). */
  uint64_t cleaned_at_ = 0;
};

} // namespace ubertopo::dcc
