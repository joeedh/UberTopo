# A mistake in a graph hides only what depends on it

- **Status:** draft 1. Not pressure-tested and not approved yet.
- **Where it comes from:** [plan 9's open points](2026-12-28-small-site-outcome.md#what-is-open). One wrong number empties the whole fenced site, also the ground and the trees.
- **Marks:** [read] in the source, [run] tried, [inferred] from the source. UberTopo was read at `220ddfe` and forgedcc at `91fb00b`.

## 1. Summary

- Several blocks can show one graph, each one of its outputs. Today an error anywhere in the graph empties all of them.
- **Proposed:** each block fails only if its own output fails. If the gate is opened too far, the buildings, the fence and the gate disappear, and the ground, the trees, the lamps and the camera masts stay.
- What stays is up to date. Nothing old is shown, so a document still always gives the same picture ([PD-033](../procedural-decisions.md#pd-031-to-pd-034-showing-generated-output-in-a-document-milestone-k1-2026-12-24)).
- It takes a small change in the evaluator, one in `Generators`, and new texts and tests in forgedcc. No op, no kept text and no saved file changes.

## 2. For the owner

1. **Should only the parts that depend on a mistake disappear, instead of keeping the last good output?** I recommend it.
   - Keeping the last good output was the suggestion after plan 9. It would reverse PD-033, which was decided because a picture would then depend on what was done before, and an agent could take an old building for the new one. Those reasons still hold.
   - What it doesn't solve: a mistake in what everything stands on, such as a building of width 0 or one outside of the ground, still empties the whole site (section 3).
   - The last good output would help a person who drags a slider in a window. forgedcc has no such window yet. It can come with it, as a setting of the host that is off by default, and this plan doesn't get in its way.
2. **Should a block that shows all outputs stay empty if one of them fails?** I recommend yes.
   - Otherwise it needs a new state between `Ready` and `Failed`, and every script that reads `Ready` would have to know it.
   - Whoever wants the rest to stay gives each part an object of its own, as the fenced site does.

## 3. What stays, measured

Each mistake was put into the fenced site in forgedcc, with a graph that has only one of the six outputs, once for each output [run]. An output that didn't fail there doesn't need the mistake.

| Mistake | Stays | Disappears |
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
- For the last row, ground, site and masts don't need the wrong list. It stays an error of the whole graph, because the check comes before the run and knows no outputs.

## 4. How it works

**The evaluator (`proc/run/`)**
- It already pulls each output of the root for itself, and ends at the first error [read: `Runner::run`].
- A new option in `RunOptions`, `each_output`, off by default. With it, an error ends only the output that needed the value. `RunResult` gets `errors`, one for each output, without a code if it worked. The output of a failed one is `none`.
- `run()` still returns false if any output failed, and `error` is still the first one, so other callers see no difference.
- **What failed is remembered in the run.** When an op fails, all tasks on the stack need its value, so all of them get that error. An output that needs one of them gets it too, without a second call of the op.
- **Limits still end the run:** steps, op calls, bytes, ids and state. After such an error every later output gets the same one. Otherwise it would depend on the order of the outputs which of them fits.
- **State of feedback:** after any error the result's state is the one that was given, as today. `Generators` always starts from the initial state.

**`Generators`**
- It runs with `each_output`. A block that names an output is `Failed` if that one failed, with that error. A block without a name is `Failed` with the first error of an output that can be drawn.
- An error in an output that no block shows isn't an error of any block. Today it is.
- **The member `outputs`** lists what can be drawn, and for tables and assemblies that depends on the value [read: `add_bodies`]. A failed output is listed if its type can be drawn.
- **A name that no output has** stays the error that it is today, and comes before errors of the run.
- Errors of the translation and of the check stay errors of every block.

**forgedcc**
- Its C++ code needs no change: the warnings already name the objects of the failed blocks, and group them by reason [read: `generatedWarnings`].
- `site.test.ts` expects six failed blocks for each mistake. It has to expect those of section 3, and that the other parts have the same pixels as before.
- The guides `docs/scripting-geometry.md` and `docs/headless/methods.md` say what stays.

## 5. Stages

| Stage | What | Has to prove |
|---|---|---|
| 1 | The evaluator's option | For random graphs with random faults, each output gives the same value or the same error as a run of a graph with only that output. An op that fails is called once. Without the option nothing changes |
| 2 | `Generators`, and the guides for hosts and for sites | The table of section 3 for the fenced site. After the mistake is undone, all blocks show what they showed, with the same versions where nothing changed. An error is still listed once |
| 3 | forgedcc's pin, test and guides, after the merge | The pixels of the parts that stay |

Then the full tier, and a pull request in each repository.

## 6. Rejected

| Way | Why not |
|---|---|
| Keep the last good output | Question 1 |
| Run only the output that a block names | Smaller, but `outputs` would no longer know which of the others can be drawn |
| Leave out only the failed row, such as one building of three | Each op would have to say what a missing row means. A site without its office looks right, although it is wrong |
| Take the values' check apart by output | It is one of ten mistakes, and the check would have to know what each output needs. It can come later |

## 7. Risks

- **Parts without what they stand on:** if the road is wrong, buildings and masts stand in the air, because the ground is gone. The warning says why. Is that worse than an empty picture?
- **An agent may overlook that something is missing.** The warning names the objects, as today. But a picture with most of the site in it raises less suspicion than an empty one.
- **Time:** a run with a mistake goes on to the other outputs, so it takes as long as one without.
