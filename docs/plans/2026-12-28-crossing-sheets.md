# Sheets that cross each other on purpose

Status: **approved by the owner and pressure-tested** (2026-12-28, [what survived and what broke](#pressure-test)). **Stages 1 to 4 of 5 are built** (outcomes: [stage 1](2026-12-28-crossing-sheets/stage-1-regions.md), [stage 2](2026-12-28-crossing-sheets/stage-2-rule.md), [stage 3](2026-12-28-crossing-sheets/stage-3-commands.md), [stage 4](2026-12-28-crossing-sheets/stage-4-speed.md)). The warning of `make` (question 3) is built too: [outcome](2026-12-28-crossing-sheets/make-warning.md).

- **The owner's decision:** "we do need crossing sheets to be supported." How is open, and this plan proposes an answer.
- **A sheet** here is an open surface that encloses nothing: leaf cards, grass, overlapping cloth, banners.
- **Built after** [2026-12-28-faster-set-positions.md](2026-12-28-faster-set-positions.md) and its stage 3, a temporary box tree for large edits.
- Claims are marked **[run]** (tried in an experiment), **[read]** (from the code) or **[inferred]**.

## The proposal in short

- **A face can carry a mark: it may cross other faces.** Nobody has it unless an author asks for it.
- **Two faces may cross if both have the mark and neither bounds a solid.** All other pairs are refused as today: sheet with solid, solid with solid, and a marked sheet with an unmarked one.
- **If a marked face becomes part of a closed solid,** it is checked again at that moment. If it crosses anything, the whole command is refused. One case escapes this and is reported by `validate` instead: a sheet that is
  joined to the solid by edges and also passes through its wall ([below](#when-marked-faces-become-part-of-a-solid)).
- **Agents learn of it from the refusal.** The message says that crossing can be allowed, and with which command. `validate` says how many faces have the mark and which pairs cross.
- **It costs no time:** in the prototype, a mesh of 100,000 triangles that cross a lot took no longer than one without crossings, once such faces have a search tree of their own.

## What is refused today, and why

- **A commit that makes two faces of one complex meet** anywhere except in the edges and corners they share is refused with `FaceIntersection`. `validate_global_grid` (`topo/validate_grid.cc`) looks only at the faces that the edit
  touched. `validate` looks at all of them (`topo/validate_geom.cc`).
- **It makes no difference between sheets and solids.** Touching counts too: a sheet that stands on another, or lies flat on it, is refused.
- **Making a mesh isn't checked.** `ubertopo.complex.make` accepts faces that cross and says nothing [read] (since then it [warns](2026-12-28-crossing-sheets/make-warning.md)). The trouble starts with the first edit near the crossing, which is refused, also when it has nothing to do with the crossing.
  - A move that was given all corners, but changed only one far from the crossing, was refused [run]. The faster setPositions leaves out corners that don't move, so it should accept this one [inferred].
  - `cutHole`, `extrude`, `cutBands` and a rigid turn were refused as well. An edit away from the crossing went through [run].
- **Why the rule exists:** if no faces cross, space falls into regions, and each side of each face lies in exactly one of them. Volumes, "is this point inside", Booleans and the cut view all rest on that.

## What relies on the rule

I built meshes that cross, switched the check off for them in a scratch copy, and ran each part on them.

### Regions and shells

- **Two sheets that cross are harmless.** Shells are found by walking over shared edges, so a crossing without an edge isn't seen. Both sides of a sheet get the same region. Six shapes, each with four orders of its vertices, gave the
  same regions every time: crossing, flat on each other, one standing on the other, sharing one corner, half cards at one edge with more cards across them, and two crossing in a solid [run]. Without a solid there is only one
  region, so the last one says the most. Crossing sheets in each of two solids were right as well.
- **A sheet through the wall of a solid gives an arbitrary region.** A shell is placed by one test point, usually its first vertex. A sheet through the inner wall of an L-shaped solid was outside with four of six orders of its vertices, and inside with
  the other two [run]. So compacting the mesh could change the answer [inferred].
- **A sheet that ends on a wall, or lies flat on it, can stop the regions from being built at all** (`TouchingShell`). With an edge on the wall it failed for two of six orders, and flat on the wall for all six [run].
- **Fins are the exception among sheets.** A fin is a face that hangs on an edge of a solid. It has the same region on both sides, so it counts as a sheet.
  - A leaf that goes through a fin is fine, inside and outside of the solid [run].
  - **A leaf that touches a fin inside a solid** can give `TouchingShell`, and then no later edit that changes the topology works. The pressure test found this common: 196 of 360 random builds in rooms with fins failed, for example a leaf
    with one corner on a curtain [run]. So stage 1 changes how shells are placed. It is built, and such a leaf is now placed right.

### Everything else in UberTopo

| Part | With sheets that cross each other | With a sheet through a wall |
|---|---|---|
| `locate`, hits in order along a line, `filled_solid` | Right [run] | `locate` was right, the hits in order were `Inconsistent` [run] |
| `cutHole`, `cutBands`, `triangulate`, bending, moving, `addFace` | Right once the check lets them through, and undo and redo give the same hash [run] | Refused by the check |
| `extrude` | Refused: the new side faces have no mark. Right if they take it from the face they stand on [run] | Refused by the check |
| Freeze, compact | Right [run] | The region may change [inferred] |
| `unwrap` | Right [run]. It compares charts only in the UV plane [read] | The same |
| Exact Booleans | **Don't work:** they stop with `Inconsistent`, or give an answer that nobody has checked [run] | `BadOperand` or `Inconsistent` [run] |
| `setOccupancy`, `setOccupancyAt` | They act on regions, which are right. A sheet has no region of its own [read] | A region can't be trusted |
| `overlaps` | Compares solids only. An open mesh is listed in `notes` as not compared [read] | The same |
| `clearance`, `thickness` | Distances between surfaces. They need no regions for sheets [read] | A wall may be measured wrongly [inferred] |
| Picking, the box trees, the grid | They store and find each face alone. Where faces lie flat on each other, which one is hit first is arbitrary [read] | The same |
| Loose wires and included vertices | Not affected: they have checks of their own [read] | The same |
| Files | `read` checks links and numbers, not crossings [run] | The same |
| Copies of an object or a block | The whole complex is copied, with all columns [read]. No command joins two complexes | The same |

### The procedural graph

- **It has its own answer and keeps it.** `body.realize` joins parts with the exact Booleans. A fence that goes through posts loses the part inside them ([design](../design/procedural-barriers.md)). Nothing crosses in the result.
- **`body.finish` in its full check** and the checks after a join refuse crossings [read]. The graph never sets the mark, so all of this stays as it is.

### forgedcc (all of this is read, nothing was run)

- **Crossings between objects are normal there,** so its renderer has to cope with crossing triangles anyway. The extractor, the shadows and the rays of bounced light take triangles one by one.
- **Averaged normals** join two faces only over an edge that they share, so sheets that cross stay apart.
- **The cut view** peels off triangles with an open edge before it fills anything, so open sheets are drawn as lines without a fill. What isn't certain is a crossing whose sheets have edges at the same places. Stage 5
  tests it.
- **Spaces** come from the regions, which are right for sheets that cross each other.

## The design

### Which crossings are allowed

| Pair | Allowed? | Why |
|---|---|---|
| Sheet with another sheet, both marked | Yes | Nothing reads it wrongly, except Booleans, which refuse it |
| A marked sheet with itself: two of its faces, also neighbours | Yes | The same. A curled leaf or a fold of cloth that isn't exactly flat |
| Marked with unmarked | No | The unmarked one never agreed to it |
| Sheet with solid | No | Its region would be arbitrary. **Way out:** make the sheet a complex and an object of its own |
| Solid with solid, or a solid with itself | Never | Volumes and points inside would be wrong: `locate` was `Inconsistent` where two solids share space [run] |
| Within one face: a loop that crosses itself (`LoopIntersection`) | Never | Such a face has no inside, so it can't be cut into triangles |
| A loose wire through a marked face | No, as today | Nobody asked for it |

- **Touching and lying flat count as crossing** and are allowed for the same pairs. Three reasons:
  - Rounding moves a pair from touching to crossing and back, so a turn would be refused by chance.
  - Overlapping cloth and stacked cards lie flat on each other.
  - Permitted pairs have to be skipped before the exact test, which is what tells the cases apart.
- **One thing stays refused:** two faces that share an edge and lie on the same side of it at exactly the same angle (`RadialTie`). The order of faces round an edge would be undefined there. Move one a little.

### How a sheet is recognized

- **By two things together:** the author's mark says that crossing is meant. The regions say that the face bounds no solid, because both of its sides are in the same region.
- **The regions alone aren't enough.** A solid with one face missing is a sheet by that test, and an agent that builds one wants to hear of its mistakes.
- **The mark alone isn't enough.** The author can't know which faces will bound a solid later.
- **A face that is new** has no region on either side until the regions are built again, so it counts as a sheet until then. The check in the next section closes that gap.

### When marked faces become part of a solid

- **A mark on a face that bounds a solid does nothing.** Its pairs are checked like any others.
- **The moment of change needs a check of its own.** Take an open box with a marked sheet through its marked wall, and close it. The new lid crosses nothing, so the commit succeeds [run].
- **So `rebuild_regions` checks** the marked faces that bounded nothing before and bound a solid now, against everything around them. If one crosses something, the rebuild is refused, and the command takes back all its steps.
  In the prototype the box stayed open and its hash was the same as before [run].
- **The refusal names both faces,** and says that an earlier move can be the cause: moving corners alone can turn a mesh that encloses nothing into one that does [run, rare: 0 of 1,650 random moves].
- **One case isn't caught: the crossing sheet is joined to the solid by edges.** Take an open box, and a band that starts at its top edge, passes through a wall and comes back outside to the edge. With the lid on, inside and outside are
  linked along the band, so the mesh counts as enclosing nothing, and nothing is refused [run].
  - Refusing every crossing between faces joined by edges would also forbid a curled leaf.
  - So `validate` lists these pairs apart (`crossingsJoined`), and says that such a mesh may look closed and still enclose nothing.
- **It costs nothing for other meshes,** and nothing again on later rebuilds, since only faces that changed are checked.
- **The mark stays on the face.** If the solid is opened again, it counts again. `validate` reports such marks.

### Where the permission is stored

**Recommended: a mark on each face,** the free bit `0x08` of the column `.f.flags`, named `face_flags::MayCross`.

| | A mark on faces | A setting of the whole complex | An option of each call |
|---|---|---|---|
| Undo and redo | Through the journal, like the other flags | Needs a new journaled field | Nothing to undo |
| Content hash | The mark is part of it. Meshes without marks keep their hash | Changes with the setting | No change |
| Saving | The column is saved already | A new field and a new format version | **Lost.** After loading, nothing says that the crossing was meant |
| Older programs | Open the file, keep the mark, and report `FaceIntersection` as before [run] | Can't read the new format, or ignore the setting | As today |
| The next edit nearby | Works | Works | **Refused,** unless that call has the option too, and so on for ever |
| Accidents elsewhere in the mesh | Still refused | **Missed** in every sheet of the mesh | Missed in that call |

- **So the option of a call loses** because the crossing outlives the call, and a setting of the complex loses because a mesh of leaves and cloth would be unchecked everywhere.
- **No permission at all, sheets may simply cross,** is the smallest change. It loses because of the solid with a missing face, and because an agent would never hear of an accident.
- **Groups of faces that may cross each other** (leaves with leaves, but not with cloth) would be finer. Left out: a number for each face needs a column of its own, and nobody has asked.

What new faces get:

| Edit | The mark |
|---|---|
| A face is split, imprinted, cut into bands or triangles, or gets a hole | Each piece has it. The code copies the flags already [run] |
| `extrude` | The moved face keeps it. **The side faces take it** from the face they stand on, which is new |
| `addFace` | Doesn't have it, unless the call asks for it |
| Two faces are joined | Refused if only one has it, as with the other flags [read] |
| Exact Booleans, the procedural graph | Never have it [read] |

### Who can set it

- **In C++:** `Editor::set_may_cross(faces, bool)`, a journaled operation of its own, because `set_attr` refuses the columns that hold the topology. Its number goes last in `OpKind`.
- **From commands and scripts:** `ubertopo.complex.setCrossing`.
  - Inputs: `block`; `keys` or `ids` of faces, or neither for every face that bounds no solid; `allowed`, by default true; `expectVersion`.
  - It refuses a face that bounds a solid, and names it.
  - Taking the mark away is refused while the face crosses something, and the message names both faces. The ordinary check does that, because the faces count as touched [inferred].
  - It builds the regions first if they are out of date.
- **`make` gets an option `crossing`,** by default false. It marks the new mesh's faces that bound no solid, and is refused if there are none. With the option it checks the new mesh for crossings that the rule doesn't allow, and refuses
  them, such as a card stuck in a solid trunk.
- **`addFace` gets the same option.** It is needed there, since a new face that crosses would be refused before anybody could mark it.

### What the default is, and what an agent reads

- **The default is as today:** a crossing without the mark is refused.
- **The refusal says what to do.** Both validators note in the issue whether both faces bound nothing, because after the rollback a new face is gone.
  - Two sheets: "Two faces cross or touch where they share no edge or vertex. If these sheets are meant to cross, such as leaves or cloth, allow it for **both** with `ubertopo.complex.setCrossing` (for a new face: the option `crossing`). Else
    leave a gap or make them share edges." If one of the two has the mark already, the message names the other. Grass on open ground meets this first.
  - With a solid: today's text, and "Crossing can't be allowed for a face that bounds a solid. A sheet can cross a solid if it is an object of its own."
- **The refusal from `rebuild_regions` needs work.** Today the message is only "Invalid", without the fault or a key [run]. It must name both faces and say: "The faces now enclose a solid, so they may no longer cross. An earlier move may have caused this." This belongs in the stage that adds the rule.
- **`validate` gets new outputs,** and `valid` stays true for permitted crossings:

| Output | |
|---|---|
| `crossingFaces` | How many faces have the mark |
| `crossingUnused` | How many of them bound a solid, so that the mark does nothing |
| `crossings` | The keys of the pairs that cross with permission, up to 256 |
| `crossingsMore` | True if the search stopped there |
| `crossingsJoined` | Those of the pairs whose faces are joined by edges. Such a mesh may look closed and enclose nothing |

- **Finding these pairs is a second search** with the permission off, only in meshes with marks. It stops at 256 pairs. At 100,000 triangles it added about 0 to 1 s to `validate` [run].

### What each operation does at a permitted crossing

| Operation | Does |
|---|---|
| Moving, bending, twisting, `setPositions` with and without `split` | Works. New crossings between marked sheets are allowed too |
| `triangulate`, `cutBands`, `cutHole` | Work on each face alone. Nothing is cut where sheets cross |
| `extrude` | Works on a sheet. If the result encloses something and crosses, it is refused, except as above |
| `addFace` | Refused if the new face crosses and wasn't given the option. If it closes a solid with a crossed wall, refused by the check after the regions |
| `setOccupancy`, `setOccupancyAt` | Work. Sheets divide nothing, also where many of them seem to enclose a space |
| Exact Booleans | **Refused with `BadOperand`, as today.** They check their operands with the permission off |
| `overlaps` | Doesn't compare sheets, and says so in `notes`, as today |
| `clearance`, `thickness`, picking, queries, `unwrap` | Work, see above |
| `make` | As today with a warning, or with the marks |
| `validate` | Valid, and lists the pairs |

- **Booleans must be changed on purpose.** They take "valid" to mean that nothing crosses. With the marks, two crossing sheets passed that test, and then the operation failed with `Inconsistent` or gave an answer [run].
- **So `validate` gets a parameter** that switches the permission off, and `OperandStore::is_valid` and the check of the result use it. The checks after a join in the procedural graph use it too.

## Speed

Leaves of two triangles at random angles, 100,000 triangles in all. A leaf is 1 wide and "spacing" is the distance between their middles. On today's code, without the faster setPositions:

| Spacing | Search | Move all | `validate` |
|---|---|---|---|
| 2.0, nothing crosses | as today, no marks | 6.6 s | 2.0 s |
| 0.5 | pairs skipped before the exact test | 7.3 s | 3.2 s |
| 0.25, very dense | pairs skipped before the exact test | 16.7 s | 12.8 s |
| 0.5 | separate trees | 4.9 s | 1.5 s |
| 0.25, very dense | separate trees | 4.7 s | 1.4 s |

- **All of it was run,** once for each row, with another build on the machine. Equal runs differed by up to a third, so only the large differences mean something.
- **A mixed scene:** with 1,000 separate boxes (12,000 triangles) added below the leaves, spacing 0.5 and separate trees, a move took 6.7 s and `validate` 1.9 s. The same boxes with leaves that don't cross, unmarked, took 7.7 s and 2.3 s.
- **Skipping permitted pairs isn't enough.** In a dense crown, finding the neighbours takes most of the time, before any pair is tested.
- **So permitted faces must not be found at all:**
  - The faces that may cross go in one tree, all others in a second.
  - A face that may cross asks only the second. Any other face asks both. For a mesh of leaves the second is empty, and the search is over at once.
- **Where:** in `validate`, and in the temporary tree of the faster setPositions. Small edits keep the grid and skip the pair where a neighbour is found, before the exact test.
- **Loose wires** are still looked up in the grid, if the mesh has any. The prototype left them out.

## Stages

Each is one pull request. No command can set the mark before stage 3. A C++ plugin can after stage 2.

### Stage 1: sheets that touch a fin don't stop the regions (built)

[What was built, why it is right, tests and times](2026-12-28-crossing-sheets/stage-1-regions.md).

- **Change:** when a shell is placed (`nest()` in `region_nesting_impl.h`), faces that have both sides in the outer shell are left out. Their two sides cancel.
- **Tried by the pressure test:** failures went from 196 to 0 of 360, no region was wrong, and four region test programs passed [run].
- **Tests:** random sheets in rooms with fins, in several orders of their vertices, give the same regions; the incremental build agrees with the full one; meshes that build today give the same regions as before.

### Stage 2: the rule (built)

[What was built, odd cases, who calls validate, tests and times](2026-12-28-crossing-sheets/stage-2-rule.md).

- `face_flags::MayCross`, one function that says whether a face may cross now, both validators, the check in `rebuild_regions`, `Editor::set_may_cross`, the sides of `extrude`, and the strict check for Booleans and joins.
- `editor.h` is close to the size limit, so the new operation goes in a file of its own.
- Docs: a decision (the next free number is DEC-032), `01-cell-complex.md`, `07-topology-api.md`, `08-booleans.md`.
- **Tests:**
  - every pair in "Which crossings are allowed", each with both validators, which must agree;
  - random marks on random crossing sheets and solids: a pair is reported exactly if the exact test finds it and the rule doesn't allow it;
  - regions of crossing sheets with shuffled vertices, before and after compact;
  - closing a solid whose wall is crossed, and a tube that crosses itself: refused, with the hash as before, and the message names both faces;
  - the same where the new face is the one that is marked and crossed;
  - the box with a band through its wall: accepted, encloses nothing, and is reported;
  - a move that makes a mesh enclose something, and the refusal at the next edit;
  - the mark after split, bands, triangles, hole, extrude and join, and through undo, redo and a file;
  - Booleans with marked operands: `BadOperand`;
  - content hashes of meshes without marks: unchanged.

### Stage 3: the commands (built)

[What was built, odd cases, the texts, what differs from this plan, tests and times](2026-12-28-crossing-sheets/stage-3-commands.md).

- `setCrossing`, the options of `make` and `addFace`, the messages, and the outputs of `validate`.
- **Tests:** each as one undo step that gives the hash back; a redo with the same keys; every refusal with its text and keys; a file written and read again; `make` with a card in a solid trunk.

### Stage 4: the speed

**Built:** [outcome](2026-12-28-crossing-sheets/stage-4-speed.md). A large part of a marked mesh also gets the trees now, not only half of it or more.

- The two trees, in `validate` and in the temporary tree of the faster setPositions. It comes after the commands because only very dense meshes need it: at spacing 0.5, skipping pairs is about as fast as a mesh without crossings.
- **Small edits keep the grid.** Two trees for each edit cost 30 to 340 ms for a single leaf [run], the grid 0.2 to 2.3 ms.
- **Tests:** the counters from that plan (faces searched, pairs, exact tests) are 0 for a mesh of marked leaves, however dense. The same reports as stage 2 on its random meshes, which must mix marked and unmarked faces. Loose wires near marked
  faces are still found.

### Stage 5: forgedcc, in its own repository

- **Scripts** (`forgedcc-script`): the option `crossing` for `makeComplex` and `addFace`, and a function `allowCrossing(ctx, complex, keys?)`.
- **Docs:** the guide to geometry by script, which says that a shape that runs through itself is refused; the lists of `validate` outputs in the guides to the headless mode and the MCP server; the C++ plugin guide.
- **An example** for agents: a clump of grass.
- **Tests:** a picture of crossing cards; the cut view through them, also where edges of two sheets lie at the same place, such as six separate cards placed as a box, which it would probably fill; bounced light and averaged normals on them against the same cards as separate objects.
- Flat sheets on each other flicker or show either one in a picture. The guide has to say so: leave a small gap.

## What stays the same

- Meshes without marks: what is refused, the reports and their order, the hashes, the files, the speed. A few texts change.
- The file format and its version.
- The regions of every mesh that builds today. Only the placing of shells beside fins changes (stage 1).
- The procedural graph and everything it makes.

## What could go wrong

- **The permission is coarse.** Any two marked faces of a complex may cross. In a mesh of leaves and cloth, all marked, cloth that goes through a leaf by accident isn't refused. It does appear in `crossings`, among up to 256 others.
- **An agent may mark everything to get rid of a refusal.** The message says what the permission is for, solids can't be marked, and `validate` shows the marks. It can't be prevented.
- **Out-of-date regions.** `setPositions` doesn't build the regions again, so the rule reads old ones. Moving corners can change what encloses something, though rarely; the next command that builds the regions then refuses, and names the faces. A C++ caller that changes the
  topology and calls `validate` without building the regions gets a provisional answer. The description of `validate` must say so.
- **A mesh that looks closed but encloses nothing,** because a sheet joined to it by edges passes through its wall. `validate` reports it, but an agent that doesn't call `validate` won't hear of it. forgedcc's cut view would probably fill such a box [read].
- **A fold flat onto itself** is refused when it is made (`RadialTie`). A gap of 0.001 is enough.
- **`ValidateMode::None`** skips the check in `rebuild_regions`, as it skips every other check. No command uses it [read].
- **A caller that I missed** and that takes "valid" for "nothing crosses". I searched for the calls of `validate` at the global level. C++ plugins can have more.
- **Marks that sleep.** A solid made by closing marked sheets keeps its marks. If somebody opens it later, crossings are allowed there again. `crossingUnused` shows them.

## Left out

- Sheets that cross solids (question 1), and loose wires through sheets.
- Cutting sheets where they cross, and Booleans of sheets that cross.
- Groups of faces that may cross only each other.

## The claims it rests on

| Claim | |
|---|---|
| Regions of sheets that cross each other don't depend on the order of vertices | Run: six shapes, four orders each |
| A sheet through a wall gets a region by chance | Run: L-shaped solid, six orders |
| Every operator works on marked sheets, with undo and redo | Run: cutHole, extrude, cutBands, triangulate, a twist, a rigid turn, single corners, addFace |
| Closing a solid with a crossed wall passes the commit, and is caught when the regions are built | Run, in the editor and through the command |
| The command then takes back everything | Run: the hash was as before |
| An unchanged build reads a file with the bit, keeps it and reports the crossing | Run |
| Booleans would accept marked operands, unless changed | Run |
| Two trees make crossings free | Run on today's code. **Not** on the new tree of the faster setPositions |
| Free bits in `.f.flags`: `0x08`, `0x40`, `0x80` | Read |
| Splitting copies the flags, joining compares them | Splitting run, joining read |
| Moving corners never changes which faces enclose something | **False** (pressure test) |
| Nothing in forgedcc breaks | **Read only** |
| `clearance`, `thickness`, `overlaps`, `setOccupancy` and picking behave as the table says | Read only |

The experiments were changes to a scratch copy, and aren't in the repository.

## Pressure test

By a fresh agent on 2026-12-28, with the plan, the code and the prototype. It ran on the code before the faster setPositions.

| Claim | Result |
|---|---|
| Regions of crossing sheets don't depend on the order of vertices | **Survived** without fins: 240 meshes in 6 orders, about 6,300 crossing pairs, also in nested solids and rooms with a partition [run]. **Broke** with fins, so stage 1 is new |
| Closing a solid with a crossed wall is refused | **Broke** if the sheet is joined to the solid by edges. Now reported by `validate` |
| Moving corners can't change what encloses something | **Broke.** The message now says so |
| `make` with `crossing` can trust its caller | **Broke:** a card stuck in a solid trunk was accepted. It now checks |
| The check in `rebuild_regions` misses nothing that the regions show | **Survived** 20,424 random steps with 5,313 rebuilds [run] |
| A refused command takes back everything | **Survived,** also in an undo group [run] |
| Both validators agree | **Survived** 300 random scenes [run] |
| All readers of `.f.flags` cope with `0x08` | **Survived** [read]. Changing a mark makes the cached triangles of the whole mesh out of date |
| Two trees make crossings free | **Survived** on the code of that day [run] |
| Two trees fit the faster setPositions | **Survived** [read] |

- **Small edits stay fast:** one leaf 0.2 ms at spacing 0.5 and 2.3 ms at 0.25; 100 leaves 10 and 76 ms; 0.2 and 14.5 ms in a mesh without crossings [run].
- **Deliberate mistakes:** of eight, the tests as first planned missed one, a check that forgets new faces. Stage 2 lists a test for it now.
- **No smaller rule was found.** The mark and the regions are both needed.
- **Not checked:** `setCrossing` and taking a mark away (they don't exist yet), joining and turning faces round, `setOccupancy`, files of older builds, interactive drags, curved edges, projected faces, sheets that wrap around a solid, `clearance`,
  `thickness`, the new temporary tree, and anything run in forgedcc. The builders have to cover those that their stage touches.

## Questions for the owner

**Answered on 2026-12-28, as recommended:** sheets that cross solids are put off for now; crossing has to be allowed explicitly; `make` gets a warning about crossings, as a small change of its own.

1. **May a sheet also cross a solid,** such as leaf cards that poke into a trunk, grass that grows through solid ground, or a banner through a wall?
   - **Recommendation: no, for now.** The sheet's region would be arbitrary, and lines through both would give errors. As an object of its own the sheet can cross any solid today: the trunk is one object and the leaves are another. In one mesh, cards that share a corner or an edge with the trunk work too.
   - If yes: it needs a rule for the region of such a sheet and changes to the queries, so a plan of its own.
2. **Must an author allow crossing explicitly, or may all sheets cross?**
   - **Recommendation: explicitly.** It takes one more call. In return an accident is still refused, above all in a solid that isn't closed yet.
3. **Should `make` check new meshes for crossings?** (Built as a [warning](2026-12-28-crossing-sheets/make-warning.md).) At the time of the plan it didn't, so an agent hears of a crossing only from `validate` or from a later edit.
   - **Recommendation: yes, as a warning, but as a small change of its own,** because it concerns all meshes. `validate` takes about 2 s at 100,000 triangles today, and building the mesh and its regions about 0.8 s [run], so it should have a limit on the size.
