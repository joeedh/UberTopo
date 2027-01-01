# Procedural systems: decisions from PD-050 on

The owner's decisions on the procedural systems, newest last. The [first file](../procedural-decisions.md) has PD-001 to
PD-049, and says how an entry is written.

## PD-050: One object for a whole line, and `assembly.merge` (2026-12-30)

> yes to #1, also for #2 so that operation now

The two questions are in [the plan](../plans/2026-12-29-one-line-object.md#for-the-owner), draft 2. The session gave them in the chat with its recommendations. It read "so that operation now" as "do that operation now".

- **Approved:** a line with several kinds of mast is one object, so that a click selects all of it. Known: an error in the wires then hides the masts too, and a cut no longer reports a wire that goes through a mast.
- **Approved:** an op that puts two assemblies together, now and not later as the session had recommended.

## PD-051: The drive joins the road (2026-12-30)

> yes to both

One of the two questions was whether to approve [the plan](../plans/2026-12-30-drive-joins-road.md), draft 2, with both recommendations. The other was about a pull request in forgedcc.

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

The two questions are in [the plan](../plans/2026-12-30-sweep-arcs.md#questions-for-the-owner), draft 2. The session gave them in the chat with its recommendations. It asked whether to build `curve.chords` with the defaults 2 cm and 5 degrees, and to open a pull request.

- **Approved:** the new op `curve.chords` turns a path with bends and a height profile into short straight pieces. `sweep` stays as it is.
- **Approved:** by default the pieces stay within 2 cm of the path and turn by at most 5 degrees. Each graph can choose other numbers.
- **Known:** a material that was set on one piece by a click moves when the fineness changes. Materials by class don't.
- **Known:** `sweep` still refuses a very short bend beside a much wider one, if the rail is on the inside.

## PD-054: The migrations plan is approved (2026-12-30)

> yes

The three questions are in [the plan](../plans/2026-12-30-graph-migrations.md#questions-for-the-owner), draft 2. forge-planner gave them in the chat with its recommendations, and asked whether to approve the plan with all three and to start stage 1.

- The owner approved migrating only documents and leaving graph texts unmigrated. This narrows PD-017's promise, which covered both. It takes effect when stage 2 is built.
- **Approved:** coredcc gets the function that runs when a graph is loaded. The owner had put off a similar one, stage G6, on 2026-12-13.
- **Approved:** a migrated document doesn't count as changed.

## PD-055: Buildings with other outlines (2026-12-30)

> Yes

The four questions are in [the plan](../plans/2026-12-30-other-outlines.md#for-the-owner), draft 2. The session gave them in the chat with its recommendations and asked whether to build the plan with them.

- **Approved:** `profile.inset` gives an error if an outline falls apart, and names the distance at which it does.
- The owner approved that `roof.pitched` accepts any outline and puts gables at the ends of wings without being told where.
- **Approved:** very finely divided round outlines may be refused, with an error that asks for fewer sides.
- **Approved:** one building of `small_site` becomes L-shaped with a pitched roof. The frozen copy `kept/small-site-1` stays as it is.

## PD-056: Lakes and rivers (2026-12-30)

> Yes

The four questions are in [the plan](../plans/2026-12-30-water.md#for-the-owner), draft 2. The session gave them in the chat with its recommendations and asked whether to build the plan with them.

- **Approved:** a level is stated for each lake and a line for each river. Working them out from rain can come later.
- **Approved:** water is a body of its own that reaches a little into the bank, up to 3.5 m with samples 5 m apart.
- **Approved:** water looks opaque at first. See-through water gets a plan of its own in forgedcc.
- **Approved:** a road crosses water on a dam. Bridges and culverts come later.

## PD-057: An op for river beds (2026-12-31)

> yes

The question in the chat was whether to add the op `terrain.channel` and use it for the river in the example. The first pictures had shown ragged banks.

- **Approved:** `terrain.channel` digs the beds of rivers ([stage 4b](../plans/2026-12-30-water/stage-4b-channel.md)). `terrain.level_along` stays as it is, for roads and drives.

## PD-058: Bridges and culverts, with a real tunnel (2026-12-31)

> Do that except for #2 make a real tunnel

The three questions are in [the plan](../plans/2026-12-31-bridges.md#for-the-owner). The session asked whether to build it with its recommendations.

- **Approved:** a plain beam bridge first. Arches and trusses can come later.
- **Changed by the owner:** a culvert is a real tunnel through the dam, not a recess.
- **Approved:** `lake_and_river` keeps its dam. A second, smaller example gets a bridge and a culvert.
- **Added on 2027-01-01** ("Yes" to both recommendations of the session):
  - A culvert wider than 12 m is refused by default. An input changes the limit.
  - Its head wall is level and stands slightly above the slope. This is tried with a prototype first. If it fails, the wall's upper edge follows the slope.

## PD-059: A block can show the partial result of an output that failed (2026-12-31)

> hrm apparently there are arguments to support returning a partial result on error, since sometimes agents have an easier time identifying causes of errors by visually inspecting a partial mesh. let's make an option for that, it should be exposed in the typescript layer but be off by default. it will control whether partial results are returned for both normal and implicit meshes, you will create the option, modify the original rule but you'll add support for non-implicit meshes last (unless it's easier to do both at once).

The plan is [implicit surfaces in graphs, commands and documents](../plans/2026-12-31-implicit-report.md#step-3-partial-results-after-an-error), step 3. The original rule is PD-033, as PD-044 changed it.

- **Decided:** a block can ask for the partial result of an output that failed. Off by default. Without it, an output that fails shows nothing, as before (PD-044).
- **Still holds:** the last good output isn't kept, the block stays `Failed`, and the same document always gives the same picture, because the option is saved in the block.
- **Order:** implicit surfaces first, ordinary meshes last.
