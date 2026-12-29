# Report parts that stand in each other

- **Status:** notes from before draft 1 (2026-12-29). This isn't a plan yet, and nothing is approved or built.
- **Asked for by** the [outcome of plan 9](2026-12-28-small-site-outcome.md#what-is-open): a building on the fence or a lamp in the drive is only seen in a picture.
- The owner said yes to drafting it on 2026-12-29. Work stopped the same day because the computer may have to be restarted.

## What the code has

- **An exact comparison of two solids:** `topo::overlap` (`topo/query/overlap.h`). It gives the widest ball that fits into both, and its middle. Solids that only touch don't overlap.
- **A command for objects:** `ubertopo.complex.overlaps` (`dcc/complex_overlaps.h`). It only takes objects that show a complex. It leaves out generated blocks, and it never compares parts within one object. forgedcc's guide tells people and models to run it after placing something.
- **What a block shows:** `GeneratedOutput::mesh` has every placed body with its id and matrix, and `row_keys` has the keys of its rows. So a message could say `store` and `l6`.
- **Checks in the tests:** `tests/support/site_checks.h`, F10. They compare the triangles of all parts of the site, and allow a post in the fence and the attached parts of one lamp or mast.

## What makes it difficult

- **A building isn't solid.** It is made of single faces around rooms that the graph states to be empty (`d1/172.inside empty`). As `filled_solid` reads it, a building has nothing that a lamp could stand in. The check needs everything that a body encloses. But then something that is meant to stand in a room would be reported too.
- **Some overlaps are meant:** feet of masts, lamps and posts in the ground, posts in the fence, parts at their connectors, and crowns of trees in each other.
- **The parts are in several outputs and blocks.** The lamps and the drive are in different ones. An op sees only what is connected to it, so it can't compare them without a change of the graph.
- **An error empties an output** ([PD-044](../procedural-decisions.md)). A lamp in the drive shouldn't make the lamps disappear.

## Where this points to

Not decided, and not tested:

- **A query that a host or a script calls,** as `ubertopo.complex.overlaps` is, and not an op. It would compare the parts of all generated blocks, change nothing, and cost nothing while somebody drags a slider.
- Each pair with the names of the blocks, the keys of the rows, the place and the depth.

## The prototype

- [prototype.cc.txt](2026-12-29-parts-in-each-other/prototype.cc.txt) runs the site, and five sites with a mistake. It compares all placed bodies twice: with what is stated solid, and with everything that is enclosed. It links `ubertopo_tests_shared.lib` with the flags of `test_small_site_checks`.
- **There is no result yet.** It compiles. Its first run was stopped after about two minutes because of the restart, and had printed nothing by then. Its output is kept back until the end, so it isn't known how far it came or which pairs are slow.
- **So the time is an open question.** Next: print after each group, leave out the ground at first, and give each pair a limit of work (`OverlapOptions::max_work`).

## Next steps

1. Run the prototype again, and see which overlaps a site without mistakes has, and how long each group takes.
2. Write draft 1 with questions for the owner.
3. Have it tested by a fresh agent.
