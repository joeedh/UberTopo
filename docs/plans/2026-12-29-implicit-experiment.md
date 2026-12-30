# Experiment: do named parts and analysis tools help LLMs model with implicit surfaces?

Status: **ended after the second pilot** (2026-12-30): 259 of 260 targets met, so the main part didn't start.
The result is in the [outcome](2026-12-29-implicit-experiment-outcome.md). The design it serves is [implicit-surfaces.md](../design/implicit-surfaces.md).

- The owner approved the prototype and the experiment ("3: yes").
- Draft 2 was [tested by a fresh agent](#pressure-test-of-draft-1), built and [piloted](#pilot-2026-12-29-the-tasks-are-too-easy). Its tasks were too easy.
- Draft 3 had harder tasks and was [tested by another fresh agent](#pressure-test-of-draft-3).
- Before draft 3, the owner answered "Yes" to the question whether to replace the 18 main tasks with harder ones that state goals, and to run a second pilot
  of 24 runs with Opus 5.6.

## What it decides

1. Is the language of named parts, places and joints worth building, compared with distance functions written as code?
2. Are the analysis tools worth building, compared with pictures alone?
3. Does the mesher of Manson and Schaefer keep sharp edges well enough for hard-surface shapes?

## Conditions

| | All tools | Pictures only |
|---|---|---|
| **Parts** (the new language) | A | B |
| **Code** (a distance function in Python) | C | D |

- **Everything else is equal:** model, effort, limit on tokens and builds, task text, mesher and cell size.
- **Code is a strong opponent on purpose.** It has variables, loops, functions, array arithmetic, and a library with the same shapes
  as the language, cuts, moves, turns, mirroring, and smooth unions. The blend that fades away from a joint is in it too, with an example.
- **Pictures only:** a build says whether it worked and gives the four views with a scale. Errors in the text are explained
  in all conditions, but never with a value that the model's code has computed.
- **All tools:** the build report, measurements, explaining a point, sections, profiles, and the comparison with the last build.
  - In A they know the parts by name, and the text can hold requirements.
  - In C they work on the whole shape, or inside a box that the caller gives. Code has no parts to name. This difference belongs to
    the language, and is part of what is measured.
- **Not in the prototype:** sensitivity, fitting and comparison with a reference.

## Tasks, second set

16 main tasks and 6 for the second pilot. The first set (18 + 3) stays in the results as the easy end of the scale.

### What makes them hard

The first set stated every size and position, so a model could be calculated without looking at it. In the second set:

- **Goals instead of coordinates.** The prompt says what the shape has to do: clear a path, hold a stated amount, stand without falling over, enclose a given
  object with 1 mm of air. The agent chooses the sizes.
- **Goals that pull against each other,** such as light and stiff, or many limbs and free space below them.
- **Quantities that nobody can work out in the head** from the text: the volume of a blended body, its center of mass, the thinnest place, the
  smallest gap between limbs that were placed by angle.
- **20 to 50 parts** in a sensible solution.
- **Change tasks come in three steps.** The agent gets a finished model of 20 to 50 parts, written by someone else, and one request. When it has finished,
  it gets the next request, and then a third. A later step touches what an earlier one has made. Everything else has to stay as it was.

### Rules

- **8 new shapes and 8 change tasks,** half organic and half hard-surface in each.
- **8 to 12 targets for each task,** measured on the final mesh. For a change task they cover all three steps. The state after each step is saved and judged
  too, but only the final shape counts for the score.
- **At most 2 targets per task that no tool prints and no picture shows** (center of mass, stability, amount held). They add the same noise to all conditions.
- **Every target is marked beforehand** as printed by a tool, visible in a picture, or neither. The report gives results for each class.
  If the tools only help with what they print, the report says so.
- **Every requirement that is measured is stated in the prompt,** with its number and tolerance. Difficulty never comes from a requirement that is unclear or
  hidden.
- **A fresh agent writes them** and doesn't know the languages or the tools. The tools exist by now, so from here on they are only corrected, and get no new
  functions for these tasks.
- **Definitions without traps:**
  - Thickness counts only between opposite surfaces whose normals are within 30° of opposed, away from edges.
  - Gaps between limbs count outside a stated distance from their joint.
  - Amounts held get a tolerance of at least 2 %.
  - "Nothing else changed" leaves out the regions of all three requests, and those regions are stated.
- **Sizes that can be built and judged:** the finest feature is at least 1/60 of the longest side of the model. Each solution is built and judged in both
  languages before the freeze, with its time and memory.
- **Check of difficulty before the pilot:** an agent that sees only pictures gets three builds for each task. The task stays if at least 2 targets are still missed.
  This chooses tasks that are hard to solve by looking, so the result holds for such tasks only. The report has to say so, next to the first pilot's 100 %.
- **Each task is then solved in both languages** by an agent that isn't the author.
- **Given models are translated into both languages from one neutral description** by an agent that hasn't seen the requests, with the same names and the same comments.
  Regular repeats, which code writes as a loop, make up at most a third of the parts. The number of lines that each request touches is counted in both.

## Runs

- **First pilot: 24 runs,** done. **Second pilot: 24 runs** (6 tasks × 4 conditions × 1). **Main part: 192 runs** (16 × 4 × 3), in random order. Together 240.
- **A pilot** finds faults in the setup, sets the limit on tokens, and measures variation and use. Its results don't count. After it,
  nothing changes in tasks, tools or prompts.
- **Model:** Opus 5.6 at medium effort. If the mean score in the second pilot is over 85 % or under 30 %, the main part doesn't start and the owner is asked. The same
  holds if there are fewer than 5 targets on which the conditions differ.
- **An agent is `claude -p`** with its own short system prompt, no built-in tools, no settings, no memory and no session file. Its only tools
  come from a small MCP server. It runs in an empty folder with a random name, because it can see the folder's path.
- **Limits:** 12 builds for a new shape. In a change, each of the three requests gives 6 builds, and unused ones are kept. A build may take 600 s, a run 2 hours
  and 200,000 output tokens. The server counts the builds, and tokens are counted from `message_delta` events. A run that hits a limit is stopped and
  judged by its last build that worked.
- **A run that fails through the service** (an error of the API or a rate limit) is repeated, at most twice. Every other failure counts.

### Code from an agent never runs as Python

- **Why:** the first draft's syntax check was broken by the test: with NumPy in reach, code could read and write files and call Windows.
- **Instead,** the prototype reads the code into a syntax tree and carries it out itself. It knows arithmetic, comparisons, indexing of the points,
  assignments, functions, `if`, `for` over a range or list, and about 40 named functions. Everything else is an error, among them attributes, imports,
  `raise`, `assert` and text formatting.
- **Each build is a process of its own** with limits on time, steps and memory.
- **An error gives the line and a fixed text,** so a condition with pictures only can't use errors to measure.

## Judge

- A separate program that reads the final mesh and shares no code with the tools.
- It is tested on shapes with known answers, and on faulty shapes for each target.
- It doesn't know which condition a mesh is from.
- The mesh for the judge is made with cells half the size of those the agent sees.
- **Both languages are meshed by sampling every cell.** The shortcut that skips empty cells needs a steepness, which only the language of
  parts knows.
- **The mesher is shared,** so 20 results are also checked against the field itself, by sampling it on a finer grid.

## Measured

- **Main number, the score of a run:** (targets met − targets met by the start) / (all targets − targets met by the start), and at least 0. The start is the
  given shape, or a plain ball for a new shape. So doing nothing gives 0, and breaking something that was right costs points.
- **Also:** runs with all targets met, unwanted changes, failures to give any shape, errors in the text, all tokens in and out with the
  manual, cost, time, and which tools were called.
- **The agent's own claim** that it is finished and right, compared with the judge.
- **Every build is kept** with its text, report, pictures and score, so progress per build can be seen later.
- **A blind ranking of pictures** of the organic tasks, because targets don't say whether a tree looks like a tree. It is reported and doesn't decide.

## The rule, fixed before the runs

- **Interval:** 95 %, from a paired t test on the differences per task (16 values).
- **Language** is judged by A − C. **Tools** are judged by A − B if the language passes, and otherwise by C − D.

| Result | Condition |
|---|---|
| Passes | Mean at least 15 points, and the interval is above 0 |
| Fails | Mean below 5 points, and the interval ends below 15 |
| Unclear | Everything else |

| Language | Tools | What follows |
|---|---|---|
| Passes | Passes | Build both |
| Passes | Fails | Build the language with pictures and good errors |
| Fails | Passes | Build only the tools, for meshes from any source |
| Fails | Fails | Build neither |
| One is unclear | | The owner decides, with the failures sorted by cause |

- **Tokens and cost** are reported with intervals and don't decide.
- **What this can and can't show:** the reviewer simulated a design of about this size (20 × 3) with guessed variation. The interval is
  about 20 points wide. A true difference of 20 points passes in 70 % of cases or more. A true difference of 10 will mostly come out as unclear.
- **Organic and hard are also reported apart,** without a rule.
- **Leaving out single tools** comes afterwards and only if the tools pass. The owner is asked first, because those runs aren't part of the 240.

## The mesher's own test

- A turned box with a crossing cylinder, a thin sheet, a cone's tip and a blended pair.
- Measured: whether every edge has two triangles, crossing triangles, distance of the edges from the true ones, and triangles.
- Passed if there are no crossings and no open edges, and sharp edges are within a tenth of a cell. If it failed, the hard tasks would be
  dropped.

### Result (2026-12-29): passed

A Python prototype on a uniform grid with cells of 4 cm, without the paper's cleanup step.

| Shape | Open edges | Crossings | Other |
|---|---|---|---|
| Turned box with a hole | 0 | 0 | Edges at most 0.059 of a cell from the true ones. Volume right to 0.01 % |
| Sheet of 0.2 cells | 0 | 0 | Volume right to 0.3 %, but it has small holes |
| Cone, blended pair, box along the axes | 0 | not checked exactly; none found with rounded numbers | |

- **Crossings need exact arithmetic to count.** With rounded numbers the first two shapes seemed to have 15 and 8. In exact arithmetic there
  are none.
- **Thin sheets are whole from 0.3 of a cell on.** Thinner ones get holes: a few at 0.2, many at 0.1. So the design's rule of two
  cells for the smallest width is on the safe side.
- **Many triangles:** 61,000 for the box, which is 1 m long. A real system needs the cleanup step, an octree and joined flat faces.

## Steps

1. Prototype, tools, judge, first set of tasks, first pilot. **Done.**
2. Test of this draft by a fresh agent.
3. Second set of tasks by a fresh agent, then their freeze.
4. Additions to the judge and their tests; the runner for tasks in three steps.
5. Given models and solutions in both languages.
6. Second pilot of 24 runs, then a freeze of everything. The expected use of the main part is told to the owner before it starts.
7. 192 runs, judging, and a report in `docs/plans/2026-12-29-implicit-experiment-outcome.md`.

The code is thrown away, except for three files that define the tested language (decided afterwards, see the outcome). The tasks, prompts, results of each run and the report are kept with the outcome.

## Pilot (2026-12-29): the tasks are too easy

24 runs with Opus 5.6 at medium effort, 3 tasks × 4 conditions × 2:

| Condition | Score | Builds per run | Output tokens | Cost per run | Time |
|---|---|---|---|---|---|
| A parts, all tools | 100 % | 1.0 | 1,375 | $0.070 | 18 s |
| B parts, pictures only | 100 % | 1.0 | 1,119 | $0.051 | 14 s |
| C code, all tools | 100 % | 1.0 | 1,251 | $0.062 | 17 s |
| D code, pictures only | 100 % | 1.0 | 1,161 | $0.050 | 16 s |

- **Every run met every target with its first build,** also the hard task (a combination spanner).
- **The scores are real.** All 16 models of the shaft and the spanner were compared with plain formulas at 600,000 points each, without the mesher or
  the judge: no differences.
- **Cause:** the tasks state every size and position. Then modeling is arithmetic, which the model does without help. Nothing has to be found out by
  looking at the result, so tools have nothing to add. The 18 main tasks are written in the same way.
- **What it shows already:** for small shapes that are specified completely, neither the language nor the tools bring this model any gain. Three tasks are
  too few to say more.
- **What it doesn't show:** whether they help with large models, with requirements that depend on each other (clearances, thickness, a
  shape that has to look right), or with changes to a model that someone else wrote.
- **The rule above asks for a smaller model at this point.** That would measure whether a weaker model can do the arithmetic, which isn't the
  question. The owner decides between that and harder tasks.

### Checks before the pilot

- **Judge:** 221 of 221 test shapes and 68 of 68 known values. 170 of the shapes were faulty on purpose, and every target failed at least once.
- **Solutions by hand:** 42 of 42 meet all targets. An untouched given shape scores 0.
- **Given shapes:** both languages agree with the task author's version at 400,000 points each.
- **Found and corrected:** parts that touch exactly left slits in the mesh; preview meshes could be open in narrow wedges; a turned cylinder failed in the
  language; the grading script gave points for doing nothing.
- **One more run** was made to try out the setup. It isn't counted.
- **For the language's design:** without loops and arcs, a bent pipe with bolt holes takes 2,600 characters, against 1,000 in code.

## Preparation of the second set

- **Tasks:** 22, frozen (sha256 `10e3b9f6…`, after the correction of d05 below). 252 targets.
- **Classes of targets,** marked before any run: 176 are printed by a tool, 29 can be seen in a picture, 47 are neither. The limit of 2 per task was meant for
  amounts, balance and stability. With other measurements that no tool prints, m07 has 6, and q3 and q6 have 4 each.
- **Given models:** 11, in both languages, from one neutral description without the requests. No differences at 800,000 points each beyond 0.2 % of the size.
- **Judge:** every target was missed by at least one of 179 faulty shapes. The author's solutions meet 249 of 252. Two misses were flaws of the mesher (corrected);
  in d05 the author's own solution breaks a rule of its prompt.
- **Corrections to the judge** before any run: tiny leftovers of the mesher don't count, and five measurements that could fail an honest solution were changed. The
  prompts are unchanged. If the measured start differs from the one stated in a task (5 tasks), the measured one counts.
- **Corrections to the language,** found while writing the given models: a plate wider than its flat face sank in, a copy lost its cuts, a mirror image lost
  its blends, straight up needed a heading, and points with a shared unit refused names. All 41 earlier models keep their values.
- **Two more, found while solving the tasks:** in a mirrored limb of several parts the blends between those parts were lost, and a part with a blend couldn't be
  copied to a free place. Both are corrected; none of the 85 models written so far changes.
- **All 22 tasks can be solved:** two agents that aren't the author met every target in both languages.
- **Limits of the build server:** at first, correct models of m05, d05, d06 and q4 needed more than 3 GB. The mesher now works in batches (same triangles), and all four
  build in both languages with under 2 GB. Comparing a build with the one before took up to 5 minutes and now takes under 30 s.
- **Too little memory on the machine** no longer counts against a run: the server waits and repeats the call, and the judge gives no score.
- **Two sentences of d05's prompt** were corrected, because they contradicted a later request.

### Check of difficulty: the tasks are too easy

- **Setup:** agents that saw only pictures, one shape per task, half of the tasks in each language.
- **Result for all 22 tasks:** 245 of 252 targets met, 15 tasks without a miss, never more than one miss in a task. They used 1 or 2 of 3
  builds for a new shape and 3 of 6 for a change.
- **By the rule above no task stays.** 4 of the 7 misses are total volumes that are 3 to 7 % off (q1: 0.03 % over the limit).
- **Difference from the real runs:** these agents could calculate with small scripts, and their effort wasn't set to medium.
- **The owner's decision (2026-12-30):** "yes" to running the second pilot with these tasks anyway.

## Pressure test of draft 3

A fresh agent built trees with 20 and 45 limbs in both languages and solved two tasks of the new kind. All findings were accepted.

| Finding | Change |
|---|---|
| Large blended models built 2 to 3 times slower in the parts language than in code, and would have hit the limit of 150 s | The evaluator skips parts in regions they can't reach, and both languages use blocks and threads. 45 limbs: from 218 s to 42 s. Same values as before to within 6e-17 m on 32 models. Limit 600 s |
| Every build sends the whole text again, so 45 parts would use up the token limit | 200,000 tokens |
| Thin walls on a large object can't be built or judged | Finest feature at least 1/60 of the longest side, and each solution is built and judged before the freeze |
| A strong model may still reach 100 % by the second build | Check of difficulty with three builds and pictures only; 6 pilot tasks instead of 3; the pilot has to show differences |
| Center of mass, stability and amount held are printed by no tool, so they only add noise | At most 2 such targets per task, and all targets marked by class |
| Thickness near edges, gaps at joints and volumes on coarse grids mislead | Definitions above |
| One pool of 18 builds can be used up in the first step | 6 per request, unused ones kept |
| The way a given model is written can favor one language | One neutral description, same names and comments, few regular repeats |
| Statistics with 16 × 3 runs | Fine: a true difference of 20 points passes in 70–84 % of cases, 10 points in 16–20 % |

## Pressure test of draft 1

Done on 2026-12-29 by an agent that hadn't seen the discussion. It made two small runs of `claude -p`, tried to break the syntax check, and
simulated the statistics. All nine findings were accepted.

| Finding | Change |
|---|---|
| 1. Allowed code could still read and write files and call Windows (shown by running it) | Code is interpreted, never run as Python |
| 2. Error messages could carry measured values to the conditions without tools | Fixed error texts |
| 3. Tasks, targets and tools had one author with one idea. The fading blend was missing from the code library | Tasks by a fresh agent, frozen before the tools; targets marked by whether a tool prints them; the blend is in both |
| 4. Change tasks gave points for doing nothing | The score counts from the start |
| 5. The rule had cases without an outcome, and contradictions | Two tables that cover all cases. Tokens don't decide |
| 6. 12 × 5 runs give wide intervals, and resampling counted noise twice | 18 × 3, and a paired t interval |
| 7. A pilot of 8 is too small | 24, with limits at both ends |
| 8. The mesher could lose thin parts in code only | Every cell is sampled for both |
| 9. Agents could see folder names, and token counts were unreliable | Random names, counts from `message_delta` |

- **One correction:** the reviewer took the language to have no mirror, from the design's sketch. The prototype has one.
- **Different from the proposal:** 18 tasks instead of 20, so that the pilot fits into the 240 runs the owner approved.
- **Checked and found sound:** the agents can be cut off from settings, memory and `CLAUDE.md`, and a tool can return a picture that the model
  describes correctly.
