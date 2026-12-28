# Pressure test of "A mistake in a graph hides only what depends on it"

- **What was tested:** draft 1 of [the plan](../2026-12-28-failed-outputs.md), at UberTopo `220ddfe` and forgedcc `91fb00b`.
- **How:** a throwaway prototype of section 4 in the evaluator and in `Generators`, 3000 random graphs with random faults, and the fenced site with all ten mistakes of section 3.
- **Marks:** [run] tried, [read] in the source, [inferred] concluded from the source.
- **Result: change the plan, then build it.** The idea works and the table in section 3 is right. Three rules in section 4 are wrong or missing, and one more step makes updates much faster than today.

## In short

1. One run can serve all blocks that show the same graph. The plan makes the runs suitable for that, but still runs the graph six times (finding 1).
2. A failed feedback write is an error of the run and of no output. The plan doesn't say what happens then (finding 2).
3. "Limits end the run, or the order of the outputs would decide" is wrong: with the plan's rule the order still decides (finding 3).
4. The test for stage 1 can't pass as it is written (findings 2, 3 and 4).
5. The test for stage 3, "the same pixels as before", fails for the road, because the parts that stay do change (finding 5).

## Findings

### 1. The graph should run once, not once for each block
- **Plan:** `Generators` runs with `each_output`. It doesn't mention that each block has a run of its own. Section 7 says that a run with a mistake takes as long as one without.
- **True:** six blocks run the whole graph six times and share only the cache [read]. The time claim holds, but a mistake then takes up to twice as long as today. With `each_output` one run has the answer for every block that shows this graph.
- **Measured** [run]: medians of 7 updates, each with a new number, for six blocks.

| Edit | Today | The plan | Only the named output | One run for all blocks |
|---|---|---|---|---|
| Gate, no mistake | 21 ms | 24 ms | 11 ms | 9 ms |
| Gate too far | 10 ms | 18 ms | 9 ms | 5 ms |
| Camera too far | 18 ms | 20 ms | 9 ms | 6 ms |
| Lamp outside | 12 ms | 13 ms | 8 ms | 4 ms |
| Building wider, no mistake | 31 ms | 30 ms | 20 ms | 17 ms |
| Building wider, and the gate too far | 20 ms | 29 ms | 17 ms | 15 ms |

- States, errors and `outputs` were the same as with the plan for all ten mistakes [run]. Six permanent test programs of `Generators` and the block passed with it [run].
- **How serious:** medium. The plan works without it, but this is the best reason for `each_output`, and it speeds up edits without a mistake too.
- **Change:** keep the result of a graph during one `update`, and use it for each block whose two text hashes are the same. The prototype needed about 15 lines. Drop the result when `update` ends, or its values stay in memory.

### 2. A failed feedback write belongs to no output
- **Plan:** after an error the state is the one that was given. A block is `Failed` if its output failed.
- **True:** the evaluator works out the writes of feedback pairs after all outputs [read]. If a write fails, `run()` returns false and `errors` is empty for every output [run: 127 of 9000 random runs, and a small graph written for it].
  - Today all blocks fail then. With the plan's text the blocks are `Ready` [inferred for blocks, run for the evaluator].
  - If an output fails as well, the writes never run. Whether anybody hears of the write's error then depends on another mistake [run].
- **How serious:** high for the plan, because an error that is reported today would vanish without a decision. Low for today's sites: none of them has feedback.
- **Change:** say what is wanted. I recommend that `Generators` ignores such an error, because it never uses the state. Then an option that skips the writes is clearer than an error that is thrown away. Otherwise the plan has to say that a failed write fails every block.

### 3. The order of the outputs still decides at a limit
- **Plan:** "Limits still end the run. After such an error every later output gets the same one. Otherwise it would depend on the order of the outputs which of them fits."
- **True:** outputs before the limit are shown and later ones fail, so the order does decide [run]. A graph has a small and a large output, and the limit is 50 steps:
  - Small output first: the small one is shown, the large one fails.
  - Large output first: both fail.
- **How serious:** medium. The limits are high (2 million steps, 1 million calls, 2 GB), so it is rare. But the rule doesn't do what its reason says.
- **Change:** an error of a limit fails all outputs, also those that were ready. That is what happens today.

### 4. A limit of the run can't be told from other errors
- **Plan:** the limits are steps, op calls, bytes, ids and state.
- **True:** [read]
  - "ids" limits one value, not the run. So it should fail only its output.
  - `ErrorCode::TooLarge` is also used for groups that are nested too deeply and for long texts in a column. `ErrorCode::Ids` is used for other faults of ids too. The code alone doesn't tell which kind it is.
  - The number of op calls depends on the cache. The same graph with a limit of 20 calls failed twice and worked the third time [run]. Today has this too: in 1221 of 9000 random runs with a low limit on calls, a warm cache gave another error [run].
- **How serious:** low to medium. A wrong list gives wrong results only in rare graphs, but the test of stage 1 will find them.
- **Change:** mark the errors of steps, op calls, bytes and state where they are made. Take ids off the list. Leave limits out of the comparison in stage 1, and test them for themselves. With one run for all blocks (finding 1), blocks can't differ from each other because of the cache.

### 5. The parts that stay are not always the same as before
- **Plan:** `site.test.ts` has to expect "that the other parts have the same pixels as before".
- **True:** if the road digs into the entrance, the site, the lamps and the masts stay, but none of them keeps its version [run]. They stand on the ground of the new road, which isn't shown. Lamps moved by up to 0.22 m and masts by up to 0.33 m in one coordinate, and the site has other triangles.
  - For the other six mistakes that leave something, the parts that stay kept their meshes and versions [run].
  - Their pixels can still change, because shadows and ambient occlusion of the missing parts are gone, and things behind them come into view [inferred].
- **How serious:** medium. The stage can't be proved this way.
- **Change:** compare meshes or versions, not pixels, and expect a change for the road. For pictures, check which objects are seen. Section 7 should say that the parts that stay follow the new value, not the old ground.

### 6. "An op that fails is called once" is false
- **Plan:** stage 1 has to prove it.
- **True:**
  - A group that is used twice with the same inputs calls the failing op in each use, because failures aren't in the cache. It happened to about 1 in 9 failures in random graphs [run]. Today's run ends at the first one.
  - Each of the six blocks has its own run and calls it again, and so does every later edit of the document while the mistake is there [read].
- **How serious:** low. The result is right, and it costs little: an unrelated edit while a mistake is there took 4 to 7 ms with the plan and 8 to 17 ms today [run].
- **Change:** "a failed node isn't run again for another output in the same run". One run for all blocks removes the other five calls.

### 7. Every node on the way has to be marked, or the message is wrong
- **Plan:** all tasks on the stack get the error. That is right, and it isn't optional.
- **True:** nodes that wait for a value already have an entry in the table of results [read]. If they aren't marked, the next output that needs one is told "a value needs itself", which is the message for a cycle [inferred].
- **How serious:** low, but easy to get wrong.
- **Change:** name this trap in the plan, and test a second output that needs a node in the middle of the failed way.

### 8. `outputs` changes while there is a mistake
- **Plan:** a failed output is listed if its type can be drawn.
- **True:** a table of places has a type that can be drawn, but no bodies in it. I made the lamps' places an output. It isn't in `outputs`, appears there while a lamp is outside of the ground, and goes away after the undo [run]. The healthy ground block shows this too.
  - A block without a name fails with the error of such an output, although nothing of it would be drawn [read]. Today it fails as well.
- **How serious:** low. Today `outputs` is empty after every mistake, so the plan is still better.
- **Change:** say in the guide that `outputs` can have more names while an output fails.

### 9. An error in an output that no block shows is told to nobody
- **Plan:** says so in one line of section 4, and doesn't list it as a risk or a question.
- **True:** with no block for the masts, a camera turned by 200 degrees gives no `Failed` block and no message at all [run]. Today every block names it.
- **How serious:** medium for agents. They edit a list, get no error, and the masts aren't in the picture for another reason: nobody shows them.
- **Change:** put it to the owner as a third question. One way is a note in the result of `update`, without a new state. With one run for all blocks the error is known there anyway.

### 10. The plan leaves out a decision, a rule and some texts
- **PD-033** says "A graph that fails shows nothing" [read]. The plan says that PD-033 still holds. Its reason does, but its text doesn't. Record a new decision that changes it.
- **Two kinds of error in a block without a name:** one output fails in the run, and another has a table that can't be drawn as it is. The plan doesn't say which error is shown. The prototype shows that of the run.
- **Tests and guides that aren't named:**
  - UberTopo's `test_dcc_proc_site.cc` expects that all six blocks fail for the gate. It failed with the prototype, as it has to [run].
  - UberTopo's `docs/design/procedural-generated-block.md` says for `Failed`: "The graph has an error" [read].
  - forgedcc's `site.test.ts` checks that each of the six results is `Failed` with the same text, for five of the mistakes [read].
- **How serious:** low.

## The questions for the owner, and the rejected ways

- **Question 1, hide only what depends on the mistake: agreed.** What is shown still depends only on the document. After an undo the meshes were the same as before for all ten mistakes [run].
- **Question 2, a block with all outputs stays empty: agreed.** But the plan should say in section 1 that such a block gains nothing. No name is the default [read], so the gain is only for graphs whose author gave each part an object.
- **Run only the output that a block names:** the plan rejects it for a weak reason.
  - It gave the same states, errors and `outputs` as the plan for all ten mistakes [run]. It is smaller and faster than the plan as written, and findings 2, 3 and 6 mostly go away.
  - Its real price is that `outputs` can only go by type for all outputs that weren't run, also without a mistake. The table of lamp places was then always listed for the healthy blocks [run].
  - One run for all blocks is faster still and keeps `outputs` right. So the plan's way is better, but only together with finding 1.
- **Keep the last good output, leave out a row, split the check of values:** the reasons hold. I found nothing against them.
- **Is it the right problem?** Yes, for seven of the ten mistakes. In the other three everything still disappears, as the plan says.

## What survived

- **The table in section 3:** all ten rows are right [run in UberTopo, with six blocks and one graph].
- **Everything on the stack needs the failed value** [read and run].
- **An output has the same value or error as in a run of only that output**, without limits and failed writes. 35,934 outputs of random graphs with groups, switches and feedback had no other difference [run]. In 457 of them only the write failed.
- **Rows of a table:** 360 comparisons with failing rows, also rows inside rows, had no difference, cold and with a warm cache [run].
- **The cache doesn't change errors** without limits [run].
- **Two mistakes at once:** each block gets the error of its own output. The gate's went to the site, the lamp's to lamps, trees and shrubs [run].
- **Without the option nothing changes:** same first error, values and state in 9000 random runs for each kind of limit [run]. Seven test programs of the evaluator passed [run].
- **Undo and versions:** blocks that didn't change kept their versions through mistake and undo [run].
- **An error is listed once**, not again after an unrelated edit [run, by the permanent tests].
- **A wrong name comes before errors of the run**, and the message lists the outputs [run].
- **forgedcc's C++ code needs no change:** the warnings group objects by their reason, so two errors give two warnings [read].

## Not checked

- Nothing was built or run in forgedcc. What is said about its tests, warnings and pictures is read or inferred.
- Feedback in a document's graph: only the evaluator was tried.
- Graphs with rows of tables were written by hand. The random graphs don't have them.
- Several threads, very large graphs (the longest chain had 3000 nodes) and the memory that one kept result needs.
- Only 15 permanent test programs ran, for about half a minute in all. The full tier didn't.
- The times come from one computer with other programs running. Differences of 1 or 2 ms mean nothing.
