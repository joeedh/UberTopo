# Outcome: named parts and analysis tools for LLMs that model with implicit surfaces

Status: **stopped after the second pilot** (2026-12-30), by the rule in the [plan](2026-12-29-implicit-experiment.md). The 192 main runs were not made.

## In short

- **Opus 5.6 met 259 of 260 targets in the second pilot,** in all four conditions. There is no difference left to measure, so the main part would have cost
  roughly $160 without answering the question.
- **The language of named parts brought no measurable gain in correctness.** Its texts were longer and its results looked plainer than those written as code.
- **Numbers matter to the writer.** In three of six runs that had only pictures and code, the agent built its own measuring charts out of geometry.
- **The mesher keeps sharp edges** and handled every hard-surface task.
- **Recommendation:** don't build the language as designed. Build the mesher, a small language with formulas, functions and loops in which parts *can* be
  named, and a build that always returns pictures and a few numbers. **The owner agreed on 2026-12-30,** and the [design](../design/implicit-surfaces.md) was rewritten.

## Why it stopped

- The plan said: if the mean score of the second pilot is over 85 %, the main part doesn't start. The mean was 99.6 %.
- It also asked for at least 5 targets on which the conditions differ. There was 1.
- The owner approved the second pilot on 2026-12-30, knowing that the tasks had failed the check of difficulty and that a mean over 85 % would end the experiment.

## Second pilot

24 runs: 6 tasks × 4 conditions × 1, Opus 5.6 at medium effort. Nothing in tools, tasks or manuals changed during the runs (checked by checksums).

| Condition | Targets met | Score | Builds | Refused builds in all | Output tokens | Cost per run | Time |
|---|---|---|---|---|---|---|---|
| A parts, all tools | 65 of 65 | 100 % | 4.5 | 3 | 28,266 | $1.09 | 655 s |
| B parts, pictures only | 64 of 65 | 98.5 % | 2.7 | 1 | 25,471 | $0.81 | 387 s |
| C code, all tools | 65 of 65 | 100 % | 3.7 | 2 | 19,165 | $0.69 | 1,103 s |
| D code, pictures only | 65 of 65 | 100 % | 4.3 | 6 | 23,100 | $0.75 | 791 s |

- **The one miss:** the wood volume of the tree stump in condition B, 465 liters where 434.6 to 461.4 were asked for. The agent had calculated 449 by hand and
  said that everything was met.
- **All 24 agents said that everything was met,** and 23 were right.
- **Times aren't a fair comparison of the languages.** The prototype skips parts that are out of reach only for the parts language. The machine was also busy with other work.
- **Cost:** $20.01 for this pilot and $1.39 for the first.

By the rule's own formula, both differences are 0 points. That isn't a result of the rule, since a pilot doesn't count and six tasks are too few.

## Check of difficulty

- 22 tasks, one run each, by agents that saw only pictures but could calculate with small scripts.
- 245 of 252 targets met, 15 tasks without a miss, and never more than one miss in a task.
- So the 16 main tasks would most likely have given the same picture as the six pilot tasks.

## What the agents did

### They wanted numbers, and made them when they had none

- **Tree stump, coral and crab in condition D:** the agent replaced its model for one or more builds with a bar chart of the model's own volume, center of mass and
  gaps. It read the values off the scale of the picture and then built the real shape.
- **It is allowed by the setup,** because code can calculate with its own distance function. But it means that D wasn't "pictures only" in these runs. A
  comparison of C and D would have measured less than intended.
- **The parts language can't do this,** and the only miss was there, in a volume.
- All 6 refused builds in D came from these charts, which ran into the limits on steps and sizes.

### Which tools were used

Calls in the 12 runs that had tools:

| Section | Thickness | View | Explain a point | Clearance | Profile |
|---|---|---|---|---|---|
| 142 | 29 | 26 | 17 | 6 | 5 |

- **Sections were used most by far,** about 12 per run.
- **Agents missed three numbers** that no tool prints: center of mass, the amount of liquid that a hollow holds, and the area seen from above. They worked them out by hand.
- **A report can also cost builds.** On the tree stump, six builds in a row in condition A failed the agent's own requirement on holes, because of narrow gaps
  and tiny burrs in the mesh. The report didn't say how small they were.

### Faults of the parts language

- **No units for volume.** `require volume <= 3100 cm3` was refused with an unclear message. That caused all three refused builds in condition A, and each agent then
  dropped the requirement from its text.
- **No way to add surface detail.** The design has noise, but the prototype left it out. It also has no grooves and no repeats around an axis.
- **Longer texts:** for the three new shapes the final texts were 27 % longer than in code.

## Looks, ranked blind

The targets don't measure whether a stump looks like a stump. So two fresh agents graded the three organic tasks and the fountain from 1 to 10. All models had the same gray,
the letters were shuffled differently for each rater, and neither was told what was compared.

| Task | A parts, tools | B parts, pictures | C code, tools | D code, pictures |
|---|---|---|---|---|
| Tree stump | 4, 4 | 3, 3 | 8, 7 | 6, 6 |
| Fountain | 4, 5 | 5, 6 | 8, 8 | 7, 7 |
| Coral | 5, 4 | 3, 4 | 5, 5 | 4, 5 |
| Crab | 5, 6 | 4, 4 | 7, 8 | 6, 6 |
| **Mean** | **4.6** | **4.0** | **7.0** | **5.9** |

- **On the stump, the fountain and the crab both raters put both code versions first.** On the coral there is no clear difference.
- **Reasons they gave:** bark grooves, growth rings, fluted bowls and roots that flow out of the trunk, against smooth cylinders with parts stuck on.
- **Likely cause:** code can write a groove as a formula, such as a sine of the angle. The parts language offers nothing for it.
- **Tools may help looks a little** (A over B by 0.6, C over D by 1.1).
- **Weak evidence:** one run per cell, and both raters are the same model. The question was asked after I had seen the pictures.

## The mesher

- **It passed its own test** (see the plan): no open edges, no crossings in exact arithmetic, edges within 0.06 of a cell.
- **It also held for real models:** gearbox housing, manifold, cottage and hydrant met all targets in hand-made solutions in both languages.
- **Known limits:** sheets thinner than 0.3 of a cell get holes, and there are many triangles without the cleanup step.

## What this doesn't show

- **Weaker models.** The language or the tools may help them. That is another question.
- **Much larger models,** with hundreds of parts.
- **Later use of the parts.** Names give materials, selections and reports for each part. That is useful to UberTopo whoever writes the text, and no target
  measured it.

## Recommendation for the design

| Part of the design | Recommendation |
|---|---|
| Mesher with sharp edges | Build it. Both uses need it |
| Language | Formulas, functions and loops as in the code condition, with its library of shapes. Names and materials for parts are optional. Places on parts are library functions |
| Free formulas as parts | Were left out in the design. They are needed for surface detail. The price: the evaluator has to work out bounds for them, or sample those regions densely |
| Numbers with each build | Size, volume, center of mass, pieces, and holes with their size |
| Writer's own measurements | A `measure` line that evaluates a formula over the model and prints the value, so nobody has to draw charts |
| Sections | Build them first of all the analysis tools |
| Explain, comparison, sensitivity, fitting | Later, and only if a need shows up |

## Files

In [2026-12-29-implicit-experiment-data](2026-12-29-implicit-experiment-data/):

- `tasks-1.json`, `tasks-2.json`: both sets of tasks with prompts and targets. `target-classes-2.json`: which targets a tool prints.
- `results-pilot-1.json`, `results-pilot-2.json`: score, targets, tool use, cost and final text of each run.
- `results-difficulty-check.json`, `blind-looks-pilot-2.json`.
- `manual-code.md`, `manual-parts.md`, `manual-parts_tools.md`: what the agents were given.

- `design-named-parts.md`: the design that was tested, as it was before the rewrite.
- `prototype/`: `codelang.py`, `shapes.py` and `mesher2.py`. The plan was to throw all code away. These three files are kept because they define exactly
  what the tested language does. The rest isn't kept.
