# Parts that stand in each other, stage 4: forgedcc

Built 2026-12-29 in forgedcc, branch `procedural-overlaps`, which pins UberTopo `b74b058`.
Part of the plan [Parts that stand in each other](../2026-12-29-parts-in-each-other.md).

## What was built
- **Headless mode, both front ends:** `command.run` (`command_run` for models) runs the changed graphs before `ubertopo.generated.overlaps`.
  A client that changes a table and then runs the command sees the new site.
- **Scripts:** `generatedOverlaps(ctx, options)` in forgedcc's `source/forgedcc/ts/generated.ts` runs the changed graphs and then the command, with types for
  the options and the answer. `cdcc.run` of the command still doesn't run them. All changed blocks are then in `notCompared` as `Stale`, or as `NotRun` if
  their graph never ran, so a forgotten update can't look like a clean site.
- **An error in a graph** doesn't stop the command. Its blocks are in `notCompared`, and the others are compared.
- **Texts:** `docs/headless.md`, `docs/headless/methods.md`, `docs/scripting-geometry.md`, the instructions for models and the guide's list of topics. They
  say to read `notCompared` first, that overlaps that are meant are listed, that groups with a small share come first, and what the command can't find.
- **Tests:** a case in `tests/node/site.test.ts` (clean, a lamp in the drive, a lamp on the road, an error, and no update by hand), and one through the
  headless mode in `tests/node/headless/generated.ts` (one lamp in another, and an error).

## Measured
In the fenced site, through the MCP server, with clang-cl in RelWithDebInfo:

| Site | Groups | Characters | Time |
|---|---|---|---|
| Clean, just opened | 10 | 5381 | 1.6 s |
| Clean, again | 10 | 5381 | 1.3 s |
| Lamp `l6` in the drive | 11 | 5833 | 1.4 s |
| Lamp still there, gate at 120 degrees (`Site` isn't compared) | 6 | 3699 | 1.2 s |

- The clean site has 10 groups here and 9 in UberTopo's tests. forgedcc's copy of the site gives each tree species its own leaf material, so the
  group of trees that touch is two groups: oak with oak, and oak with pine.
- The group of the lamp in the drive is third, after those two. It names `l6` and the point (12, -25, 107.827).
- Moving that lamp lets two more shrubs grow, 21 instead of 19. The counts of other groups can change with an edit.

## The rest of the pin
- UberTopo#57 and #59 (sheets that may cross) needed no code in forgedcc. `ubertopo.complex.validate` has six more outputs: the test that compares its whole
  answer now expects them, and `docs/headless.md` says that permitted crossings aren't faults.
- The headless test of a generated face's members lacked `rowKey` and `copyRowKey`, which UberTopo `37c08a5` added. That is fixed.

## Checked, and not
- `forgedcc.node` and `forgedcc_generated_tests` build, and the TypeScript passes its type check, with all test suites.
- Scripts that aren't kept ran the cases above in the site and through both front ends. With both updates taken out, every site check failed, and both front
  ends reported `NotRun`.
- No permanent test ran, as the owner asked. The first run of the new cases is CI's.
- MSVC and Debug weren't built.
