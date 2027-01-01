# Procedural systems: decisions

The owner's decisions on the procedural systems, newest last. Work items are in the
[master tasklist](plans/procedural-tasklist.md).

- Each entry quotes the owner. Readings and consequences are marked as such, and are open to correction.
- Earlier decisions stay where they are: DEC-025 (scripting, cycles, feedback edges, determinism tiers, wired
  IDs) and DEC-027 (where the evaluator lives) in [decisions.md](decisions.md), with the owner's words in
  [procedural-core.md](design/procedural-core.md) §2.

## PD-001: The skeletal system lives in coredcc, deformation in UberTopo (2026-12-20)

> ok for the skeletal system, I suppose it should live in coredcc with deformation code in ubertopo. we
> already plan to author the graphs there anyway. we'll design the exact system later.

- The owner decided to put the skeletal system in coredcc and the code that deforms geometry in UberTopo. The
  exact design comes later.
- **Reading:** "skeletal system" covers skeletons, poses, animation curves and their editing.
- **Consequence of DEC-027:** UberTopo's deformation code can't include or link coredcc, so it takes the pose as
  plain data (joint transforms and weights, say).
- **For the later design:** a simulation that runs without coredcc can't evaluate a skeleton. It would need poses
  baked beforehand or supplied by the simulation itself.

## PD-002: Randomness in a group comes from an explicit seed input (2026-12-20)

> group randomness comes from an explicit seed yes.

- **Decided:** a group's randomness is driven by a `seed` input, not by the group instance's path.
- **Why:** group instances with equal inputs can then share cached results. With path-based seeding they never
  could.
- **Consequence:** two instances with the same seed and inputs come out identical.
- **Proposed, not decided:** the editor gives each new instance its own seed.
- **Changes** [procedural-core.md](design/procedural-core.md) §3.6, which keyed randomness by op site.

## PD-003 to PD-008: The minimum set of generators (2026-12-20)

> yes to all six

The answer is to six questions put to the owner on [procedural-generators.md](design/procedural-generators.md)
(its §8). Each question came with a recommendation, and "yes" accepts it. The wording below is mine.

### PD-003: The minimum set, with buildings first
- The set, in order: simple building, barriers and power lines, terrain tile with one road, vegetation stand,
  small fenced site.
- The first generator is the simple building.

### PD-004: Building interiors are empty, with one region per storey
- Walls are single faces that carry a thickness attribute, so an open window leads into a room.
- The generator states the occupancy of each region (DEC-028).

### PD-005: Operators that make a new body may use the bulk builder
- Operators that change an existing body stay plain functions over `Editor<C>`.
- The rule in `CLAUDE.md` is reworded to say so.

### PD-006: The straight skeleton comes right after the minimum set
- Until then, pitched roofs work only on rectangular plans, and other footprints get flat roofs.

### PD-007: Water comes after the straight skeleton
- Bodies of water are in the requirements, so this is a known gap until then.

### PD-008: Generators build in `Lattice` coordinates
- Booleans take only `Lattice` operands.
- We still have to design how the quantum is chosen for each prototype and body.

## PD-009: Fastening and mating are one op, `place.mate` (2026-12-20)

> yes that makes sense

- This answers "should `place.fasten` and `place.mate` be one op?"
- Stage 2 ships `place.mate` with the fastened type only. Stage 5 adds revolute and slider, with values and
  limits.

## PD-010 to PD-012: The bridge spike's three questions (2026-12-23)

The questions are in the spike's outcome, `docs/plans/2026-12-23-bridge-spike-outcome.md` (pull request #7), under "For
the owner". The owner answered them in forge-planner's session, so the words here aren't theirs. The host strategy
records the answers in its §7 (coredcc `1837af3`).

### PD-010: Lists of records can be parameters
- **Decided:** a list such as a road's lanes or a profile's corners can be one parameter of a node.
- **Decided:** an entry that has a number linked to another node stays a node of its own.
- **Why:** with a node for each entry, 25 of G2's 115 nodes and 25 of G3's 38 were list entries. A list could replace
  15 of them in G2 and 18 in G3.
- **Still to design,** in plan 3 (the evaluator core): lists in the graph's text, the op table and the bridge.

### PD-011: An enum can be an input of a group
- **Decided:** coredcc gets enum sockets before G2 is built. forge-planner plans them.
- **Until then** a graph uses a number, such as -1 or 1 for the side of a road.
- **Done** (2026-12-24, coredcc `9f51321`): `register_proc_graphs` makes a socket type for each enum that an op has as an input or output. A group's
  input can have such a type too. The document stores the item's name.
  - **A stored name that is no item** is an error that names the definition, the node and the input, as for parameters (PD-016). An interface's
    default counts only where it is used.
  - **An enum is registered once.** Another op table with the same enum and other items is refused.
  - **No op of `proc/nodes/` has an enum input yet.** The enum fields of `NAME.add` are still parameters, though they could be inputs now.

#### For forge-planner: what the text needs from an enum socket
Enum parameters already work this way in the spike. Points 1 to 5 are needed. The last is only a wish.

1. **The text holds the item's name,** never its number. Hashes use the names of the enum and of the item too, since a
   number depends on the order of the items. So the bridge has to get from a socket's value to the item's name.
2. **The enum type needs a name of its own.** A group's input is written with the name of its type, and a link needs the
   same type at both ends. Two enums with the same items but different names are different types.
3. **coredcc has to let an enum type be registered at run time, by its name and list of items.** The bridge makes its
   node types from the op table, so no C++ enum stands behind these enum types. Payload sockets need a separate C++
   type for each socket type, so payload sockets can't carry these enums.
4. **The bridge has to be able to read an enum's items from its socket type.** The bridge then compares these items
   with the items in the op table and refuses any difference.
5. **Every place that holds a value has to take an enum:** the literal of an input without a link, the default of an
   input of a group, and the inputs and outputs of nodes and groups.
6. coredcc should not offer any conversion between enum and int or from one enum type to another. `proc/` converts only int and float.
   If coredcc allows a link that needs one of these conversions, the bridge will refuse the link.

### PD-012: The samples of large terrain are kept outside the text
- **Decided:** the text names a large set of samples by its hash, and doesn't hold the samples.
- **Consequence, known to the owner:** running such a graph needs the data as well as the text.
- **Why:** as text, the samples reach the 8 MB limit at about 350 × 350.
- We still have to design how the data is stored and found. We also have to choose the size at which a set of samples moves out of the text.

## PD-013 to PD-017: The evaluator core's five questions (2026-12-23)

> Yes recommendations are good

The owner approved [plan 3](plans/2026-12-23-evaluator-core.md) with its five recommendations. The alternatives are in the plan, under "For the owner".

### PD-013: Feedback behind a side of a `switch` that isn't chosen is frozen
- **Decided:** its state stays as it was when the side last ran, and goes on from there when the side is chosen again.
- **Consequence:** a value that a read gives can be many runs old. This makes DEC-025's "the previous evaluation's output" more precise.

### PD-014: One level of lists for now
- **Decided:** a list parameter can't hold lists.
- **Consequence:** this narrows PD-010. A road's lanes stay nodes, and the widths of a lane become a list parameter.
- A second level can be added later without changing old texts.

### PD-015: Samples leave the text above 4,096
- **Decided:** a grid of up to 4,096 samples (64 × 64) stands in the text. A larger one is a file in a folder, named by its hash. The count alone decides.
- This settles what PD-012 left open.

### PD-016: A stored parameter that no longer fits its definition is an error
- **Decided:** for every parameter, with the node and the parameter in the message. The stored value stays in the file.
- **Consequence:** a graph that runs today with a default in place of such a value is refused until someone corrects it.
- **Editing one** (since 2026-12-24, coredcc `4a895c4`): coredcc refuses edits inside a stored list that no longer fits. Only setting the whole list replaces it.

### PD-017: The promise to read old graph texts starts after plan 5
- **Changed on 2026-12-30:** old graphs no longer have to give the same result ([PD-052](#pd-052-old-graphs-may-give-another-result-and-are-migrated-2026-12-30)).
- **Narrowed on 2026-12-30:** only documents go on loading after an op has changed. A graph text of an older version is refused ([PD-054](#pd-054-the-migrations-plan-is-approved-2026-12-30)).
- **Decided:** until then a text is made again from its document. A text that was kept without its document may become unreadable.
- **Started** on 2026-12-24: [the promise, its files and its test](design/procedural-ir-text.md#old-texts).

**Shown to the owner with the questions, without an objection:** the rows of a collection keep the order in which they were made, and the default limits are
512 MB for each worker's cache and 2 GB for each run.

## PD-018: An assembly can be copied as a whole, from plan 9 on (2026-12-24)

> presumably we are going to build assemblies right, the question is just when?

The session recommended plan 9, and asked whether to write that into the plan and the tasklist. The owner:

> yes

- **Decided:** a finished assembly, such as a gate with its posts, can become one part and be copied as a whole. [Plan 9](plans/procedural-tasklist.md) builds it, together with the joints.
- **Until then** an assembly is several tables that refer to each other ([plan 4](plans/2026-12-24-placement-record.md)). This answered one of plan 4's questions before the plan was approved (PD-022).
- **Consequence:** coredcc's list of instances should leave room for it.

## PD-019 to PD-021: The placement record's other questions (2026-12-24)

> for 3, presumably that should be user-controllable but default to mirrored.  for 1 that's fine but explicitly pick a plan
> to do size in (instances should support rotation too).  for 2 that's fine.

The questions are in [plan 4](plans/2026-12-24-placement-record.md), under "For the owner". The quote uses the question numbers from the chat. The chat's number 1 means the plan's question 1, its number 2 means question 3, and its number 3 means question 4.

### PD-019: Instances can be turned from plan 4 on, and get a size of their own in plan 8
- **Decided:** each instance can have any rotation. A size of its own comes later, in a named plan.
- **The plan I picked:** [plan 8](plans/procedural-tasklist.md), vegetation, whose trees are the first to need it.
- **For plan 8 to settle:** one factor for all directions or one for each, and what a size does to connectors and to parts that are attached.

### PD-020: Two connectors meet face to face
- **Decided:** the direction of each connector points out of its own part, and a mate turns the two against each other.

### PD-021: A part on a mirrored parent is mirrored, unless the user says otherwise
- **Decided:** mirrored is the default, and the user can switch it off for a part, such as a sign with text.

## PD-022: Plan 4, the placement record, is approved (2026-12-24)

The session asked whether to build plan 4 on a new branch, and whether to make the sorting of ids faster first, in a pull request of its own. The owner:

> yes do the row id sorting fix then begin plan 4

- **Decided:** draft 3 of [plan 4](plans/2026-12-24-placement-record.md) is built, in its six stages.
- The owner knew that the changes of draft 3 had no further check by a fresh agent.

## PD-023 to PD-026: Plan 5, the simple building (2026-12-24)

> yes begin plan 5 with those recommendations

The questions are in [plan 5](plans/2026-12-24-simple-building.md), under "For the owner". The session gave them in the chat with its recommendations, and the owner accepted all three.

### PD-023: One building for each run of a graph, for now
- **Decided:** a graph makes one building. Plan 9 repeats a graph for each row of a table (`group.map`).
- **Until then** a scene with ten buildings uses the group ten times. This narrows G1's description, which takes a collection of footprints.

### PD-024: A `shape` while a part is made, a `body` at the end
- **Decided:** ops that make geometry work on the type `shape`: points, faces and tables. `body.finish` makes the cell complex once, as the type `body`. A prototype takes only a `body`.
- The owner knows that `shape` adds one more type to learn, and that `body.finish` is a last step that users must not leave out.

### PD-025: Copying placed parts into one body moves to plan 6
- **Decided:** `body.realize` is built in [plan 6](plans/procedural-tasklist.md), whose poles and cross-arms are the first parts that touch.
- **Why:** parts that touch can't simply be put into one body. They have to be joined by a Boolean, or refused.

### PD-026: Plan 5 is approved
- **Decided:** draft 2 is built, in its five stages. The owner knew that no fresh agent had checked the changes of draft 2.

## PD-027 to PD-030: Plan 6, barriers and power lines (2026-12-24)

> yes

The questions are in [plan 6](plans/2026-12-24-barriers-and-power-lines.md), under "For the owner". The session gave them in the chat with its recommendations, and asked whether to build the plan with these on a new branch.

### PD-027: A power line is several tables of placed parts, not one body
- **Decided:** poles, arms, insulators, wires and posts are tables of instances. `body.realize` joins the solid parts into one body where a program needs that.
- As a consequence, `body.realize` never puts wires into the joined body. A program that needs both the body and the wires gets them separately.

### PD-028: What an op in the kept texts lacks gets a new op with another name
- **Until migrations are built:** then an op can change ([PD-052](#pd-052-old-graphs-may-give-another-result-and-are-migrated-2026-12-30)).
- **Decided:** no reader for several versions of an op for now. It can come when an op really has to change.
- The first op to need such a change is `body.set_columns`, for the porosity of a fence.

### PD-029: A type `assembly` holds several tables that belong together
- **Decided:** `body.realize` takes it. Plan 9 can use it to copy an assembly as one part (PD-018).

### PD-030: Plan 6 is approved
- **Decided:** draft 2 is built, in its five stages. The owner knew that its changes were checked only by the author, by reading, except for the way swept faces are split.

## PD-031 to PD-034: Showing generated output in a document, milestone K1 (2026-12-24)

> for 3, yes that's correct.

> yes those recommendations are fine

The questions are in [the plan](plans/2026-12-24-generated-output.md), under "For the owner". The first answer was to question 3. The second was to questions 1 and 2, and to whether to build the plan in UberTopo and forgedcc after plan 6.

### PD-031: The block that shows a graph's output is saved, with only its recipe
- **Decided:** `ubertopo.Generated` saves which graph and which output it shows, never the output. This replaces "one Transient block" in coredcc's strategy, for which no reason was found.
- **Price:** the ops in saved graphs have to go on working (PD-017).
- **Not decided:** what shows the tiles of a large world.

### PD-032: One mesh first, instances later in the same block
- **Decided:** the first building is drawn as one mesh. Instances need a plan of their own in forgedcc. In the plan they come after the selection of faces. Neither depends on the other.

### PD-033: A graph that fails shows nothing
- **Decided:** the block is empty and says which node failed and why. forgedcc warns about it.
- **Changed by PD-044:** only the blocks whose output needs the failed node are empty.

### PD-034: The plan is approved
- **Decided:** draft 2 is built after plan 6, in UberTopo and forgedcc. The owner knew that it wasn't checked whether forgedcc builds with the new coredcc, and that G1 hadn't been made from a script.

## PD-035 to PD-037: Plan 7, a terrain tile with a road (2026-12-26)

> Yes recommendations look good begin

The questions are in [plan 7](plans/2026-12-25-terrain-and-road.md), under "For the owner". The session gave them in the chat with its recommendations, and asked whether to build the plan with these on the branch `procedural/terrain-road-plan`.

### PD-035: Ground and road are smooth curved faces
- The owner decided to build each tile as one `body` with curved faces instead of flat triangles.
- **Price:** curved ground can't be cut or joined with other solids. A cellar or a level building site needs an op that doesn't exist yet.

### PD-036: The ground is a solid block of earth
- **Decided:** a tile has sides and a bottom, 20 m deep unless changed. A cut view then shows earth, and a simulation can ask whether a point is below ground.

### PD-037: Plan 7 is approved
- **Decided:** draft 2 is built, in its seven stages. The owner knew that the prototypes didn't use the type `body`, that no real elevation data was tried, and that only its author had checked the change of the proof in `curves/deviation.cc`.
- We promised that a fresh agent will review the change to `curves/deviation.cc` before it goes in.

## PD-038: Bumpy ground may be slow for now (2026-12-26)

> Yes i accept the speed open a pr

The question came after [plan 7](plans/2026-12-25-terrain-and-road-outcome.md#times-and-sizes) was built. The stop rule of the plan asked for it, because some measurements on bumpy ground were above the stop limits.

- **Decided:** plan 7 is finished with these times. A tile of 2 km whose neighbouring samples differ by up to 0.6 m takes about 3.9 s for a first run and 3.2 s after a change of the road. The goals were 2.5 s and 2.1 s.
- **Rejected for now:** splitting the two faces of ground beside the road, so that more work runs side by side. It would change which faces a tile has.
- **Later:** coarser triangles would help the time and the memory. They belong in the plan for large worlds.

## PD-039: Wires as copies: two simple answers (2026-12-26)

> yes to both

Both questions are from the plan [wires as copies](plans/2026-12-26-wires-as-copies.md#for-the-owner). The owner had pictures of a prototype.

- **A click on a wire selects the object** and doesn't name the wire. A name would need a list of wires in the document's paths, with its own rules for undo and for wires that are gone. It can be added later without a change of saved documents.
- **Thin wires may look rough for now.** A picture with one sample shows far wires as dotted lines and shows the shadow of a wire on the ground as a row of spots. Making that better is work on forgedcc's renderer, for all thin things.

## PD-040: Repeated bodies as copies (2026-12-26)

> Yes those decisions are fine, begin

The three questions are in the plan [bodies as copies](plans/2026-12-26-bodies-as-copies.md#for-the-owner).

- **All three steps are built now, in this order:** the faster cut view in forgedcc, wires kept between edits, then copies of detailed repeated bodies.
- **Pictures from the software renderer may get somewhat slower** with copies. If an ordinary picture of the power line gets more than 25% slower there, the setting stays off and we look again.
- **With outlines on, a line may appear** where two detailed repeated bodies touch flush.
- **Promised:** a fresh agent checks each step before it is built.

## PD-041: Plan 8, a vegetation stand (2026-12-28)

> Yes

The question was whether [plan 8](plans/2026-12-27-vegetation-stand.md#for-the-owner), draft 2, is approved with both recommendations, so that building starts.

- We decided not to add ranged keys to the cache. Section 3.8 of the core's design asked for ranged keys, so that moving a road recalculates only what is near the road. Plan 8 gets nearly the same effect by placing the plants before the road is considered, and by finding results by their content. This closes OI-PC-7.
  - The owner knew that the cache still remakes a large result (such as the whole tile's ground) as a whole. The owner also knew that we can add region tracking later through values that ops keep.
- **One size for each instance,** the same in all directions. A part that is attached to a resized one keeps its own size.
- **Known:** the shares of the species that stand differ from those that the user states, and a small change of a share or a radius replaces many plants.
- **After stage 9, on the same day:** the owner accepted about 1.2 s for a moved road on the 2 km tile, let the stop limit of the block's update leave out the road and the ground, and approved the extra stage 9b ([the plan](plans/2026-12-27-vegetation-stand.md#7-times-memory-and-the-stop-rule)).

## PD-042: Plan 9, a small fenced site (2026-12-28)

> For 1 yes. For 2 do the per instance pose thing now. Yes to 3.

The three questions are in [plan 9](plans/2026-12-28-small-site.md#for-the-owner), draft 2. The session asked whether the plan is approved with its recommendations and may be built on the branch `procedural/small-site`.

- **Approved:** draft 2 is built, with a change in question 2.
- The plan joins a paved drive to the road. Because the drive has its own body, viewers can see a seam where the drive meets the road. Later work may instead end the road at the gate or build a real junction.
- **Each copy of a finished assembly can have its own pose,** and plan 9 builds it. The session had recommended to leave it out. Example: 12 copied camera masts look in 12 directions. The owner knew that it takes about one more stage.
- **Four things wait:** arrays, `merge`, moving an outline inwards, and buildings from a table that aren't rectangles.
- **Known:** picking and cutting of the moving parts, and everything in forgedcc, weren't tested before the approval.

## PD-043: A road that digs into a building's ground is an error (2026-12-28)

> yes

Stage 5 of plan 9 found that a road which runs through the compound cuts into the level ground under buildings, and that nothing reports it. The plan lists such a finding among its stop conditions. The session asked whether to add a small op that checks this and names the building, or to leave only the warning in the guide.

- **Approved:** the new op, as an extra stage 5b of [plan 9](plans/2026-12-28-small-site.md#5-stages).
- **Why a new op:** `corridor.fit` is in kept texts and can't get inputs (PD-017).
- **Left as it is:** other parts that stand in each other, such as a building on the fence, aren't reported. That would be a plan of its own.

## PD-044: An error in a graph hides only what depends on it (2026-12-28)

> btw define 'mistake'

> yes

The three questions are in [the plan](plans/2026-12-28-failed-outputs.md#2-for-the-owner), draft 2. The session first explained that a mistake is an edit after which the graph reports an error, and which kinds there are. Then it asked whether the plan is approved with its three recommendations and may be built on the branch `procedural/failed-outputs`.

- The owner approved the following rule: a failed output shows nothing, and the graph's other outputs stay. This changes the text of PD-033, "a graph that fails shows nothing". Its reason stays: the same document always gives the same picture.
- **The last good output isn't kept.** The session had suggested that after plan 9 without naming PD-033. It can come as a setting of the host once forgedcc has a window.
- A block that shows all of a graph's outputs stays empty if any one output fails.
- **If an output that no object shows has an error, forgedcc gives a warning.**
- **Known:** an error found before the run still empties all blocks. The warning, and anything in forgedcc beyond the table of the plan's section 3, hadn't been tried.

## PD-045: A clicked part gives the key of its row (2026-12-28)

> yes to both questions, begin the plan

The two questions are in [the plan](plans/2026-12-29-clicked-rows.md#2-for-the-owner), draft 2. The session gave them in the chat with its recommendations, and asked whether to build the plan on the branch `procedural/clicked-rows`.

- **Approved:** a face gets two members. `rowKey` has the key of its own row, and `copyRowKey` the key of the row of the copy that it belongs to.
- **Approved:** forgedcc gets a function that lists the rows with such a key, and says for each what it is for.
- **Known:** a copy inside a copy gives only the outer row. Trees, fence posts, the ground, the drive and wires give none. The function searches by text, so a general key also finds rows that have nothing to do with the part.

## PD-046: A command lists parts that stand in each other (2026-12-29)

> yes

The two questions are in [the plan](plans/2026-12-29-parts-in-each-other.md#for-the-owner), draft 2. The session gave them in the chat with its recommendations, and asked whether to build the plan with both on the branch `procedural/parts-in-each-other`.

- **Approved:** the list also has overlaps that are meant, such as posts in the fence. No graph has to state what may touch.
- **Approved:** the first version compares only generated parts, and not objects that somebody placed beside them.
- **Known:** finding the material that a part goes through was slower than the comparison in the prototype. If it stays so, the session stops and asks.

## PD-047: Wires between copied masts come from a join by equal columns (2026-12-29)

> yes

The two questions are in [the plan](plans/2026-12-29-wires-between-copies.md#2-for-the-owner), draft 3. The session gave them in the chat with its recommendations, and asked whether to build the plan with both on the branch `procedural/wires-between-copies`.

- **Approved:** the ops `assembly.table` and `attr.join_equal`. No second op copies an assembly and links the copies.
- **Approved for now:** masts placed one by one get their order from a line through them. An op that links the rows of a list can be added later.

## PD-048: Two tables are put together with `merge` (2026-12-29)

> yes, both recommendations sound good

The two questions are in [the plan](plans/2026-12-29-merge-tables.md#for-the-owner), draft 2. The session gave them in the chat with its recommendations, and asked whether to build `merge` on the branch `procedural/merge-tables`.

- The owner approved that the op reports an error when only one of the tables has a column, and that the error names the column. The switch `common_only` leaves out all such columns. Known columns of placements are filled in.
- The owner approved that a row of one table may draw the same random numbers as a row of the other table. The guide says that this can happen.
- **Known:** the filled `copy_of` wasn't in the prototype. Faces of joined bodies can also get equal random numbers, and drawing before the merge doesn't help there.

## PD-049: Shapes twist and bend in graphs (2026-12-29)

> Yes

The four questions are in [the plan](plans/2026-12-29-graph-bending.md#questions-for-the-owner), draft 2. forge-planner gave them in the chat with its recommendations, and asked whether to approve the plan with all four and a check of the volume, and to start the first stage.

- **Approved:** the ops `shape.twist` and `shape.bend`, twist first.
- **Approved:** they choose one band for each 10 degrees, unless the graph gives a number. With the automatic number, a new angle can give cut faces new keys.
- **Approved:** tables of placed parts twist and bend too, as a last stage. (Built as `place.twist` and `place.bend`: [outcome](plans/2026-12-29-graph-bending/stage-5-places.md).)
- **Approved:** a small op that lets `sweep` follow arcs, in a plan of its own.
- **Approved, to be tried first:** `shape.twist` compares the volume before and after, and refuses a result that is clearly wrong.
- **Known:** one thin wall with windows on one side only can still come out wrong in a large building, and nothing reports it. More bands fix it.

## PD-050: One object for a whole line, and `assembly.merge` (2026-12-30)

> yes to #1, also for #2 so that operation now

The two questions are in [the plan](plans/2026-12-29-one-line-object.md#for-the-owner), draft 2. The session gave them in the chat with its recommendations. It read "so that operation now" as "do that operation now".

- **Approved:** a line with several kinds of mast is one object, so that a click selects all of it. Known: an error in the wires then hides the masts too, and a cut no longer reports a wire that goes through a mast.
- **Approved:** an op that puts two assemblies together, now and not later as the session had recommended.

## PD-051: The drive joins the road (2026-12-30)

> yes to both

One of the two questions was whether to approve [the plan](plans/2026-12-30-drive-joins-road.md), draft 2, with both recommendations. The other was about a pull request in forgedcc.

- **Approved:** the road's lane gets wider where the drive arrives, and a closing piece fills the rest. The drive stays a separate part. The owner did not choose to make the road and the drive into one body.
- **Approved:** the example `small_site` changes. Its frozen copy `kept/small-site-1` stays as it is.

## PD-052: Old graphs may give another result, and are migrated (2026-12-30)

> ok remove the old-graphs-give-same-result rule and spawn an agent to write a plan for a migration system for loading old graphs.

The owner had asked why `sweep` can't get an input for its fineness.

- **Decided:** a later version of UberTopo may give another result for an old graph. This ends the second half of PD-017's promise.
- **Decided:** a plan for migrations is written, so that old graphs load after an op got other inputs, parameters or a new version.
- **Reading:** forgedcc must keep loading graphs that users saved earlier. So until migrations are built, an op in a saved graph keeps its version, inputs and parameters, as the reader refuses anything else. Its results may change now.
- **Reading:** a result shouldn't change by accident. The tests of the kept texts still compare results. Whoever changes one on purpose updates the expected value and says why in the commit.

## PD-053: `curve.chords` lets `sweep` follow a bend (2026-12-30)

> yes

The two questions are in [the plan](plans/2026-12-30-sweep-arcs.md#questions-for-the-owner), draft 2. The session gave them in the chat with its recommendations. It asked whether to build `curve.chords` with the defaults 2 cm and 5 degrees, and to open a pull request.

- **Approved:** the new op `curve.chords` turns a path with bends and a height profile into short straight pieces. `sweep` stays as it is.
- **Approved:** by default the pieces stay within 2 cm of the path and turn by at most 5 degrees. Each graph can choose other numbers.
- **Known:** a material that was set on one piece by a click moves when the fineness changes. Materials by class don't.
- **Known:** `sweep` still refuses a very short bend beside a much wider one, if the rail is on the inside.

## PD-054: The migrations plan is approved (2026-12-30)

> yes

The three questions are in [the plan](plans/2026-12-30-graph-migrations.md#questions-for-the-owner), draft 2. forge-planner gave them in the chat with its recommendations, and asked whether to approve the plan with all three and to start stage 1.

- The owner approved migrating only documents and leaving graph texts unmigrated. This narrows PD-017's promise, which covered both. It takes effect when stage 2 is built.
- **Approved:** coredcc gets the function that runs when a graph is loaded. The owner had put off a similar one, stage G6, on 2026-12-13.
- **Approved:** a migrated document doesn't count as changed.

## PD-055: Buildings with other outlines (2026-12-30)

> Yes

The four questions are in [the plan](plans/2026-12-30-other-outlines.md#for-the-owner), draft 2. The session gave them in the chat with its recommendations and asked whether to build the plan with them.

- **Approved:** `profile.inset` gives an error if an outline falls apart, and names the distance at which it does.
- The owner approved that `roof.pitched` accepts any outline and puts gables at the ends of wings without being told where.
- **Approved:** very finely divided round outlines may be refused, with an error that asks for fewer sides.
- **Approved:** one building of `small_site` becomes L-shaped with a pitched roof. The frozen copy `kept/small-site-1` stays as it is.

## PD-056: Lakes and rivers (2026-12-30)

> Yes

The four questions are in [the plan](plans/2026-12-30-water.md#for-the-owner), draft 2. The session gave them in the chat with its recommendations and asked whether to build the plan with them.

- **Approved:** a level is stated for each lake and a line for each river. Working them out from rain can come later.
- **Approved:** water is a body of its own that reaches a little into the bank, up to 3.5 m with samples 5 m apart.
- **Approved:** water looks opaque at first. See-through water gets a plan of its own in forgedcc.
- **Approved:** a road crosses water on a dam. Bridges and culverts come later.

## PD-057: An op for river beds (2026-12-31)

> yes

The question in the chat was whether to add the op `terrain.channel` and use it for the river in the example. The first pictures had shown ragged banks.

- **Approved:** `terrain.channel` digs the beds of rivers ([stage 4b](plans/2026-12-30-water/stage-4b-channel.md)). `terrain.level_along` stays as it is, for roads and drives.

## PD-058: Bridges and culverts, with a real tunnel (2026-12-31)

> Do that except for #2 make a real tunnel

The three questions are in [the plan](plans/2026-12-31-bridges.md#for-the-owner). The session asked whether to build it with its recommendations.

- **Approved:** a plain beam bridge first. Arches and trusses can come later.
- **Changed by the owner:** a culvert is a real tunnel through the dam, not a recess.
- **Approved:** `lake_and_river` keeps its dam. A second, smaller example gets a bridge and a culvert.
- **Added on 2027-01-01** ("Yes" to both recommendations of the session):
  - A culvert wider than 12 m is refused by default. An input changes the limit.
  - Its head wall is level and stands slightly above the slope. This is tried with a prototype first. If it fails, the wall's upper edge follows the slope.
