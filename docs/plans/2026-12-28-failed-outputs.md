# An error in a graph hides only what depends on it

- **Status:** draft 2, after a [pressure test](2026-12-28-failed-outputs/pressure-test.md) with a prototype. **Approved** with its three recommendations on 2026-12-28 ([PD-044](../procedural-decisions.md#pd-044-an-error-in-a-graph-hides-only-what-depends-on-it-2026-12-28)). [What changed](#8-what-the-pressure-test-changed) after the test. The report of the test says "mistake" for "error". **Stages 1 and 2 are built** ([evaluator](2026-12-28-failed-outputs/stage-1-evaluator.md), [Generators](2026-12-28-failed-outputs/stage-2-generators.md)). **Stage 3 is built in forgedcc** ([forgedcc#151](https://github.com/joeedh/forgedcc/pull/151) and [forgedcc#152](https://github.com/joeedh/forgedcc/pull/152)): the pin, the warning, the test and the guides. Two cases still give no warning, and the document's summary lists the error of both: only hidden objects show the failed output, or no object uses the failed block. No test of stage 3 ran before the merge, as the owner asked; that was left to CI.
- **Where it comes from:** [plan 9's open points](2026-12-28-small-site-outcome.md#what-is-open). One wrong number empties the whole fenced site, also the ground and the trees.
- **Marks:** [read] in the source, [run] tried, [inferred] from the source, [prototype] in the pressure test. UberTopo was read at `220ddfe` and forgedcc at `91fb00b`.

## 1. Summary

- Several blocks can show one graph, each one of its outputs. Today an error anywhere in the graph empties all of them.
- **Proposed:** each block fails only if its own output fails. If the gate is opened too far, the buildings, the fence and the gate disappear, and the ground, the trees, the lamps and the camera masts stay.
- What stays is up to date. Nothing old is shown, so a document still always gives the same picture. That was the reason for [PD-033](../procedural-decisions.md#pd-031-to-pd-034-showing-generated-output-in-a-document-milestone-k1-2026-12-24), whose text PD-044 changes: it said that a *graph* that fails shows nothing, and now an *output* does.
- **Edits get faster too.** Today six blocks that show one graph run it six times. One run can serve all of them. In the prototype a move of the gate took 9 ms instead of 21.
- **It only helps if the author gave each part an object of its own,** as in the fenced site. A block that names no output shows all of them, which is the default, and is still empty after an error.
- It takes a change in the evaluator, one in `Generators`, and a new warning, texts and tests in forgedcc. No op, no kept text and no saved file changes.

**What counts as an error:** an edit after which the graph reports one.

| Kind | Example | With this plan |
|---|---|---|
| Found while the graph runs: an op refuses its input | The gate at 120 degrees, a joint name that doesn't exist | Only the outputs that need the op's result disappear |
| Found before the run: the graph or its values are invalid as a whole | Two lamps with one key, a cycle of links | All blocks of the graph are empty, as today |
| Never found: allowed values, but not what the user wanted | A lamp in the drive, a building on the fence | Nothing disappears, and there is no message, as today |

## 2. For the owner

**Answered on 2026-12-28 (PD-044):** yes to all three recommendations. The questions as they were asked:

1. **Should only the parts that depend on an error disappear, instead of keeping the last good output?** I recommend it.
   - Keeping the last good output was the suggestion after plan 9. It would reverse PD-033, which was decided because a picture would then depend on what was done before, and an agent could take an old building for the new one. Those reasons still hold.
   - What it doesn't solve: an error in what everything stands on, such as a building of width 0 or one outside of the ground, still empties the whole site (section 3).
   - The last good output would help a person who drags a slider in a window. forgedcc has no such window yet. It can come with it, as a setting of the host that is off by default, and this plan doesn't get in its way.
2. **Should a block that shows all outputs stay empty if one of them fails?** I recommend yes.
   - Otherwise it needs a new state between `Ready` and `Failed`, and every script that reads `Ready` would have to know it.
   - Whoever wants the rest to stay gives each part an object of its own.
3. **Should forgedcc warn about an error in an output that no object shows?** I recommend yes.
   - Example: the graph makes camera masts, but no object shows them yet. Somebody turns a camera by 200 degrees. Today every object of the site fails and names the error. With this plan nothing would fail, and nobody would hear of it.
   - The warning would say that the graph has this error, and that no object shows the output. Nothing disappears because of it.

**Needs no answer unless you disagree:**
- **An error in what a graph hands to its next run** (a feedback write) is no error of a block any more. Blocks always start from the initial state, so they never use that value.
- **If a graph is too large to finish,** all its blocks stay empty, as today.

## 3. What stays, measured

Each error was put into the fenced site in forgedcc, with a graph that has only one of the six outputs, once for each output [run]. An output that didn't fail there doesn't need the error. The prototype gave the same table with six blocks and one graph.

| Error | Stays | Disappears |
|---|---|---|
| The gate is opened by 120 degrees | ground, lamps, trees, shrubs, masts | the site: buildings, fence, gate and drive |
| Window spacing 0 in one building | ground, lamps, trees, shrubs, masts | the site |
| A camera is turned by 200 degrees | all but the masts | masts |
| A joint's name has a typo | all but the masts | masts |
| The road digs into the entrance | site, lamps, masts | ground, trees, shrubs |
| A lamp outside of the ground | ground, site, masts | lamps, trees, shrubs |
| A mast outside of the ground | ground, site, lamps | masts, trees, shrubs |
| A building of width 0 | nothing | all |
| A building outside of the ground | nothing | all |
| Two lamps with one key | nothing: the values are checked before the run | all |

- Lamps and masts take the trees with them, because the trees keep clear of them.
- How much stays depends on how the author splits the outputs. The guide should say so.
- **What stays follows the new value.** After the road's error the site, lamps and masts stand at the heights of the new road's ground, which isn't shown. Lamps moved by up to 0.22 m, and masts by up to 0.33 m [prototype]. For the other six errors that leave something, the parts that stay kept their meshes and versions.
- For the last row, ground, site and masts don't need the wrong list. It stays an error of the whole graph, because the check comes before the run and knows no outputs.

## 4. How it works

**The evaluator (`proc/run/`)**
- It already pulls each output of the root for itself, and ends at the first error [read: `Runner::run`].
- **A new option `each_output`** in `RunOptions`, off by default. With it, an error ends only the outputs that need the value. `RunResult` gets `errors`, one for each output, without a code if it worked. The value of a failed output is `none`.
- `run()` returns false if any output failed, and `error` is the first one. Without the option nothing changes for the other callers [prototype: 9,000 random runs for each kind of limit].
- **A failed node isn't run again for another output of the same run.** All tasks on the stack need its value, so all of them are marked with its error.
  - Each of them has to be marked. One that is left as "being worked out" gives the next output the message for a cycle, "a value needs itself".
  - A group that is used twice can still call a failing op twice, because failures aren't in the cache.
- **Feedback writes are skipped** with this option. They come after all outputs, so their errors would belong to none of them. The state of the result is the one that was given.
- **Limits of the whole run fail every output,** also those that were ready. These are steps, op calls, bytes and state. Otherwise the order of the outputs would decide which of them is shown.
  - Such an error is marked where it is made, because its code doesn't tell it apart: `TooLarge` is also used for groups that are nested too deeply.
  - The limit on ids is one of a single value, so it fails only the outputs that need it.

**`Generators`**
- **One run for each graph in an `update`,** with `each_output`. Every block with the same two texts uses it. The result is dropped when the update ends, or its values would stay in memory.
- A block that names an output is `Failed` if that one failed, with that error.
- A block without a name is `Failed` with the first error of an output that can be drawn, or if a table can't be drawn. An error of the run comes first.
- **The member `outputs`** lists what can be drawn, and for tables and assemblies that depends on the value [read: `add_bodies`]. A failed output is listed if its type can be drawn. So the list can have a few more names while there is an error, such as a table of places. Today it is empty then.
- **A name that no output has** stays the error that it is today, and comes before errors of the run.
- **Errors that no block shows** (question 3) are kept with what a block shows, in memory only. A function gives them for the whole document, each once.
- Errors of the translation and of the check stay errors of every block.

**forgedcc**
- The warnings already name the objects of the failed blocks, and group them by reason [read: `generatedWarnings`]. New is the warning of question 3.
- `site.test.ts` expects six failed blocks for each error. It has to expect those of section 3.
- The guides `docs/scripting-geometry.md` and `docs/headless/methods.md` say what stays.

## 5. Stages

| Stage | What | Has to prove |
|---|---|---|
| 1 | The evaluator's option | For random graphs with random faults, each output gives the same value or the same error as a run of a graph with only that output. Limits are left out of this comparison and tested for themselves, with the outputs in both orders. A second output that needs a node in the middle of a failed way gets the right message. Without the option nothing changes |
| 2 | `Generators` with one run for each graph, the errors that no block shows, and the guides for hosts and for sites | The table of section 3 for the fenced site, which changes what `test_dcc_proc_site` expects. After the error is undone all blocks show what they showed, and those that didn't change kept their versions. One run for six blocks, and the times against today. An error is still listed once |
| 3 | forgedcc's pin, warning, test and guides, after the merge | The parts that stay keep their versions, except after the road's error. Which objects a picture shows. Pixels aren't compared, because shadows of the missing parts are gone |

Then the full tier, and a pull request in each repository.

## 6. Rejected

| Way | Why not |
|---|---|
| Keep the last good output | Question 1 |
| Run only the outputs that blocks name | Smaller, but `outputs` would list tables that can't be drawn, also without an error, and nobody would know of an error in another output. One run for all blocks is as fast or faster [prototype] |
| Leave out only the failed row, such as one building of three | Each op would have to say what a missing row means. A site without its office looks right, although it is wrong |
| Take the values' check apart by output | It is one of ten errors, and the check would have to know what each output needs. It can come later |

## 7. Risks

- **Parts without what they stand on:** if the road is wrong, buildings and masts stand in the air, because the ground is gone. The warning says why.
- **An agent may overlook that something is missing.** The warning names the objects, as today. But a picture with most of the site in it raises less suspicion than an empty one.
- **Memory:** the result of a run is kept until the update ends. How much that is for a large graph wasn't measured. Most of it is in the cache anyway [inferred].
- **Not tried yet:** the errors that no block shows, feedback in a document's graph, and anything in forgedcc beyond section 3.

## 8. What the pressure test changed

A fresh agent built section 4 of draft 1 as a prototype, and tried it on 3,000 random graphs and on the fenced site.

| Finding | Change |
|---|---|
| Six blocks still ran the graph six times | One run for each graph. Times below |
| A failed feedback write belongs to no output, so its error would vanish by accident | The writes are skipped on purpose |
| With draft 1's rule for limits the order of the outputs still decided what is shown | A limit of the run fails all outputs |
| The limit on ids is for one value, and error codes don't tell limits apart | Ids are off the list, and the others are marked |
| Stage 1's comparison couldn't pass, and "an op that fails is called once" is false | Section 5 and the evaluator's part of section 4 |
| Parts that stay can change, so equal pixels can't be expected | Section 3 and stage 3 |
| An error in an output that no block shows is told to nobody | Question 3 |
| `outputs` can have more names after an error | Section 4, and the guide says it |
| PD-033's text is no longer right | PD-044 |

**Times for an edit with six blocks,** medians of 7 updates in the prototype, with other programs running on the computer:

| Edit | Today | Draft 1 | Draft 2 |
|---|---|---|---|
| Gate, no error | 21 ms | 24 ms | 9 ms |
| Gate too far | 10 ms | 18 ms | 5 ms |
| Building wider, no error | 31 ms | 30 ms | 17 ms |

**What survived:** all ten rows of section 3. About 35,900 outputs of random graphs gave the same value or error as alone, apart from limits and feedback writes. Undo and versions. Two errors at once, each told to its own blocks. The [report](2026-12-28-failed-outputs/pressure-test.md) has the rest, and what wasn't checked.
