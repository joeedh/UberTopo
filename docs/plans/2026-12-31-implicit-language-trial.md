# Trial: can language models write implicit surfaces with the manual and the reader?

Status: **done**, [outcome below](#outcome). [Reviewed by a fresh agent](#review-of-draft-1) before the runs. All corrections are made except the first one, the edges of the mesher.

The [reader](2026-12-31-implicit-reader.md) is built and its [manual](../implicit-language.md) is written. Before this trial, no language model had used either of them. It
finds out what goes wrong before the graph node that makes a body from a program is built on them.

- The owner agreed on 2026-12-31: a plan, a review, then about 12 agents. Everything stays local until the owner has seen the results.

## What it decides

1. Which places in the manual and which error messages have to change?
2. Can the graph node be built on the language as it is? The language isn't ready if something has to change that would give programs already written another
   meaning, or that would make the reader refuse them.

It doesn't compare models or languages. Twelve runs are too few for that.

## Runs

- **12 runs: 12 tasks, one run each.** Opus 5.6, Sonnet 5.6 and Haiku 5.5 get 4 tasks each, at medium effort.
  - Opus 5.6 met 259 of 260 targets in the [experiment](2026-12-29-implicit-experiment-outcome.md) before, so Opus alone would show few weaknesses of the manual.
  - Each model gets two organic and two hard-surface tasks, and of each kind one old and one new task. Which one is drawn at random, with a fixed seed.
- **An agent gets** the manual word for word, a short instruction, the task with the box of the model, and two tools. It has no files, no other tools, no settings and no memory.
  It is `claude -p` with a small MCP server, as in the experiment.
- **`build(text)`** reads the program with the C++ reader and meshes it with the C++ mesher.
  - **If it is refused,** the agent gets the line, the column and the message of the reader or the mesher, word for word. For a value that isn't finite, that includes
    the line from `line_of_bad_value()`.
  - **If it works,** the agent gets four views and these numbers: extents, volume, center of mass, number of pieces and hollows, the surface area and extents of each named part with its
    material, and the mesher's warnings.
  - **What the design also plans and the trial doesn't have:** `measure`, sections, and holes that go through. The report says where an agent missed them. That isn't a fault of the language.
  - **Cells** are a third of the task's smallest detail, or larger if the box would have more than 2 million cells. The mesher may make 20 million triangles instead of 1 million.
- **`view(...)`** gives one larger picture from any side.
- **Limits:** 12 builds, 200,000 output tokens, 1 hour. A run that reaches a limit is judged by its last build that worked.
- **After the result** the agent gets one more message. It asks what was missing or misleading in the manual, which messages didn't help, and what the agent
  wanted to write but couldn't. `build` is locked by then. A run that was stopped at a limit isn't asked.
- **If the service fails,** the run is repeated, at most twice. All other failures count.

## Tasks

| | Old, with a tested judge | New |
|---|---|---|
| Organic | m01 oak with a flight lane, m04 standing stag, q1 hollow stump | 3 |
| Hard-surface | m05 hydraulic manifold, m08 bracket around two pipes, q2 fountain | 3 |

- **Old tasks** come from the [second set](2026-12-29-implicit-experiment-data/tasks-2.json), with prompts and targets unchanged.
- **New tasks** are there because the old ones hardly need `part`, `curve`, `revolve` and `around`, which are new in the language.
  - A fresh agent writes them without having seen the manual. It is told which kinds of shape are wanted: turned profiles, equal parts in a ring, and smoothly bent limbs with changing
    thickness, each in at least two tasks. The prompts are frozen before the same agent gets the manual to write the solutions.
  - All six ask for named parts with materials. The prompt gives the exact names and materials, and doesn't mention a function. Equal parts in a ring share one name.
  - Each has 8 to 10 targets that are stated in the prompt with numbers. At least two of them concern names and materials.
  - **Names are judged** by shares of the surface and by sample points at least 2 cells from the border of a part. A part's extents don't count, because borders between parts move by
    up to a cell, and a part can own a little surface where two parts are flush. `leg[0]` counts as `leg`.
  - Each comes with its checks for the judge, with one solution that meets all targets, made with the same tool, and with a faulty shape for every target.

## Measured

- **Refused builds,** each with its text, its message and its cause. The first question with the answer yes decides:

| Question | Cause |
|---|---|
| 1. Should it have worked by the manual? | Reader |
| 2. Did it run into a limit on steps, elements or calculations? | Limit |
| 3. Did the mesher refuse a shape that is thick enough for its cells? | Mesher |
| 4. Does the manual say that this isn't allowed? | Habit |
| 5. Would real Python with the library have accepted it? | Manual, because it is silent |
| 6. Otherwise | Agent |

- **The causes are sorted twice:** by me and by a fresh agent that doesn't see my list. Differences are reported.
- **What the next build did with the fault:** fixed it, avoided it by leaving something out, or repeated it.
- **Workarounds:** places where a program avoids something simple because the language doesn't offer it, or where it copies a library function.
- **Missed targets,** each traced to its cause: the language, the manual, a message, the report, or the agent's own geometry.
- **Shapes that are wrong without an error.** For each run, the report compares what the program's comments and the agent's last message claim with what was built.
- **The reader itself:** each run's last program is compared with real Python at 20,000 points.
  - **Reference for the four new functions:** a fresh agent writes them in Python from the plan of the reader, without reading the C++ code. The other functions come from the
    [prototype](2026-12-29-implicit-experiment-data/prototype/shapes.py).
  - **Tolerance:** 1e-9 of the model's size. Points are left out where the value jumps within 1e-7 of the size.
  - **Known differences don't count as faults,** but each place where a program meets one is listed: assignments such as `z -= 2` that change `p` in NumPy, `b = a; b += ...`, `~True`, a
    local variable with the name of a function, a hidden value that isn't a number, and those in the [list of the reader's data](2026-12-31-implicit-reader-data/README.md).
  - **Safety:** the reader skips annotations and doesn't check code that is never reached, so an accepted program isn't safe to run in Python. Before it runs, its syntax tree is checked: only the
    named functions of `np`, `np.linalg.norm` and `.append` as attributes, no name that begins with `_`, no annotations, no imports. It runs in its own process with limits on time and memory.
- **Also:** targets met, builds, tokens, time, which functions were used, and the answers to the last question. An answer counts as a fault only if the run itself shows it.

## Rules, fixed before the runs

**The language** is ready for the graph node if all of these hold:

- No fault needs a change that gives existing programs another meaning, or that makes the reader refuse them.
- No last program differs from real Python, apart from the known differences.
- No shape came out wrong without an error because of the language, in a way that only a change of the language could prevent.
- Each of `part`, `curve`, `revolve` and `around` was used correctly in at least two runs. If one wasn't, the answer stays open for that function.

**The manual and the messages** don't pass or fail. The result is a list of corrections. Everything that was refused in three or more runs is on it, also if the cause is a habit.

If the language isn't ready, its faults are corrected first, and the owner decides whether a second trial follows.

## Steps

1. Review of this plan by a fresh agent. **Done.**
2. The program behind `build`, the changes to the experiment's server and runner, the six new tasks, and the Python reference.
3. Dry run with one old task that isn't among the twelve. It doesn't count. After it, a checksum fixes manual, tools, tasks and judge.
4. The 12 runs, at most 4 at a time.
5. Judging, causes, comparison with Python.
6. Outcome in this file, with the list of corrections in the order of their importance. Nothing is corrected before the owner has seen it.

The program behind `build`, the server and the judge stay outside the repository. The new tasks, the programs and the results are kept next to this plan.

## Limits of this trial

- One run for each task says what can go wrong, not how often.
- The agents know Python and NumPy well. The trial says nothing about people who write programs by hand.
- The causes are sorted by me, who built the reader, and by an agent of the same model. So every cause is listed with its text and message.

## Review of draft 1

A fresh agent checked the plan with its own experiments.

| Finding | Change |
|---|---|
| The comparison with Python had no reference for the four new functions, and would have failed on differences that were accepted before | Reference by a fresh agent, tolerance, list of known differences |
| Accepted programs aren't safe to run in Python. One that got past the earlier test harness called a function of the operating system | The syntax tree is checked first |
| The rule left out changes that make the reader refuse programs, and would have passed with four untested functions | Separate rules for the language and for the manual |
| "8 of 10 refused builds corrected" would fail good runs: in the second pilot it was 5 of 8, and those runs met every target | No threshold; each case is reported |
| Two people would sort the causes differently, and the mesher and the limits had no class | Questions in a fixed order, and a second sorter |
| The border of a part moves with the size of the cells, and flush parts share their surface | Names are judged by shares and by points away from borders |
| The trial's tools lack `measure`, sections and through holes | Stated above; such cases aren't faults of the language |
| `build` still worked during the last question | Locked |
| First drafts of 20 to 30 programs without tools would find refusals at a lower price | Not done. The owner agreed to about 12 runs |

- **Replay of earlier texts:** the reviewer ran 116 saved programs of the experiment through the new build tool. The reader refused 11: 2 had deliberate mistakes, and 9 had lists of more than
  5,000 elements. All 9 were code with which agents measured their own shape, for which the trial's report gives the volume and the center of mass.

## Outcome

**The language is ready for the graph node, except that `around` is untested.** The [data](2026-12-31-implicit-language-trial-data/README.md) has the programs, the results and the new tasks.

| | |
|---|---|
| Targets met | 126 of 128 by the frozen judge. One of the two misses is the judge's mistake, so 127 |
| Runs that met every target | 10 of 12 by the frozen judge, 11 after the correction |
| Builds | 27, of which 1 was refused. 5 runs needed only one build |
| Time and tokens of a run | 57 to 213 seconds, 5,700 to 42,200 output tokens |
| Cost of all runs | $2.67 |
| Last programs compared with real Python | 12 of 12 give the same values, to 3e-16 of the size |

**The rules for the language:**

- **No fault needs a change that affects existing programs.** Everything on the list below adds something or explains something.
- **No program differs from Python.**
- **No shape is wrong without an error because of the language.** The jagged edges described below come from the mesher.
- **Use in last programs:** `part` in 11 runs, `curve` in 7, `revolve` in 5, `around` in none. Agents made their rings with a loop and `turn`, or with their own sines and cosines. One said
  why: the arms overlap at the hub, and the manual recommends a loop for that. So the question stays open for `around`.

### The refused build

- **m05, Sonnet:** `cut` with five tools. The message was "`cut` got 6 arguments, but has at most 2: d, tool. For several tools, write `cut(d, union(a, b))`." The next build did that and worked.
- **The two sorters differ:** I called it a habit, because the manual gives `cut(d, tool)`. The fresh agent called it the agent's mistake, because the manual doesn't say that only one tool is
  allowed. It added that this depends on whether a signature counts as a ban.

### The missed targets

- **m04, Haiku, `antler_gaps`: the agent's geometry.** The antlers are 0.019 m apart instead of 0.055. The agent gave the distance between their centers and claimed that all targets were met.
- **q2, Haiku, `piers`: the judge's mistake.** It looks for the piers at a height of 0.40, but this fountain's basin and piers end at 0.385. At 0.20 and 0.30 there are eight.

### Found in the mesher: sharp edges at an angle to the grid are jagged

- **Visible** on the petals of o2 and the ridges of h2. The agent of h2 noticed it in the picture.
- **Measured** as the distance from the true edge to the mesh, in cells. The method itself adds about 0.05:

| Edge | 95 % of the edge is within | Largest |
|---|---|---|
| Box along the axes | 0.09 | 0.14 |
| Turned box, 90° edges | 0.14 to 0.24 | 0.45 |
| Ridge of 62° around the z axis | 0.53 to 0.59 | 0.75 |

- **Smaller cells don't help:** with half and a quarter of the cell, the error in cells stays about the same.
- **The likely cause is known:** the mesher keeps each vertex inside its cell. The [comparison](2026-12-30-implicit-mesher-comparison.md) found that most of the error comes from this, and
  that without it ten times as many places cross. I haven't tested that on these edges.
- **Single vertices can also lie beyond a flat face.** In m05 one is 0.24 mm below the ground (0.3 cells), in q1 one is 0.85 mm below it (0.07 cells). Both agents spent a build on it.
- **Everything else fits:** the meshes' volumes agree with the programs within 1.3 %, which is at most 2.5 standard errors of the sampling.

### Corrections, most important first

The owner agreed to all of them on 2026-12-31. Numbers 2 to 9 are done. The first one gets a plan of its own.

1. **Mesher: let a vertex leave its cell** where nothing crosses because of it. This needs its own plan and measurement.
2. **Manual: say how exact the built surface is,** and that a flat cut can end slightly beyond its plane (m05, q1, o3).
3. **Manual: show how to split one body into named parts,** and say who owns the surface where two distances are equal (o1, h2, h3).
4. **Manual: show an outline as a distance in 2D and a shape along x or y,** and say which distances are exact (h1, m08, m05).
5. **Manual and plan of the reader: complete the list of functions that hide a value that isn't a number.** Found while preparing the trial, not in a run: also `np.clip`, `np.sign`, `%`, `np.min`, `np.max`,
   `fade`, the joints, and `box`, `cylinder`, `ellipsoid`, `extrude` and `revolve` at such points.
6. **Language: add `np.interp`** (o3, h3). It is refused today, with a hint to use `np.where`.
7. **Language: add `smooth_intersect`** (o1 wrote `-smooth_union(-a, -b, k)`).
8. **Manual, single sentences:**
   - Outlines close themselves, and repeating the first point does no harm (q2).
   - `sweep` has round ends that reach one radius beyond its points (o2).
   - `cut` and `smooth_union` take two shapes (m05 and the author of the tasks).
   - `[::-1]` reverses a list (h1). It already works.
   - About how many calculations a shape costs (m01).
9. **Message:** the smallest cell is given as 0.7 mm, but is 0.73 mm.

**Not a fault of the language:** four agents missed a way to measure widths, gaps or sections (m01, m04, o1, o3). m01 used 4 of its 7 builds for test shapes. The missed antler gap would have shown in
a section. The design plans `measure` and sections, and this supports building them early.

### What this outcome doesn't show

- There was one run for each task, and the prompts give exact numbers, which suits these models.
- The checks measure only what the prompts ask for. The stag meets 11 of 12 targets, but its antlers are ten parallel rods.
- Most agents calculated their dimensions and looked at few pictures: 7 of 12 asked for no larger view.
