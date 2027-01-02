#pragma once

/** \file
 * The block `ubertopo.Generated`: an object's data that shows what a procedural graph makes
 * (docs/plans/2026-12-24-generated-output.md, sections 3 and 5; docs/design/procedural-generated-block.md for hosts).
 *
 * - The document holds two things: `graph`, which graph, and `output`, which of its outputs. Both are set with undo
 *   through the datapath.
 * - What the block shows is in memory only: a GeneratedOutput, which Generators (generators.h) makes and nobody changes
 *   after that. A new one replaces it, so a renderer that still reads the old mesh keeps it alive and whole.
 * - Its mesh is for renderers (RenderGeometry), and so are its wires, as copies of thin tubes (RenderInstances,
 *   generated_wires.h). Bodies that are repeated can be copies too, if the host asks Generators for that
 *   (generated_copies.h).
 * - Its bounds, its faces and its copies are for the scene (Spatial), which picks them (generated_picking.h).
 */

#include "ubertopo/dcc/proc/generated_copies.h"
#include "ubertopo/dcc/proc/generated_picking.h"
#include "ubertopo/dcc/proc/generated_row_keys.h"
#include "ubertopo/dcc/proc/generated_tables.h"
#include "ubertopo/dcc/proc/height_block.h"
#include "ubertopo/dcc/proc/translate.h"
#include "ubertopo/shape/draw/placed_mesh.h"

#include "coredcc/base/runtime.h"
#include "coredcc/lib/bag_refs.h"
#include "coredcc/lib/block_io.h"
#include "coredcc/lib/library.h"
#include "coredcc/scene/capabilities.h"
#include "coredcc/scene/render_geometry.h"
#include "coredcc/scene/render_instances.h"

#include <map>
#include <memory>
#include <tuple>

namespace ubertopo::dcc {

/** The block's type, and the struct of its data. */
inline constexpr const char *kGeneratedType = "ubertopo.Generated";

enum class GeneratedState : uint8_t {
  /** Generators::update() hasn't seen the block yet: it is new, loaded or a copy. */
  NotRun,
  /** It names no graph, or one that is deleted. */
  NoGraph,
  /** An output that the block shows has an error or can't be drawn, or the whole graph has an error. The block shows
   * nothing, or the partial result of that output if Generated::partial_results asks for it. An
   * error in another output doesn't matter to it (generated_unshown_errors()). */
  Failed,
  /** The document or the nodes of plugins have changed since the last update. The block still shows the old output. */
  Stale,
  Ready,
};
/** `NotRun`, `NoGraph` and so on, which is also what the member `state` gives. */
const char *generated_state_name(GeneratedState state);

/** A graph that a run used, as it was then. */
struct UsedGraph {
  coredcc::BlockId id;
  /** False: there was no graph with this id, because it was deleted, say. The other two are 0 then. */
  bool live = false;
  uint64_t serial = 0;
  uint64_t content = 0;

  bool operator==(const UsedGraph &) const = default;
};
/** What @p id is now. */
UsedGraph used_graph(const coredcc::Library &lib, coredcc::BlockId id);

/** An output of a graph that a run gave no value, because of an error in what it needs. */
struct FailedOutput {
  proc::string name;
  /** Its type can be drawn. */
  bool drawable = false;
  ProcError error;

  /** Whether a block shows it whose member `output` is @p output. */
  bool shown_by(const proc::string &output) const
  {
    return output.size() == 0 ? drawable : output == name;
  }
};

/** An output of a graph that is text or a number. */
struct OutputText {
  proc::string name;
  /** A number in its shortest decimal form. */
  proc::string text;
};

/** What a block shows, and what it was made of. Frozen once a block has it. */
struct GeneratedOutput {
  /** NoGraph, Failed or Ready. generated_state() says whether it is Stale. */
  GeneratedState state = GeneratedState::NoGraph;
  /** Why it is Failed. The name of the graph is the one it had then; generated_error() gives the present one. */
  ProcError error;
  /** RenderGeometry's version. Another number for each other mesh, in the whole process. */
  double version = 1;
  /** Null if nothing is shown. Several blocks can have the same one. */
  std::shared_ptr<const shape::PlacedMesh> mesh;
  /** Finds the faces of `mesh`, which is a part of it. Null if that is. */
  std::shared_ptr<const GeneratedPicking> picking;
  /** RenderInstances' version. Another number for each other list of copies, in the whole process. */
  double copies_version = 1;
  /** Null if there are none. If a run gives the same list again, the block keeps the one it has, and the version. So
   * the placement of a copy is found through `mesh`, and never kept with the list. */
  std::shared_ptr<const GeneratedCopies> copies;
  /** Those among the copies. Null if there are none. */
  std::shared_ptr<const GeneratedWires> wires;
  /** The keys of the rows that made the placements. Null if none has one. They can change while `version` stays. */
  std::shared_ptr<const GeneratedRowKeys> row_keys;
  /** The names of the tables that the placements are in. Null if nothing is shown. They too can change while `version`
   * stays. */
  std::shared_ptr<const GeneratedTables> tables;
  /** Names of the outputs of the graph that can be drawn, in their order. Also if `output` names none of them. One that
   * failed is listed if its type can be drawn, so there can be more names while there is an error. */
  proc::Vector<proc::string> outputs;
  /** The outputs of the graph that are text or a number, in their order, whatever `output` names. One that failed isn't
   * there. So a graph can say something about what it made, such as the report of `body.implicit`. */
  proc::Vector<OutputText, 1> texts;
  /** All outputs of the graph that failed in the run, in their order, also those that the block doesn't show. */
  proc::Vector<FailedOutput, 1> failures;
  /** What the document has and the graph doesn't use, such as the value of an input that a node no longer has
   * (ProcBridge::warnings()). Also with an error. The names of the graphs are those of then. */
  proc::Vector<ProcPlace> warnings;
  /** The node that `error` is about can show what it had made until then. With `partial_results`, `mesh` is that
   * (PlacedMesh::partial()), and the last of `warnings` says what it shows. The state stays Failed. */
  bool partial_available = false;

  /** Of what is shown: the results and the version of the mesh. Null if nothing is. */
  proc::Hash128 shown;
  /** The texts that were run. */
  proc::Hash128 graph_text, values_text;

  /** What generated_state() compares: the three members then, the graph with every group below it, every block that a
   * parameter in them points to, and the ops of plugins. */
  coredcc::BlockId graph;
  proc::string output;
  bool partial_results = false;
  /** Generators::list_bodies() then. An update compares it. generated_state() can't, as it knows no Generators. */
  bool list_bodies = false;
  proc::Vector<UsedGraph> used;
  proc::Vector<UsedHeights, 1> heights;
  /** ProcOps::revision then. */
  uint64_t revision = 0;
  /** Library::epoch() then. */
  uint64_t epoch = 0;
};

struct Generated;
/** An item of the block's collection `faces` (generated_faces.h). It holds no number of a face, as the next run can
 * give the face another one. */
struct GeneratedFace {
  const Generated *block = nullptr;
  ident::PersistentId placement, face;
  /** Which of the faces with the same two ids. Nearly always the only one. */
  uint32_t nth = 0;
};

/** The block's data. */
struct Generated {
  /** Has `graph`. */
  coredcc::BagRefs refs;
  /** Which output is shown. Empty: all that can be drawn. */
  proc::string output;
  /** If the output that is shown fails, the block shows what the failed node had made until then, if that can show
   * something (PD-059). */
  bool partial_results = false;
  /** What a file of a later version had more. It is saved again. */
  proc::Vector<coredcc::BlockEntry> unread;

  /** In memory only. Null before the first update. */
  std::shared_ptr<const GeneratedOutput> shown;
  /** Caches every face requested so far, keyed by placement, face and nth. The datapath keeps pointers to the entries,
   * so the block never removes an entry during its lifetime. */
  mutable std::map<std::tuple<ident::PersistentId, ident::PersistentId, uint32_t>, GeneratedFace> face_items;

  coredcc::BlockId graph() const;

  /* coredcc's capabilities (Spatial, Invalidation, RenderGeometry, RenderInstances) */
  /** Around the mesh and the copies. */
  coredcc::Box3d localBounds() const;
  /** Faces, and copies as instances. */
  uint32_t domains() const
  {
    return coredcc::domainBit(coredcc::ElementDomain::Face) | coredcc::domainBit(coredcc::ElementDomain::Instance);
  }
  /** Gives nothing. */
  void closestElements(const coredcc::NearQuery &, coredcc::NearSink &) const {}
  /** A face of the mesh has no instance, and its number in the picture as its element. A copy has its place in the list
   * as its instance. The element is 0 for a wire, and the face's row in its body for a body. The domain is always Face.
   * generated_hit_ref() (generated_faces.h) reads all of them. */
  void pick(const coredcc::PickQuery &query, coredcc::PickSink &sink) const;
  /** Face: the numbers in the picture of the mesh's faces, and nothing of copies. Instance: the places of the copies.
   * Empty for every other domain. */
  proc::Vector<int32_t> elementsInRegion(const coredcc::RegionQuery &query, coredcc::ElementDomain domain) const;
  void invalidate(uint32_t) {}
  double version() const
  {
    return shown ? shown->version : 1;
  }
  coredcc::Status fill(coredcc::GeometrySink &sink) const;
  void materialNames(coredcc::MaterialNames &out) const;
  double instancesVersion() const
  {
    return shown ? shown->copies_version : 1;
  }
  coredcc::Status readInstances(coredcc::InstanceList &out) const;
  coredcc::Status fillPrototype(int32_t prototype, coredcc::GeometrySink &sink) const;
  coredcc::Hash128 instanceKey(int32_t place) const;
  static coredcc::lbt::Struct<Generated> *defineBindings();
};

/** Null unless @p h is a live block of the type. */
const Generated *generated_of(const coredcc::Library &lib, coredcc::BlockHandle h);

/** Worked out from the document as it is now, so it is never Ready for an old output. It looks at `graph`, `output`,
 * `partial_results`, the version of each graph that the last update used, the stamps of their heights, and
 * ProcOps::revision. */
GeneratedState generated_state(const coredcc::Library &lib, const Generated &block);

/** Why the block doesn't show its output, with the present name of the graph. Without a code if there is no error. */
ProcError generated_error(const coredcc::Library &lib, const Generated &block);

/** An error in outputs of a graph that no block shows. */
struct UnshownError {
  /** The graph that blocks name. The error can be in a group below it. */
  coredcc::BlockId graph;
  /** The outputs that have no value because of the error and that no block shows. At least one. */
  proc::Vector<proc::string> outputs;
  /** With the present name of its graph, as generated_error() gives it. */
  ProcError error;
};
/** The errors that no live block of the document reports, so that a host can warn about them. As of the last
 * Generators::update().
 *
 * - Each error is there once, also if graphs share the group that has it. `graph` and `outputs` are of the first one.
 * - Only graphs that a live block names are run, so others have no errors here.
 * - An output that a block without an output name shows isn't listed, also if the block reports another error first. */
proc::Vector<UnshownError> generated_unshown_errors(const coredcc::Library &lib);

/** Registers the block type, its capabilities and its members. The kit `ubertopo.procedural` calls it. */
coredcc::Status register_generated(coredcc::Runtime &rt);

} // namespace ubertopo::dcc
