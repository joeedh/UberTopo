# Procedural core: solver principles and layering

Status: **draft v0.4** (2026-12-16; v0.2 recorded the owner's decisions of §2.1, v0.3 those of §2.2 on feedback edges
and state, v0.4 those of §2.3 on where the evaluator lives). Corrected on 2026-12-23 after the [bridge
spike](../plans/2026-12-23-bridge-spike-outcome.md) and the [evaluator core](../plans/2026-12-23-evaluator-core-outcome.md),
and on 2026-12-24 after the [placement record](../plans/2026-12-24-placement-record-outcome.md):
§1.1, §3.1, §3.4 to §3.7, §3.11, §7. This page has the principles. §1.1 says which of them are built.

Grounding: [research/procedural-systems/](../research/procedural-systems/README.md), especially
[critique-and-recommendations.md](../research/procedural-systems/critique-and-recommendations.md)
(principles P1–P13), [evaluation-engine-design.md](../research/procedural-systems/evaluation-engine-design.md)
and [determinism-and-identity.md](../research/procedural-systems/determinism-and-identity.md).

## 1. Scope

- This doc covers **the core every procedural generator would rely on**, not the generators.
- Out of scope: roads, buildings, terrain, vegetation, water (see `research/environment-generation/`),
  the node editor UI, and sensor simulators.
- The design has three layers, and each layer works without the layers above:

```
 generators (roads, buildings, terrain, ...)        <- derived systems, not in this doc
 -------------------------------------------------
 L2  spatial query system  |  shared sampling system
 -------------------------------------------------
 L1  core graph solver: IR, groups, scripting, IDs, RNG, cache, incremental evaluation
 -------------------------------------------------
 existing: topo/ B-rep, attr/, ident/, geom/, face BVH, litestl (hash, Philox, detmath)
```

### 1.1 What is built (2026-12-28)

The evaluator core, what plan 4 added (placements, and the cache's count of shared parts) and what plan 5 added (buildings, in `source/ubertopo/shape/`) are merged. The code is `source/ubertopo/proc/` (it needs only litestl and `ident/`) and `source/ubertopo/dcc/proc/` (the bridge from
coredcc's `GraphDef`). [procedural-code-layout.md](procedural-code-layout.md) says what each folder has.

| Principle | State |
|---|---|
| Ids on links only (§3.1) | Built. No `resolve` op exists yet. Connectors are found by name, inside the ops that need them |
| One text form (§3.2) | Built: [procedural-ir-text.md](procedural-ir-text.md) |
| Script language (§3.3) | Only a temporary one, for arithmetic on numbers |
| Groups (§3.4) | Built, also a group that [runs once for each row of a table](procedural-ir-text.md#types-and-links). Pinning a version of a definition isn't |
| Feedback with cycles off (§3.5) | Built. Cycles on isn't |
| Random choices from an explicit seed (§3.6) | Built, as `random.pick`, `random.value` and `random.turn` |
| Collections and columns, results found again by content (§3.7) | Built. A change of one row runs the ops on the whole collection again |
| Frames, prototypes with connectors, placements, a reader for hosts | Built (plan 4): [procedural-placements.md](procedural-placements.md) |
| Reads of a region as dependencies (§3.8) | Won't be built (PD-041). Results are found by the content of their inputs |
| What an op says about itself (§3.9) | Its version, its types and its tier. No cost, locality or GPU |
| Diagnostics (§3.10) | Errors name the node, and for a bad input value also the op that made it. No diffs |
| Two tiers, a cache with a limit (§3.11) | Built. No op has a strict and a fast version yet. Nothing runs on the GPU or in the background |
| Spatial queries and sampling (§4) | A part, as ops for scattering plants ([guide](procedural-vegetation.md)): points on a fixed grid, spacing, areas and distances. Other domains and distributions aren't built |

## 2. Owner requirements, verbatim (2026-12-05)

> persistent id inputs should almost always be the outputs of other nodes to avoid inconsistent
> state when reevaluating the network. There should be a scripting language of some kind that can
> be used by some nodes to avoid excessive network verbosity and complexity. Of course there
> should be instancable node groups. The system should support cycles as a default-off option.
> Above the core graph solver there also needs to be things like robost spatial querying
> systems, and maybe a shared sampling system. This is just the core systems other procedural
> generators might rely on.

The readings below are my own interpretations, not statements by the owner, and the owner may correct them.

### 2.1 Owner decisions on the first draft (2026-12-05, verbatim)

> 1: yes to in-house scripting language. 3 is deferred. 2 is actually so we can test cyclic vs
> noncyclic workflows. for 4 we do need determinism but more relaxed faster code will likely be
> used most of the time. for 5 a hard error. also your region-keyed dependencies is a good point.

The numbers refer to the questions in the first draft's summary.

| # | Question | Owner's answer | Where it lands |
|---|---|---|---|
| 1 | Script language | In-house. | OI-PC-1 closed; §3.3 |
| 2 | Why cycles | To test cyclic against non-cyclic workflows. | §3.5 revised; OI-PC-2 closed by §2.2 |
| 3 | Where the core lives | Deferred. | Later decided: UberTopo (§2.3, DEC-027); OI-PC-5 closed |
| 4 | Determinism | Needed, but relaxed, faster code will be used most of the time. | §3.11 revised; OI-PC-6 closed |
| 5 | Literal `Ref` parameter | Hard error. | §3.1; OI-PC-4 closed |
| — | Region-keyed dependencies (§3.8) | Accepted. | §3.8 |

### 2.2 Owner decisions on feedback edges (2026-12-05, verbatim)

After a fresh-context agent examined OI-PC-2 (a marker on groups that contain a cycle), and I
explained that the marker would be computed and not written by the author:

> ok that makes sense. this would forcibly surface all implicit cycles that might normally lead
> to network inputs being inconsistently 1 frame behind

Then, on feedback edges:

> hrm. so for catching implicit cycles feedback edges will do that. really what we want is for
> systems with a 1-frame delay (if cycles were on they'd run only once) we want them to model
> the cycle explicitly with a feedback edge and not couple outside the graph.

I asked whether, in cycles-off mode, a feedback edge's single-pass value is a constant you
supply or the previous evaluation's output. The owner answered:

> I meant the second yes.

My readings, open to correction:

- **Feedback edges are the only way to close a cycle.** Untagged cycles are errors in both modes.
- With cycles off, a feedback edge causes a one-frame delay: the evaluator makes one pass and reads the
  previous evaluation's output through an explicit state input (§3.5).
- **The owner's parenthesis** "(if cycles were on they'd run only once)" I read as: a
  one-frame-delay system is a cycle that runs for a single iteration. So cycles on with
  `max_iterations = 1` should equal cycles off, which is a test invariant. If the owner meant
  something else, §3.5's table is the part to correct.
- **The group property** (has feedback) is computed by the compiler, not declared by authors.
  The owner's "ok that makes sense" followed my explanation of that. I read it as agreement.

### 2.3 Owner decisions on where the evaluator lives (2026-12-16)

Decided in forgedcc-af's session on the boundary report
(`forgedcc/docs/research/2026-12-16-repository-boundaries.md`, §3 and §6), and confirmed by the
owner in UberTopo's session: "I confirm the 4 decisions yes". Recorded as DEC-027.

1. Running a generator has to work without coredcc. Authoring needs it; running doesn't.
2. The graph evaluator (L1) lives in UberTopo ("Having the evaluator in Ubertopo is a good idea"),
   in its own directory and target, depending on litestl and `ident/` only.
3. coredcc's `GraphDef` is the only graph that people edit. A bridge in `dcc/` translates it into
   the IR as a compiled graph kind.
4. UberTopo stays one repository for now: "we'll reevaluate that after a few procedural
   generators are implemented".

So each procedural system has a run part, tested without coredcc, and an optional author part
that links it. The report's §3 and §7 list what the bridge has to handle; a spike of it comes
first in the evaluator's plan (its §5, step 8).

## 3. Core solver principles (L1)

### 3.1 Persistent IDs are wired, not typed (owner requirement)

- **Reading:** a value that names an element by persistent ID should arrive on a socket from an
  upstream node's output. It should not be a literal parameter on the consuming node.
- **Why:** a literal ID on node B can name something node A no longer produces after an upstream
  edit. The graph then evaluates to an inconsistent state with no dependency edge to explain it.
  A wired ID has an edge, so invalidation follows it and the solver can check existence on that edge.
- **Typing (owner: hard error):** `Ref<Kind>` is a distinct socket type, never a string or
  integer. Only nodes produce it. The compiler reports a literal `Ref` parameter as an
  **error**, not a warning, so only the resolve nodes can produce a `Ref`.
- **The exceptions ("almost always"):** IDs that originate outside the network.
  - External feature IDs (OSM way, cadastral parcel).
  - Override-layer anchors and user selections.
  - These enter through a visible **resolve** node family (`by_external_id`, `by_override`,
    `by_selection`). Each outputs a `Ref` plus a status: resolved, re-anchored or orphaned
    (P9 in the research).
- **An id alone isn't enough inside a group** (bridge spike). An element made in a group has one id inside and another
  outside (§3.4). So an override or a saved selection that is to find it inside again has to keep the pairs (group
  node, inner id) beside the id. In the root the id is enough.
- **Consequences:**
  - A dangling `Ref` is reported at the edge it travels, with the producing node named.
  - Only the resolve nodes need orphan handling. Everything else can assume its refs are live.
  - Groups take `Ref` inputs the same way, so an instance cannot be handed a stale literal.

### 3.2 One IR; graph, script and group are three spellings of it

- Every front-end lowers to one pure, typed IR (research P1). The canonical text form is
  line-diffable and has stable node IDs.
- A **script node** is a subgraph written as text. A **group** is a script written as nodes.
  They are interchangeable, and a group can be shown as text and the reverse.
- This is what keeps verbosity down without a second execution model.

### 3.3 Scripting language

- **Purpose (owner):** avoid network verbosity. A dozen math and attribute nodes become one
  expression.
- **Form:** a small typed expression language, and not a general-purpose host language.
  - Two modes: per-element (like VEX or fields, vectorised over a keyed collection) and
    whole-collection.
  - Compiled or vector-interpreted to the same IR.
- **Constraints, so the solver stays sound:**
  - Pure and deterministic. No IO, time, global state or hidden mutation.
  - Declared inputs and outputs, statically typed with units.
  - Randomness only through the solver's keyed streams: `rand(stream, key)`.
  - Transcendentals through litestl `detmath`, so results are bit-reproducible (DEC-018).
  - Anything that reads the world (spatial queries, samplers) goes through the L2 API, so the
    read is recorded as a dependency (§3.8). A script cannot create a dependency the solver can't see.
- **Decided (owner):** the language is built in-house. That also fits DEC-002.
- **Still to design:** its grammar, type and unit system, how the per-element and whole-collection
  modes are written, and its text form for graphs (§3.2).
- **Determinism tiers:** a script compiles under the strict or the fast tier of §3.11.
  `detmath` is the strict tier's math library, and the fast tier uses hardware math.

### 3.4 Instanceable node groups

- **Definition and instance are separate.** A definition has a typed interface (inputs, outputs,
  exposed parameters). An instance is a reference to it, not a copy.
- **Identity** (corrected by the [bridge spike](../plans/2026-12-23-bridge-spike-outcome.md); the rule is in its
  [plan, §3.5](../plans/2026-12-23-bridge-spike.md)): inside a group, ids don't contain the instance path, since equal
  instances couldn't share results otherwise.
  - A node's ids are made from its depth in nested groups, its node ID and the discriminator.
  - When a value leaves a group, the ids made in that group become `H(group node, id)`, and the value keeps the pair.
    When it enters the group again, they are changed back. Ids made elsewhere stay as they are.
  - Two instances of one group never collide outside it. Ids stay the same when you rename an instance or move the
    instance on the canvas. Moving a node into or out of a group does change the node's ids and the place of the node's feedback state.
- **Caching:** the key of an op is its version, node ID, depth, parameters and the hashes of its
  inputs, which cover the depths of their ids. There is no version of the definition in it, and no determinism
  tier yet (§3.11). Two instances with equal inputs at the same depth share the results. At another depth every op runs again,
  though its rows differ only in their ids. So [make prototypes in one place](procedural-placements.md#prototypes-at-several-depths) and pass
  them into the groups.
- **Versioning:** an instance pins a definition version or follows the head. Editing a definition
  invalidates exactly the instances that follow it.
- **Per-instance variation:** exposed parameters, and a "make unique" that forks the definition.
- **Nesting:** allowed to any depth. Recursion is covered by §3.5.

### 3.5 Cycles and feedback edges

- **Purpose (owner):** so cyclic and non-cyclic workflows can be tested against each other.
- **Aim (owner):** a system with a one-frame delay should model that delay as an explicit
  feedback edge, and never couple outside the graph. See §2.2 for the owner's words.
- **Rule: every back-edge is a tagged feedback edge.** An edge that closes a cycle must be
  written as `feedback(initial=...)`. An untagged cycle is a compile error in **both** modes,
  and it names the path of nodes. So there is no "implicit" cycle left to lag by a frame.
- **The cycle switch** is a setting of the document or of a run, never of a reusable group, so
  one workflow can be evaluated both ways. It changes how feedback edges evaluate:

  | | Cycles off (default) | Cycles on |
  |---|---|---|
  | Graph evaluated as | a DAG, one pass | each strongly connected component iterates within one evaluation |
  | A feedback edge reads | its **state input** (below) | the state input at iteration 0, then the previous iterate |
  | Iterations | exactly one | up to `max_iterations`, or until the convergence predicate holds |
  | Result becomes | the next evaluation's state | the final iterate, which becomes the next evaluation's state |

- **State input (owner: the previous evaluation's output).** The value a feedback edge reads in
  cycles-off mode is what its source produced in the **previous evaluation**, or `initial` on
  the first one. This is a true frame-to-frame delay, as in a stepped simulation.
  - It stays pure because the state is an **explicit, keyed value**, not a hidden cache. An
    evaluation is `run(inputs, state_in) -> (outputs, state_out)`.
  - The state is keyed by the path of group nodes plus the feedback edge's ID, and holds elements under their stable
    IDs, with the depths and pairs of §3.4 (bridge spike). Its content hash is part of the cache key, so equal state
    gives a cache hit, and early cutoff applies when `state_out` equals `state_in`.
  - A feedback edge that carries `Ref`s behaves like a resolve node (§3.1). Each entry
    is checked on the way in and reported as resolved, re-anchored or orphaned, because the
    elements it names may have changed upstream since the last evaluation.
  - **Feedback behind a side of a `switch` that isn't chosen is frozen** (PD-013). Only the chosen side is evaluated, and the
    other side's state stays as it is, so it goes on from there when it is chosen again.
  - States form a chain, so evaluating frame n needs state n-1. Random access needs
    checkpoints or baked states (OI-PC-8).
  - In cycles-on mode the state input is the **warm start** for iteration 0, so a changed input
    resumes from the previous solution (research §5, non-local solvers) and not from scratch.
- **Comparing the two modes.** The nodes, op-site IDs and seeds are identical in both runs, so
  the evaluation diff (§3.10) shows what iterating changed and not renumbering.
  - **Invariant to test:** cycles on with `max_iterations = 1` must give the same result, the
    same IDs and the same state as cycles off.
  - A sweep over `max_iterations` (1, 2, 4, ...) then measures what each extra iteration buys.
  - Iteration 0 keeps the ordinary IDs. An element first created in iteration k >= 1 gets the
    iteration index in its ID path, which is less stable and is flagged in the UI (OI-PC-8).
  - The cycle mode is an ordinary typed run parameter that only feedback edges read. A mode
    flip then invalidates only their dependents, and everything upstream of a feedback edge is
    shared between the two runs.
- **With cycles on**, the compiler finds strongly connected components (Tarjan). Each must
  **declare its iteration policy**: `max_iterations` (mandatory), an optional convergence
  predicate, and the update order (Jacobi or Gauss-Seidel, in a fixed canonical node order).
  - The compiler **lowers** the component to a bounded `iterate_until` in the IR. The evaluator itself
    still sees only an acyclic graph.
  - Each iteration's state is a value with its own key, so an edit reuses the iterations whose
    inputs are unchanged.
- **Non-convergence** is a diagnostic carrying the last iterate. The evaluator always reports non-convergence, and the
  result is still deterministic.
- **Nothing couples outside the graph, in either mode.** A read of a value the reader's own
  downstream nodes produce is a cycle, however it got there. For spatial-index reads (§3.8) the
  solver checks this at run time: a node whose recorded read region is later changed by one of
  its downstream nodes in the same evaluation is a **run-time error** naming both nodes and the
  region. The only way through is a declared feedback edge.
- **The group property is computed, never declared.** The compiler derives a `has_feedback`
  property for each group interface, transitive through nested groups, with the path to each
  feedback edge. A group with feedback is also **stateful**: it needs a state input and
  contributes to `state_out` (§3.9).
  - Authors don't write it, so it cannot go stale when a library group is edited.
  - It shows in the UI, and an evaluation diff reports a head update that adds or removes it.
  - An instance may assert `require_no_feedback`, a compile error if the group gains feedback.
    This gives a consumer a guarantee, and it is checked, so it cannot lie.
  - With cycles off, the evaluator still accepts a group with feedback and runs one pass on the group's state.
- **Recursion** of a group into itself is a cycle in the call graph, and is out of the first
  version (OI-PC-3).
- This reconciles the research recommendation (§6 of the evaluation doc: the outer graph stays
  acyclic and cacheable) with the owner's requirements. The evaluator sees only a DAG and
  explicit state.

### 3.6 Identity and randomness belong to the solver, not to nodes

- IDs are `H128(op site, discriminator)`, where the op site is a node ID with its depth (§3.4), and the discriminator
  can hold ids of parents. Each op declares which discriminator it uses (research §3.2). They share one naming scheme
  with the B-rep kernel.
- Randomness is counter-based (Philox, already in litestl). No node holds an RNG state.
  - A stream is keyed by the seed and a name that the node has as a parameter. It isn't keyed by the op site, whose
    depth would give a group other picks at another depth.
  - Which number of the stream a row gets depends on its **draw key**. The op that makes a row gives it one, from a number,
    an entry's key or the parent's draw key, and never from an id. Ids have a depth and a node in them.
  - **Inside a group** the seed is an explicit input of the group, and the instance's path is not
    part of the key (owner, 2026-12-20; PD-002 in
    [procedural-decisions.md](../procedural-decisions.md)). So equal instances can share results.
- Both already have a layout in DEC-009 and design 04, which the procedural layer extends.

### 3.7 Incremental, demand-driven, early cutoff, keyed collections

- Research P2 and P5: verifying traces with early cutoff, content-addressed immutable values with
  structural sharing, incrementality at keyed-collection granularity and not only per node.
- Determinism under parallelism: canonical order by stable key, never by completion order.
- **Collections and columns are built** (`proc/nodes/columns/`, value types `coll` and `column`; the ops are in
  [collections.md](../plans/2026-12-23-evaluator-core/collections.md)).
  - A row has an id, a draw key and named columns. Rows keep the order in which an op made them, and that order is part of the
    value. No id may come from a row's place.
  - A column on its own knows the ids of its rows, and ops match rows by id.
  - The cache works on whole collections so far, not on their rows. A list of ids keeps its sorted order, so comparing the ids
    of 100,000 rows takes about a millisecond ([times](../plans/2026-12-27-vegetation-stand-outcome/stage-1-ids.md#times)).

### 3.8 Dependencies are dynamic and region-keyed

- The owner has accepted this rule. The rule is part of the contract between L1 and L2, and a reader can easily miss the rule.
- A node that queries the world records **what it read**: a region (and LOD) of space, a set of
  keys, or a column. An edit then invalidates only readers whose recorded reads intersect it.
- Without this, one road edit invalidates every scatter node that touched the spatial index.
- ~~The core must support **ranged dependency keys**. They can't be added later without redoing the
  cache.~~ **Changed on 2026-12-28 (PD-041):** the cache has none. Results are found by the content of
  their inputs, and an op can keep results for parts of its input (`OpCall::keep`). The reasons are in
  [plan 8](../plans/2026-12-27-vegetation-stand.md#a-moved-road).
- The same records detect hidden cycles at run time (§3.5): a read region that a downstream node
  later changes within one evaluation is an error. Static analysis can't see this, because the
  cycle exists only in the data.

### 3.9 Op signatures carry metadata the solver relies on

- Purity, locality class and radius, discriminator, op version, cost hint, GPU eligibility
  (research P6, §4.1).
- Group interfaces and script bodies derive these by analysis, so authors don't write them by hand.
- **Purity includes explicit state.** An op is pure if its result depends only on its inputs and
  its declared state input. A hidden cache that survives between evaluations makes an op impure,
  and a native op that keeps one is a defect. Iterating native ops (erosion, WFC) are pure
  functions with a bounded internal loop, and must say so in their signature, because graph
  analysis cannot see inside them.
- A group's `has_feedback` and `stateful` properties are derived the same way (§3.5).
- **An op that makes copies says so** (`OpDef::copy_rows_input`), as the evaluator knows no op by name. It is for
  [RunOptions::copy_row_keys](procedural-assembly-copies.md#for-programs-the-key-of-a-copys-row) only, and no hash has it.

### 3.10 Provenance and diagnostics are part of the core

- Per-element provenance, "why did this recompute", and evaluation diffs (research P10).
- Specific to §3.1 and §3.5: dangling-ref reports name the edge, non-convergence reports carry
  the iterate history, and a hidden-cycle error names both nodes and the region.
- Diffs between cycles-on and cycles-off runs, and between a state chain's frames, are first-class
  outputs, because comparing them is the owner's purpose for cycles.

### 3.11 Schedule is separate from semantics

- CPU or GPU, cache tier, granularity and budgets never change results beyond a declared
  tolerance (research P12).
- **Two determinism tiers (owner: determinism is needed, but relaxed, faster code will be used
  most of the time).** Levels D0 to D4 are those of
  [determinism-and-identity §1](../research/procedural-systems/determinism-and-identity.md).
  - **Fast (the default):** hardware math, FMA and vectorisation allowed. It meets D0 and D1:
    the same build gives the same result run to run, independent of thread count and
    scheduling. It does not promise D2, so results may differ across machines and compilers
    within a declared tolerance.
  - **Strict:** `detmath`, no fast-math, no contraction, integer or quantised decisions. It
    meets D2 and is used for test fixtures, golden hashes and anything compared across machines.
  - Fast is not "nondeterministic". Thread-count independence (D1) is never relaxed.
- **Discrete decisions stay stable in the fast tier.** Whether something is placed, which rule
  fired, and topology are decided on quantised or integer values (research
  [determinism §1, "quantize before branching"](../research/procedural-systems/determinism-and-identity.md)).
  Continuous geometry may differ within tolerance across machines. A cross-machine difference
  then moves a vertex slightly and never adds or removes a tree.
- **The tier is chosen per run,** like the cycle flag (`RunOptions::tier`), so the same document can be run both ways and compared.
- **An op declares whether it is exact** (`OpDef::tier`, §3.9). `Exact` means the same bits on every machine. `FastOnly` is the default, so no
  op is called exact by accident.
- **A strict run is refused before it starts** if a definition that the root uses has an op that isn't exact, also behind a side of a `switch` that
  isn't chosen. The error names the node.
- **The cache has a limit** (`proc/run/cache.h`, 512 MB by default), counted by estimate. A body or another object counts once, however many results share it.
  - The parts that a type lists (`TypeFns::parts`) count once as well, such as a column that several collections share.
    [What a new type has to list](procedural-placements.md#types-whose-values-share-objects).
  - Results are thrown out only when a run has ended, also with an error, the longest unused first. So the limit never changes a result.
  - The key of an op that a plugin has also has its build ([more](procedural-plugin-ops.md)). Keys are made from content, so a lost result costs one call of its own op, or one rename, and what comes after it is found again. An op
    with a large grid needs the samples again for that, so the run needs its data source.
- **A run has a limit of its own** (`RunLimits::max_bytes`, 2 GB by default) for all values that it holds, because none can go before the run ends. It fails with
  `TooLarge` at the node that went over. Equal instances of a group share their objects, so each adds only its ids.
- **The tier isn't in the cache key yet.** An exact op gives the same in both tiers, so a strict run may use a cache that a fast run filled. Once an op has a
  strict and a fast version (the first one that needs `detmath`), the tier goes into the key. A strict result can then serve a fast request,
  and the reverse cannot.

## 4. Above the core (L2)

### 4.1 Spatial query system

- Already built, and not redesigned here: the face BVH and its region-aware queries
  ([spatial-queries.md](spatial-queries.md)). Research catalogue:
  [query-types-and-api.md](../research/attributes-and-queries/query-types-and-api.md).
- Principles it must meet to sit under the solver:
  - A query is a pure function of a snapshot and a query spec.
  - ~~Every query **reports its read region** for §3.8.~~ Not needed since PD-041.
  - Batch-first, with results carrying stable IDs.
  - One interface over heterogeneous sources: B-rep faces, heightfields, point sets, fields.
  - Lazy proxies refined on hit, with LOD chosen by the caller's error metric (research P7).
- **Built as ops** (plan 8): `query.inside`, `query.distance` and `corridor.clearance`, all on the level plane.

### 4.2 Shared sampling system (recommended: yes)

- **Built** (plan 8): `sample.lattice`, one random point in each cell of a fixed grid inside an area, and `prune.spacing`.
  They follow the stability rules below. The rest is a proposal.

- **Why one system:** the research already has at least four consumers, each of which would
  otherwise write its own.
  - Scatter and placement (vegetation, clutter).
  - Candidate sensor and drone positions.
  - Monte Carlo ray directions (acoustics, optics).
  - Test fixtures.
- **Shape:** a sampler is `domain × distribution × weights`, and its result is a keyed collection.
  - Domains: surfaces (area-weighted), volumes, curves by arc length, regions, lattices.
  - Distributions: uniform, jittered grid, Poisson disk or blue noise, low-discrepancy
    (Owen-scrambled Sobol).
  - Weights: fields or attributes.
- **Stability rules (research §3.2 item 3, HZD):**
  - Candidates live on a fixed world lattice, so a sample's ID is its lattice cell and sub-index.
  - A density mask then adds or removes candidates and never renames survivors.
  - Place/don't-place decisions are made on quantised values, so they don't flip with
    floating-point noise.
  - Results are independent of tile size.
- **Same keyed streams** as §3.6. A sampler never takes a global RNG.

## 5. Deliberately not in the core

- No domain ops (roads, buildings, terrain).
- No node editor. The front-end builds the text IR.
- No bundled sensor simulation.
- No LOD or design-record machinery (research P8) and no override layers (P9). Both build on this
  core and are specified separately. This doc only reserves the resolve-node hook for overrides (§3.1).

## 6. Open items

- ~~**OI-PC-1: script language.**~~ Closed: in-house (owner, 2026-12-05).
- ~~**OI-PC-2: cycle flag granularity and a group marker.**~~ Closed (§2.2, §3.5): the switch is
  a document or run setting, every back-edge is a tagged feedback edge, and the group property
  `has_feedback` is computed by the compiler. A fresh-context agent examined the question. Its
  findings, which §3.5 adopts:
  - A declared marker goes stale. Cycles can arise from composition (two acyclic groups wired
    into a loop), through the spatial index, and from head updates of a library group.
  - The draft gave no acyclic reading of a cyclic workflow. Feedback edges with a state input
    supply it.
  - Putting the mode in every cache key would invalidate everything on a flip. Treating it as a
    run parameter read only by feedback edges avoids that.
  - A group that offers a cyclic and an acyclic implementation behind one interface is a valid
    pattern, but it renames every inner element, so it is not the main mechanism.
- **OI-PC-3: recursion.** The owner's answers say what cycles are for (comparison), not whether
  recursion (a group instancing itself, as grammars do) is wanted. Recommendation: not in the
  first version. Research §6 has dedicated constructs for grammar recursion, and the IR can add
  them later without touching the cycle machinery.
- ~~**OI-PC-4: hard error or warning** for a literal `Ref` parameter?~~ Closed: hard error
  (owner, 2026-12-05).
- ~~**OI-PC-5: where does L1 live?**~~ Closed: in UberTopo, in its own directory and target,
  depending only on litestl and `ident/` (owner, 2026-12-16; §2.3, DEC-027). It was deferred on
  2026-12-05 with the same dependency rule, so a later move to litestl stays cheap.
- ~~**OI-PC-6: determinism for scripts.**~~ Closed: two tiers, fast by default (§3.11).
- ~~**OI-PC-7: BVH read regions.**~~ Closed: queries don't report regions (PD-041, §3.8).
- **OI-PC-8: state chains and identity inside iterations.** Opened by §3.5.
  - **Random access.** Evaluating frame n needs state n-1. Options: checkpoint every k frames,
    bake states to the content-addressed store, or require evaluation from the start. The cost
    is storage against replay time.
  - **State size.** A state that holds whole worlds is large. Structural sharing should make
    unchanged elements free, and this needs measuring.
  - **IDs of elements created in iteration k >= 1.** §3.5 adds the iteration index to the ID
    path. That is less stable, and an override anchored on such an element can orphan. Check
    whether the ops that matter can instead use a semantic discriminator.
  - **State when the document changes.** If an edit renames or removes a feedback edge, its
    state is orphaned. Recommendation: report it, and fall back to `initial`.

## 7. Next steps

- Owner answers OI-PC-3 (low priority, with a default above). OI-PC-5 is closed (§2.3).
- Of the feedback work, the graph without cycles and feedback edges with state (cycles off) are done. Iteration (cycles on)
  and the `max_iterations = 1` equivalence test remain.
- The bridge spike of §2.3 is done ([outcome](../plans/2026-12-23-bridge-spike-outcome.md)): from a
  `GraphDef` to IR text to a result, then the same text run by a program without coredcc.
- The evaluator's plan is done too ([outcome](../plans/2026-12-23-evaluator-core-outcome.md)). The placement record is built
  ([outcome](../plans/2026-12-24-placement-record-outcome.md)). The [tasklist](../plans/procedural-tasklist.md) has what follows: the generators.
- Not planned yet: the script language, cycles on, and the rest of L2's sampler.
- Each plan gets a fresh-context pressure test before any code.
