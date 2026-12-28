# Plan 8, stage 6: spacing

## Result

- The op `prune.spacing` is built. With 444,889 rows it takes about 390 ms, and with a million about 950 ms.
- The graph `stand` now runs with its seedlings, their spacing, the noise mask and the placing. On the tile of 2 km, 58,346 of 444,430 seedlings stand after the spacing, and 45,951 after the noise.
- The first run takes 1.6 s and uses 190 MB. Both are within the goals, with three masks and the record still missing.
- **One time is above the plan's limit:** another limit for the noise takes 640 ms on the tile of 2 km. The goal is 200 ms, and the plan wants to stop above 500 ms in stage 9. The ops themselves take about 80 ms of it. The rest is the evaluator's bookkeeping of ids ([below](#what-takes-the-time-outside-the-ops)). **[Stage 6b](stage-6b-books.md) brought it to 180 ms.**
- No committed hash, id, draw key or kept text changed. `all_ops.txt` has one new line.

## What is built

| File, in `source/ubertopo/` | What it has |
|---|---|
| `proc/nodes/scatter/prune_spacing.cc` | The op: ranks, radii, refusals, the two outputs |
| `proc/nodes/scatter/spacing.*` | The rule for two circles, and the search |
| `proc/nodes/scatter/number_order.h` | A fast sort of many rows by a number |
| `tests/test_proc_spacing.cc` | New test, 1.8 s. `--times` prints the times, `--reach` how far a change reaches |
| `tests/test_proc_stand_graphs.cc` | The placing with the real spacing. `--times` prints the numbers of the stand below |

## How it works

- **One pass** through the rows, the strongest first. Each row is compared only with rows that stay.
- **The search** uses a tree that halves the places again and again. Each node has a box around the whole circles below it that stay. So a few large circles make only their own boxes larger, and mixed radii need no special case.
- **Each half has the same number of places,** wherever they are. So clusters, lines and places far from the origin take no longer than an even spread.
- **The comparison** divides the differences in x and y by the sum of the radii, adds the squares and compares with a constant. It is the same in both directions and on every compiler, and it can't overflow.
- **Sorting** goes by the bits of the numbers and not by comparing pairs. With it, making the tree takes 100 instead of 260 ms.

## For the guide

> A plant is missing because a stronger plant stood closer to it than their two radii together. "Stronger" means a higher priority. A mask after the spacing, such as a road or a clearing, may have taken that stronger plant away since, so the gap can look as if it had no reason.

- **Dense seedlings don't give a dense stand.** The circles of the plants never overlap. With the radii of `stand` they cover about 55% of the ground at most.
- **If crowns should overlap,** the radius for the spacing has to be smaller than the crown.

## What differs from the plan

| Difference | Why |
|---|---|
| Two rows whose circles overlap by up to a millionth of the sum of their radii only touch, and both stay | Places are rounded. For shrubs every 0.3 m with a radius of 0.15 m, chance would otherwise decide which ones go. In a test, over 100 of 2,000 such pairs were rounded to less than the sum |
| Two rows with radius 0 never exclude each other, also in one place | Their distance isn't less than the sum, which is 0 |
| The op refuses rows that need more than a billion steps, or 1,000 for each row if that is more | See the next section |
| With a column `priority`, `seed` changes nothing | Equal priorities go by draw key, as `ops.md` says. Leave out `priority` for a random order that depends on the seed |

## Inputs that could take long

One million circles, the search alone, in ms:

| Kind | Time | Stay |
|---|---|---|
| Equal radii | 619 | 298,656 |
| Mixed radii | 586 | 285,364 |
| A few large ones among many small ones | 652 | 632,003 |
| Radii from a millionth to 1,000 | 600 | 431,191 |
| The largest first | 743 | 951,643 |
| Clusters | 419 | 14,424 |
| On a line, on a slanted line | 535, 632 | 465,435 and 737,297 |
| 60,000 km from the origin | 523 | 335,041 |
| All in one place, radius 0 or 1 | 145 | 499,396 |
| All with radius 0 | 596 | 1,000,000 |
| All inside one radius | 559 | 1 |
| A large one last, after a million small ones | 661 | 999,992 |

- **One kind of input is slow:** many small circles on a ring, and then many large ones that fill the ring without reaching the small ones. Each large one has to look at all small ones. 40,001 such circles take 1.3 s.
- **With 200,001 of them the op gives up** after 5 s and says why. The number of steps follows from the input alone, so a graph is refused on every machine or on none.

## How far a change reaches

Half of the ground taken away, 100 stands with an edge of 1.2 km each, a seedling every 3 m, radii as in `stand`:

| Priority | Farthest plant that differs | Plants that differ, for each 100 m of edge | Farther than 20 m, on 120 km |
|---|---|---|---|
| The radius with the size | 33.5 m | 11.6 | 146 |
| Random | 21.7 m | 6.2 | 3 |
| Follows the position | 96.8 m | 34.4 | 4,947 |

- The plan had 18.7 m for the size as priority, from only 10 seeds and other radii. `ops.md` has the new number.
- There is no upper limit. 33.5 m is only what these 100 stands show.

## The stand

Ground covered means the area of the circles of the spacing. Shares are oak, pine, hazel.

| 2 km | Plants | For each hectare | Shares in % | Ground covered |
|---|---|---|---|---|
| Seedlings | 444,430 | 1,111 | 40.0, 30.1, 29.9 | – |
| After the spacing | 58,346 | 146 | 46.7, 16.1, 37.2 | 55.3% |
| Noise above −0.2 | 45,951 | 115 | 46.7, 16.0, 37.3 | 43.5% |

| 600 m | Plants | For each hectare | Shares in % | Ground covered |
|---|---|---|---|---|
| Seedlings | 40,000 | 1,111 | 39.9, 29.9, 30.2 | – |
| After the spacing | 5,278 | 147 | 46.5, 16.1, 37.3 | 55.6% |
| Noise above −0.2 | 4,140 | 115 | 46.8, 16.3, 36.9 | 43.8% |

- **The shares** agree with section 3 of the plan: 47, 16 and 37%.
- **The number of plants** agrees with the pressure test's 58,307. The 83,600 plants and the cover of 42% in section 3 of the plan belong to other radii (1.5 to 4 m, without species). So the times of the plan, which count with 84,000 plants, are for a larger stand than this one.

### Is −0.2 a good limit for the noise?

| Limit | None | −0.4 | −0.3 | −0.2 | −0.1 | 0 | 0.1 |
|---|---|---|---|---|---|---|---|
| Plants for each hectare, 2 km | 146 | 138 | 129 | 115 | 95 | 74 | 51 |
| Ground covered, in % | 55 | 52 | 49 | 43 | 36 | 28 | 19 |

- **Yes, −0.2 can stay.** The noise takes away 21% of the plants. Inside the patches the stand is as dense as without it, and about a fifth of the ground becomes glades.
- **It is an open wood** and not a closed one. That comes from the spacing and not from the noise: without any noise the cover is 55%.
- **For a denser wood,** use a smaller radius for the spacing. A lower limit of the noise can't give more than 55%.
- This is a judgement from numbers. The picture for this stage is still to be made.

## Times and memory of the stand

Release, clang-cl, medians of 7 runs. The run has the seedlings, the spacing, the noise mask, the placing, the ground's heights and the plants' bodies. The road, the other three masks and the record aren't in it. The memory of an op is what the cache got until the next op was called: its results and their copies when they enter or leave a group.

| First run | 2 km | 2 km, memory | 600 m |
|---|---|---|---|
| `prune.spacing` | 393 ms | 58 MB | 32 ms |
| `sample.lattice` | 312 ms | 44 MB | 31 ms |
| `random.pick` | 45 ms | 6 MB | 4 ms |
| `column.by_text` | 23 ms | 3 MB | 2 ms |
| `random.value` | 19 ms | 3 MB | 2 ms |
| `filter` | 15 ms | 15 MB | 1 ms |
| `place.at` | 11 ms | 5 MB | < 1.5 ms |
| `ground.height` | 11 ms | 7 MB | < 1.5 ms |
| `random.turn` | 11 ms | 5 MB | < 1.5 ms |
| `place.turn` | 9 ms | 8 MB | < 1.5 ms |
| `column.lookup` | 9 ms | 3 MB | < 1.5 ms |
| `column.math` | 7 ms | 3 MB | < 1.5 ms |
| `field.noise` | 5 ms | 4 MB | < 1.5 ms |
| `place.offset` | 5 ms | 5 MB | < 1.5 ms |
| `column.join_text` | 3 ms | 6 MB | < 1.5 ms |
| Bodies of the plants | about 12 ms | under 1 MB | 12 ms |
| Outside the ops | 732 ms | – | 52 ms |
| **The whole run** | **1,625 ms** | **190 MB** | **145 ms, 18 MB** |

| | 2 km | 600 m | Goal | Stop above |
|---|---|---|---|---|
| First run | 1.6 s | 0.15 s | 2.5 s | 5 s |
| Another limit for the noise | **0.64 s** | 0.04 s | 0.2 s | 0.5 s |
| Another shape of the oaks | 0.13 s | 0.02 s | 0.3 s | 0.6 s |
| Memory of all values | 190 MB | 18 MB | 300 MB | 512 MB |

- **What is still missing in the first run:** three masks and the record. If each new op on 46,000 to 58,000 rows costs about 50 ms outside itself, as those here do, the first run comes close to the goal of 2.5 s.
- **`prune.spacing` alone,** 444,889 rows: 75 ms for ranking, 175 ms for the search, 100 ms for the two tables. Nobody uses the table `rest` in `stand`, but it is made and kept.
- **The cache** is full after about seven changes of the noise's limit (512 MB) and then throws out the oldest results.

### What takes the time outside the ops

After another limit for the noise 12 ops run, nearly all on 46,000 rows, and 560 ms pass outside their functions.

- **The reason:** the seedlings come out of a group, so each id has an entry with the group's node and its id inside. After each op the evaluator collects these entries again for every row of the result, with a binary search among 58,000 entries for each one. It then hashes a list with one line for each row.
- **An experiment,** taken back again: looking up an entry near the place that the id's first bits suggest, instead of by a binary search. All results stayed equal. The change of the limit then took 460 instead of 670 ms, and the first run 1.40 instead of 1.66 s. Of what was left, about 210 ms went into the search for levels and entries, 60 ms into hashing, and 110 ms into the four crossings of groups.
- **What would help more** (not tried): ten of the twelve ops give exactly the ids that one of their inputs has. Only `filter` and `place.at` don't. Such a result could take over the whole list from its input, without a search.
- **Recommendation** (done in [stage 6b](stage-6b-books.md)): a small stage for this before stage 9. It belongs to `proc/run/ids.cc` and to no op, and it helps every graph with groups. It must not change a hash, and the tests of the kept texts and of random graphs check that.

## Tests

- **Against a plain version** that compares all pairs: 16 kinds of circles, 40 sets of each with up to 1,240 circles. The kinds have mixed radii, a few large ones, radii that differ by a billion times, clusters, lines, places far away, a grid where circles touch, one place, radius 0, and lengths of 1e−200 and 1e300.
- **S6 of the proof,** with a formula of its own: no two that stay are too close, and each one that went has a stronger one that stays and is too close.
- **The op:** both tables with ids, draw keys and columns, with and without radii and priority, four orders of the rows, columns in another order of rows, equal priorities, equal draw keys, other seeds, all refusals, no row, one row, and two depths of groups.
- **The work** is counted in steps and not in time: at most 30 for each circle, for all kinds.
- **A pinned hash** over 24 graphs.
- **In `stand`:** no two plants are too close, the shares are those of the plan, another shape or another limit of the noise doesn't run the spacing again, and no plant that stays changes.
- **Ran and passed,** Release with clang-cl, 13 s together: `test_proc_` `spacing`, `scatter`, `stand_graphs`, `kept_texts`; `test_shape_` `lattice`, `all_ops`; `test_dcc_proc_kit`.

## Faults put in on purpose

Each was taken out again.

| Fault | Found by |
|---|---|
| Ties go by row, or the priority is reversed, or the outputs are swapped | `test_proc_spacing`, the plain version of the op |
| Radii or priorities are read by position instead of by id | The same |
| The seed is ignored, or the stream is that of `random.value` | The same |
| Equal draw keys go by row and not by id | First by **nothing**. A new test has rows with equal draw keys. No op of the product makes such rows today |
| A negative radius is accepted | The test of refusals |
| Only the larger radius counts, or circles that touch exclude each other | `test_too_close` |
| Lengths are squared before they are divided | `test_too_close`, and the kind with lengths of 1e−200 |
| Boxes have only the centers, or aren't rounded outwards | The comparison with all pairs. The second one only 2^56 m from the origin |
| Boxes stop growing too early on the way up | The comparison with all pairs |
| A row that goes still takes others away | The comparison with all pairs |
| Only the nearest part of the tree is searched | The comparison with all pairs |
| Many rows with radius 0 in one place look at each other | First by **nothing**, as the result is right and only slow. The step count now has this kind |
| The op has no limit for the steps | Only `--times`, which needs 5 s for it and is run by hand |

## What wasn't checked

- The whole stand: the road, three of the masks and the record aren't in the runs above. The ops for the masks and the record aren't built, and without its mask the road isn't needed.
- The picture of this stage. Somebody else makes it.
- Debug builds, gcc and cl, Linux and the sanitizers. Only CI runs those.
- The rest of UberTopo's tests wasn't run.
- **A trap for tests of the next stages:** a list entry with the key 0 gets its id and draw key from its place in the list. So in another order of the entries it is another row. Keys in a test have to start at 1.
