# Pressure test of draft 1 of the plan for generated output

Part of [the plan](../2026-12-24-generated-output.md).

Done on 2026-12-24 by a fresh agent that had the plan and the code, but not the reasons behind the plan. It built a prototype of about 1,000 lines in a scratch checkout, against coredcc `172d291`. The prototype isn't kept. forgedcc wasn't built with it, and no script was run under Node.

**The core held:** a saved block whose output is only in memory, filled outside a command, showed G1 as a valid mesh with materials, undo, saving, loading and picking. coredcc didn't have to change.

## What broke, and what changed

| Finding | Shown | What changed in draft 2 |
|---|---|---|
| Comparing versions misses a group that is deleted and comes back by undo: the building stays away | run | The check also compares the document's epoch (section 4) |
| forgedcc can't call `update` before every evaluation: `cdcc.pick` and `cdcc.evaluateScene` answer with the old building, and the state says `Ready` | run | The state `Stale`, wrappers for scripts, and a wish for a function in coredcc (sections 4 and 7) |
| Picking and the picture number faces differently: with three placements none of 92 picks had the picture's number | run | Two functions for references (section 6), and a test with several placements |
| Buildings in saved files are refused once an op gets a new version | reasoned | PD-017 already forbids that for ops in the kept texts. The price is in question 1, and a saved document becomes test data |
| One bridge for all graphs is slow: 25.6 ms for 100 unchanged graphs, against 3.5 ms with one each | run | One bridge for each root graph |
| Each block makes its own mesh, about 2.7 ms, also for equal outputs | run | Meshes are shared by the output's hash |
| A copy of a building shares its graph | run | Said in section 2, and a command for an independent copy |
| An empty block counts as drawn, without a warning | read | Warnings for three states (section 7) |
| `duplicate`, `byteSize`, `assign`, `rekey` and one counter for versions weren't mentioned | run, read | Sections 3 and 4 |
| forgedcc has no collection of graphs, and names faces of complexes only | read | Collections in stage 3, and faces are a stage of their own |

## What was checked for the stages

- **Times:** one step of dragging a door takes 6 ms, and a change with 30 storeys about 88 ms.
- **Two documents in one process** don't affect each other.
- **A graph of another kind,** or a group used as the root, gives `Failed` with a reason.
- **A document that is loaded without its group** stays `Failed`, also if the group's file is appended afterwards. The pointer has to be set again.
- **Blocks that no scene shows** are run too. The first `update` after a load takes about 9 ms for each different G1.

## What wasn't followed

- **Values for the graph's inputs on the block itself.** One root graph could then serve many buildings. The plan leaves it for later, and nothing speaks against adding it then.
- **Running only what the active scene shows.** It isn't needed for K1.

**The three recommendations to the owner** were questioned too. The tester agreed with the saved block and with one mesh at first, and pointed out that tiles stay open.
