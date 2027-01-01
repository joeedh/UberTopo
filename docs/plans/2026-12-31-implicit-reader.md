# Reader for implicit surfaces: from a program's text to a graph

Status: **done** (2026-12-31), see the [results](#results-2026-12-31). A [fresh agent](#review-by-a-fresh-agent-2026-12-31) made 18 findings, and all of them are worked in.

- Design: [implicit-surfaces.md](../design/implicit-surfaces.md), "The language" and "From program to graph". This is the open part of its stage 2.
- It feeds the [evaluator](2026-12-30-implicit-evaluator.md) and the [mesher](2026-12-30-implicit-mesher.md), which are built.

## Goal

- **A model can be written as text.** `read_model()` takes a program such as

  ```
  T = 8
  def sdf(p):
      base = part(box(move(p, (0, 0, T/2)), 80, 40, T), 'base', 'steel')
      return cut(base, cylinder(p, 4, 200))
  ```

  and gives the `Formula` that the evaluator and the mesher take, and the names and materials of the parts.
- **An error tells the writer what to change:** the line, the reason, and the valid choices.
- **Any text is safe to read.** Nothing outside the language can be called. Time, memory and stack of the reader are limited. Meshing the graph has limits of its own (`MeshOptions`), and a large graph can still
  take long there.

## Not included

- `measure`, reports, pictures and other analysis tools.
- A command, a graph op or a command line program that takes a text. The tests call the function. The design wants the graph op next. It gets a plan of its own, because it has to settle
  where the box, the cell and the ids come from.
- A trial with language models. The four additions below stay marked as untested with them.
- Programs that calculate with their own arrays of points, see [Known difference](#the-one-program-that-doesnt-run-as-written).

## What it is built on

- **The prototype defines the language:** [codelang.py](2026-12-29-implicit-experiment-data/prototype/codelang.py),
  [shapes.py](2026-12-29-implicit-experiment-data/prototype/shapes.py) and the [manual](2026-12-29-implicit-experiment-data/manual-code.md) that the agents got.
- **It uses Python's own parser and NumPy,** so what an expression means is defined by those two. The reader has to do the same without them.
- **24 programs by agents** are saved. They use functions with default and keyword arguments, `for`, `if`, list comprehensions, slices, tuples as targets, `**`,
  comparisons and `np.stack`. None uses `@`, `&`, `|`, `+=`, a generator or a conditional expression, so other tests must cover those.

## Files

New target `ubertopo_implicit_lang` in `source/ubertopo/implicit/lang/`. It links `ubertopo_implicit`, `detmath` and `util` only (DEC-027).

| File | Contents |
|---|---|
| `read.h`, `read.cc` | The public functions |
| `tokens.h/.cc` | Text to tokens, with indentation |
| `syntax.h`, `parse.cc` | The syntax tree and the parser |
| `value.h/.cc` | Values of the language, and the memory that owns them |
| `run.h/.cc` | Statements, names, calls, limits |
| `calculate.cc` | Operators and shapes of arrays |
| `np.cc` | The functions of `np` and the built-in ones |
| `library.cc` | Shapes, positions, joints, `part`, `curve`, `revolve`, `around` |
| `builder.h/.cc` | Nodes of the graph: sharing, folding, lines |

```cpp
struct ReadOptions {
  /** The solid grows by this, so that parts that touch are joined. Cutters grow by twice as much, so that a flush cut
   * leaves no film. In the model's units. A millionth of a cell is right. */
  double overlap = 0;
};
struct ReadFault {
  int line = 0, column = 0;  /* from 1. 0: about the whole text */
  string text;               /* one or two sentences */
};
struct ModelText {
  Formula formula;
  Vector<PartText> parts;    /* name and material, by the number in the marks */
  Vector<int32_t> lines;     /* for each node, the line that made it first */
};
bool read_model(std::string_view text, const ReadOptions &options, ModelText &out, ReadFault &fault);

/** The line whose calculation made the result not finite at a point, or 0. For the mesher's fault `not_a_number`. */
int line_of_bad_value(const Model &model, const ModelText &text, const double (&at)[3]);
```

## Step 1: three new operations in the evaluator

The manual promises functions that the evaluator can't calculate from p. Most can be rewritten with what is there. Three can't, or only with poor intervals:

| Operation | Value | Interval |
|---|---|---|
| `floor(a)` | `std::floor` | the floors of both ends |
| `log(a)` | `detmath::log` | from both ends, widened by the function's error. Everything if a.lo ≤ 0 |
| `pow(a)`, with a constant exponent e > 0 | 0 if a = 0, not a number if a < 0, otherwise `exp(e * log(a))` | from both ends. Everything if a.lo < 0 |

- **Why `pow` and not `exp(e * log(a))` as nodes:** at a = 0 the logarithm is infinite. In a superellipsoid, `(abs(x/a)**2.5 + ...)`, that happens in the planes x = 0, y = 0 and z = 0. No block that
  touches one of them could then be skipped.
- **Error of `pow`:** e·log(a) stays below 746 in size, and its error is below 7 units in the last place. So the result is wrong by less than 6e-13 of its size. A bound and a value can be wrong in
  opposite directions, so the interval is widened by 4e-12 of its size and by `kLeastError`, which tiny results need.
- **The exponent is the node's number,** like the part's number of `mark`. The check wants it finite and above 0.
- **Owners:** the three are "other calculations", so the first operand's owner counts. That needs no new code.
- **Tests:** the existing tests with random formulas (`test_implicit_eval`, `test_implicit_random`) also generate the three operations. That changes the formula of every seed, so the share of refused
  models that `test_implicit_random` allows is measured again.

**Rewritten, without a new operation:**

| In the program | In the graph |
|---|---|
| `ceil(a)` | −floor(−a) |
| `sign(a)` | where(0 < a, 1, where(a < 0, −1, 0)) |
| `tan(a)` | sin(a) / cos(a) |
| `arcsin(a)`, `arccos(a)` | atan2(a, s) and atan2(s, a), with s = sqrt((1 − a)(1 + a)) |
| `a ** n`, n whole, up to 1000 | Products. Even powers are squares, x⁶ = (x³)², which keeps their intervals above 0 |
| `a ** 0.5` | `sqrt` |
| `a ** -e` | 1 / a ** e |
| `a % q`, q < 0 | −((−a) % −q) |
| `a // b` | floor(a / b). Two known numbers follow Python instead, where `1.0 // 0.1` is 9 |
| `a == b`, `a != b` | (a ≤ b) and (b ≤ a); (a < b) or (b < a) |
| `~c` | c < 0.5, since a condition is 1 or 0 |
| A number for each point where a condition is needed | It counts as true if it isn't 0, as in NumPy |
| lengths of vectors with more than 3 coordinates | sqrt of the sum of squares |

**Refused, with a hint:** `%` by something that depends on p, and an exponent that depends on p.

## Step 2: tokens and parser

- **Written by hand, by recursive descent.** Precedence is Python's.
- **Tokens:** Python's rules for indentation, with an error for a mix of tabs and spaces that isn't clear. Open brackets and `\` continue a line. Whole numbers, decimal numbers, `1e-3`, `1_000`, texts in
  `'`, `"` and triple quotes, comments, `;`. LF and CRLF. Outside comments and texts, only ASCII.
- **Statements:** `def` with plain arguments and defaults (annotations are skipped), `return`, assignment to names and nested tuples of names, `a = b = 0`, `+=` and the like on a name, `if`/`elif`/`else`, `for`,
  `pass`, an expression, docstrings, `import numpy as np` (ignored). A suite may stand on the same line.
- **Expressions:** numbers, texts, `True`, `False`, `None`, names, operators, chained comparisons, `is None`, `is not None`, `and`/`or`/`not`, `a if c else b`, tuples, lists, comprehensions with several `for` and `if`,
  generators as the only argument, indices and slices, calls with `*list` and keywords, `np.name`, `np.linalg.norm`, `list.append`.
- **Everything else is refused by name:** ``line 7: `while` isn't available. Use `for i in range(n)`.``
- **Chains are flat.** `a + b + c + ...` and `elif` make one node with a list, so a sum of 3000 terms needs no deep recursion.
- **Nesting is limited** to 100 levels in the text. Chains such as `a[0][0]`, `- - x` and `2**2**2` count as well.

## Step 3: running the program

**The program is run once, with p unknown.** Everything that doesn't depend on p is calculated at once. Everything else makes nodes.

**Values:**

- None, truth values, whole numbers, decimal numbers, texts, functions, tuples, lists.
  - Whole numbers go up to 10¹⁵. Each result is calculated as a decimal number first, and stays one if it is larger. So nothing overflows.
- **Arrays of numbers** with 1 or 2 dimensions.
- **Values for each point:** NumPy's (n,), or (n, k) with k from 1 to 64. They hold one or k nodes and know whether they are conditions. n itself is unknown.

**Rules for values for each point:**

| Combination | Result |
|---|---|
| (n,) with a number or (n,) | (n,) |
| (n, k) with a number, k numbers, (n, 1) or (n, k) | (n, k) |
| (n, 1) with k numbers | (n, k) |
| k numbers as an array (1, k), such as `cx[None, :]` | The same as k numbers |
| (n,) with (n, k), or with several numbers | Error, with the hint `[:, None]`. NumPy refuses it too, except where sizes happen to agree |
| `p[:, i]`, `p[:, a:b]`, `p[:, [0, 2]]`, `x[:, None]` | As in NumPy |
| `p @ matrix`, `p @ vector`, `np.dot`, `np.cross` with 3 coordinates | As in NumPy |
| `sum min max mean norm` with `axis=1` or `-1` of (n, k) | (n,) |
| `sum min max mean` with `axis=0` of a list of values for each point | The same as combining them one after another |
| The same without an axis | Error: it would mix the points |
| `np.stack` of (n,) and numbers with `axis=1` or `-1` | (n, k) |
| `np.stack` with `axis=0`, or `np.array([x, y, z])`, of values for each point | A list of them, so `np.min(..., axis=0)` of it works. Calculating with it is an error with the hint `axis=1` |
| `np.array(p)` | p |
| A condition in a calculation, such as `d*(z > 0)` | It counts as 1 or 0 |
| The operators `*` and `&` between two conditions; `+` and `\|` | "and"; "or" |
| Conditions in `sum`, `mean` and `np.stack` | They become numbers first, so `np.sum([x > 0, y > 0], axis=0)` counts to 2 |
| Three dimensions, such as `p[:, None, :] - P[None, :, :]` | Error with the hint to combine the points of P in a loop |
| `len(p)`, `p.shape` | Error: the number of points isn't known |
| `if`, `and`, `or`, `not`, `min()`, `max()`, `range()`, an index or a shape's size | Error with the hint `np.where`, `&`, `~` or `np.minimum`, or that it can't depend on p |

**Names and functions:**

- A name is looked up in the function, then in the functions around it, then in the program, then in the library. The prototype skipped the functions around it. Python doesn't, so writers expect them.
- A name of the library can be used for a value, also as in `box = box(p, 1, 1, 1)` inside a function. Python refuses that one, but the prototype allows it.
- Lists are shared as in Python: two names can have the same list, and `b += [2]` changes it for both. All lists, arrays and scopes belong to one block of memory that is freed at the end, so a list that contains itself does no harm.

**Known numbers:**

- `detmath` calculates sine, cosine, exponential, logarithm and angles, for the same bits everywhere. They can differ from NumPy's in the last places.
- **A result that isn't finite is an error in its line,** such as a division by zero. In the prototype NumPy went on with infinity.

**Limits:**

| What | Limit |
|---|---|
| Text | 40,000 bytes |
| Steps | 1,000,000. A step is an expression, a pass of a loop, or an element that a function reads or writes |
| A list, a range or an array | 5,000 elements |
| Calls inside calls | 40 |
| Nesting of expressions and blocks over all calls | 200, so that the stack of a thread with 512 KB is enough also with address sanitizer. This is measured |
| Nodes, and numbers of nodes | 20,000 and 100,000. The 24 programs have at most 533 nodes |

- **The limit on nodes also limits the evaluator's memory.** It needs up to 4 KB for each node in each thread, but only for values that are needed at the same time. So the worst text costs about 80 MB for a thread.

## Step 4: making nodes

- **Equal nodes are shared,** found by a hash of operation, arguments and numbers. The evaluator needs that too: it sees a square only if both factors are the same node.
- **Constants are folded** with the functions that the evaluator uses, so folding doesn't change a value. The owner rules need this: they see a minus sign only in a constant node.
- **Simplified:** a + 0, a − 0, a · 1, a / 1, −(−a), min(a, a), max(a, a), where(c, a, a), a · 0 = 0.
  - Two of these can change a value: a · 0 where a isn't finite, and a + 0 for the sign of a zero. The first removes a fault that nobody wants. The second only matters to `arctan2`: at y = 0 it can
    exchange 0, π and −π.
- **Known conditions are always removed,** in `where`, `&`, `|`, `~` and comparisons, since the evaluator's check accepts only comparisons there.
- **Not simplified:** a / c stays a division. The Python tracer made it a · (1/c), which changes the last bit.
- **Nodes that the result doesn't need are removed** at the end.
- **Library shapes are single nodes.** `move`, `turn` and `mirror` change the three coordinate nodes.
- **`cut(d, tool)`** is max(d, 2·overlap − tool), and `smooth_cut` is −smooth_union(−d, tool − 2·overlap, k), as in the prototype.
- **The root is `sdf(p)` − overlap.** The comment in `shapes.py` describes that too: the solid grows by the overlap. Otherwise the value on the shared plane of two parts can be 0, which counts as outside.
- **`union`, `intersect`, `smooth_union` and the like also take a known number,** as in `smooth_union(1e9, d, k)`.
- **Checks when a shape is made,** with the line: no negative size, positive half axes, as many radii as points, at least 2 points for a sweep, at least 3 different ones for an outline.
  A vertex that repeats the one before it is dropped, because joining two curves often gives one. So is a last vertex that repeats the first. "Repeats" means what the evaluator's check refuses.
- **The result of `sdf`** must be (n,), a distance and not a condition, and depend on p.

## Step 5: additions to the library

All four are in the design. They have no test with language models yet.

- **`part(d, name, material, i=None)`** marks d. Each pair of name and i gets a number in order of appearance, and i makes the name `limb[3]`. The same pair with another material is an error.
  - Names and materials have 1 to 60 letters, digits, `_`, `-` and `.`, and begin with a letter.
  - Apart from docstrings, texts are used only here and as an axis. They can come from a list, as in `for name, r in [('a', 1), ('b', 2)]`.
- **`curve(points, n)`** gives a list with n pieces between neighboring points, on a uniform Catmull-Rom spline. It begins at the first point and ends at the last. Beyond the ends, the end point is repeated,
  as in two of the three helpers that the agents wrote (the third mirrored it).
  - Points have 2 to 4 coordinates. Each result is an array.
  - **Plain numbers work too,** so radii can be smoothed along with the points of a sweep. They are kept between their two neighboring input values. Otherwise the radii 14, 7, 0.4, 0 would dip to −0.22, and
    `sweep` refuses negative ones.
- **`revolve(p, outline)`** turns an outline [(r, z), ...] with r ≥ 0 around the z axis.
  - It is an `extrude` node at the point (hypot(x, y), z), in the middle of a height that is 4 times the outline's largest coordinate w. So the two end faces never decide the value.
  - **An r between −1e-9 w and 1e-9 w counts as 0.** A half circle calculated with sines ends at 6e-16, and would otherwise get a hole of no width along the axis.
  - An edge on the axis would give a surface inside the solid. So it is replaced by a detour to negative r: (0, a), (−w, a), (−w, b), (0, b). The distances at r ≥ 0 are then right.
  - Several edges in a row on the axis are joined into one before that. Otherwise a slit would stay between their detours.
- **`around(p, count)`** gives the points for a shape that is repeated count times around the z axis, with one copy in the direction +x.
  With s = 2π / count, b = mod(atan2(y, x) + s/2, s) − s/2 and r = hypot(x, y), the point is (r cos b, r sin b, z). The manual says that a copy mustn't reach
  into its neighbor's sector.

## Step 6: errors

- **Form:** ``unknown name `lim`. Did you mean `limb`?`` with the line and column apart from the text. An error in a function also names the lines of the calls that led there, up to 3.
- **It says what was found,** for example "`sweep` got 5 points and 4 radii", "`box` needs `sz`", "`np.round` isn't available. np has: ...".
- **Suggestions** come from the edit distance to names that are valid there. None is made if more than a third of the letters differ.
- **Common things that are missing get their own hint:** f-strings (the fourth argument of `part`), `import math` (`np`), `round()`, `x.min()`, `.T`, `lambda`, `while`, `np.zeros`.
  `sum()` of a list and a bare `pi` work.
- **`line_of_bad_value`** evaluates all nodes at the point and walks back from the root. At a `where` it follows only the branch that was chosen. At any other node it follows an argument that isn't finite.
  It stops at a node whose arguments are all finite. Taking simply the first bad node would blame correct lines such as `np.where(r < 3, np.sqrt(9 - r**2), 0)`.

## Step 7: manual

- `docs/implicit-language.md`: the agents' manual, brought up to date with the additions and the differences below. It is written for a language model as its reader, so it states only what a writer needs.
- It recommends `np.arctan2(np.hypot(x, y), z)` over `np.arccos(z/r)`. In a test, the second one kept 60 % more blocks, because its interval is unknown wherever z/r might exceed 1.
- The design says that `detmath` gets a tangent and a power. They end up elsewhere, so that sentence is corrected.

## Rules settled while making the test data

Real Python, NumPy, the prototype and this plan differ in more places than the review found. The
[README of the test data](2026-12-31-implicit-reader-data/README.md) lists them. These rules win over the text above:

- **`x += 1`** on numbers and arrays gives only that name a new value, as in the prototype. NumPy would change `p` itself after `x = p[:, 0]`. On lists it changes the shared list.
- **`&` and `|`** need conditions on both sides. With a number, NumPy works on its bits, which nobody means.
- **`+` and `*` are "or" and "and"** only if a condition depends on p or comes from an array. Known single truth values add up, as in Python.
- **All functions turn conditions into 1 and 0 first.** Only comparisons, `& | ~`, and `+ *` of two conditions give conditions.
- **A chain of comparisons** on known values stops at the first false one.
- **Arrays hold decimal numbers.** A decimal number that is whole works as an index, in a slice and in `range()`.
- **Refused:** `for ... else`, a fractional power of a negative number, an argument that is given twice.
- **Whole numbers are exact up to 2^63 − 1** and decimal above that, which Python doesn't have. `%` and `//` refuse a left side above 2^53 that isn't exact.
- **`x // q` on p** can differ from NumPy where x is a multiple of q. This is accepted.

## Differences from the prototype

- **More works:** functions inside functions see the names around them, loops go over arrays of numbers, `2**3` is a whole number, `+=` on a list follows Python, `is None`, `sum()`, and the additions.
- **Less works:** results that aren't finite, `sum` over all points, negative sizes, more radii than points, a result that doesn't depend on p, arrays with three dimensions, `len(p)`,
  and arrays of points.

### The one program that doesn't run as written

- **Model q1D** calculates the volume of a stump on its own grid of 500,000 points and chooses the flare of the trunk from it. The design leaves such programs out.
- **It is tested with the flare as a number,** `FLARE = 13.207100591715976`, in place of the 41 lines that calculate it, as in the speed test. The other 23 programs are tested as they were written.
- **The error for the original has to be helpful:** it names the line and says that arrays have at most 5,000 elements.

## Tests

| Test | What it checks |
|---|---|
| The 24 programs | At 100 points each, half of them near the surface, the values are those of the prototype to 1e-9 of the model's size. The references come from the prototype itself, not from the tracer that made the graphs of the evaluator's tests |
| Python's rules | About 300 expressions and short programs whose results real Python and NumPy have calculated: precedence, slices, `//` and `%` of negative numbers, chained comparisons, scopes, defaults, shared lists |
| Every function and operator on p | One small program each, compared with the prototype at 50 points, among them those with new operations and rewritten ones, sums of conditions, and known conditions mixed with others |
| Random programs | Made by a Python script with loops, functions and nested calculations, and calculated by the prototype. They avoid what differs on purpose (see below). 2,000 are compared in one large run, and 60 are kept in the repo |
| Errors | About 80 wrong programs with the exact text, line and column expected |
| Damaged texts | The 24 programs cut off at each byte, and with characters, words and lines removed, doubled and swapped. Each gives a fault with a line in the text, or with line 0 if there is no `sdf`, or a formula that passes the check. It runs with address sanitizer |
| Limits | One program for each limit, at it and just above it, on a thread with a stack of 512 KB. Each ends within 1 s in a release build |
| Same bits | A pinned hash of the 24 graphs, equal with all compilers |
| Additions | `revolve` against a dense sample of the turned outline, also with one and several edges on the axis, cones, rings, and a ball from sines and cosines. `curve` passes through its points, and radii stay between their neighbors. `around` against separate copies: the same sign everywhere, and the same value for a shape that is symmetric in its sector. Names, materials and numbers of parts |
| From text to body | A program with three parts, one of them in a loop, through `make_implicit_body()`: closed, with the right names and materials on the faces. And a program with a guarded root in one line and a logarithm of a negative number in a later one, whose fault leads to the later line |

- **Planted errors:** before the work counts as done, single rules are broken on purpose (precedence of `-x**2`, sharing, the sign in `cut`, a slice's end) and at least one test has to fail for each.
- **Scripts that make the references** are kept beside the plan, in `docs/plans/2026-12-31-implicit-reader-data/`.
- **CI tier:** the damaged texts get the label `long` if they take over 10 s, with a sample in the push tier.

## Done when

1. All tests above pass, and the full CI passes.
2. Each of the 24 programs is read in at most 20 ms in a release build.
3. The graphs don't make meshing slower: over the 12 models of the benchmark, the time from formula to body is at most 10 % above that with the exported graphs, as the median of 5 alternating runs. The number of
   nodes is reported as well.
4. The design, the index and the manual say what is built.

## Order of work

| Commit | Contents |
|---|---|
| 1 | Step 1 with its tests |
| 2 | Steps 2 to 4 with the 24 programs, Python's rules, functions on p, random programs |
| 3 | Step 5 with its tests |
| 4 | Step 6, damaged texts, limits, text to body |
| 5 | Step 7 and the docs |

- **Base:** `master`, which has the mesher since PR #99.

## Results, 2026-12-31

| What | Result | Limit |
|---|---|---|
| Largest difference to real Python, 24 programs | 2.1e-16 of the model's size | 1e-9 |
| The same for 60 random programs, and for 2,000 | 7.8e-16 and 1.6e-14 | 1e-11 |
| Slowest of the 24 programs to read | 2.2 ms | 20 ms |
| Slowest program at a limit | 72 ms | 1 s |
| From formula to body, 12 models, against the exported graphs | 2.9 % slower (single models from −3 to +6 %) | 10 % |
| The mesh before rounding, the same comparison | 0.2 % slower | |
| Nodes, against the exported graphs | From 18 fewer to 12 more, of 138 to 535 | |
| Damaged texts, all of them | 319,584 without a crash, in 140 s | |
| Turned outlines, 334 of them, against dense samples | 3.4e-11 of their size | |

- **The meshes are the same** except for one of the 12 models, which gets 4 more vertices of 102,286. There rounding decides on which side of the surface a corner lies.

**Settled while building steps 5 and 6:**

- **`part` refuses a known number as its distance.** A part that the result doesn't use keeps its number and its name in the list.
- **`revolve` refuses an r below −1e-9 w** and an outline that lies completely on the axis.
- **Points of `curve` aren't kept between their neighbors,** only plain numbers are. An outline can therefore swing to a negative r. The manual shows how to smooth r and z as two lists.
- **`line_of_bad_value` names the first line** if several have the same calculation, since equal nodes are shared.
- **`np.minimum` and `np.maximum` hide a value that isn't a number** if it is their first operand, as the evaluator does. NumPy never hides it.
  - So everything that is made from them hides it too: `np.min`, `np.max`, `np.clip`, `%`, `np.sign`, `fade`, and all joints.
  - `box`, `cylinder`, `ellipsoid`, `extrude` and `revolve` hide it if a coordinate isn't a number. `sphere`, `cone` and `np.interp` don't.
- **A wrong result of `sdf`** is reported at its `return`.

**Added after the [trial](2026-12-31-implicit-language-trial.md):**

- **`smooth_intersect(a, b, k)`** is −smooth_union(−a, −b, k).
- **`np.interp(x, xp, fp)`** takes known numbers for `xp` and `fp`. `left`, `right` and `period` aren't available.
  - **In the graph** it is a tree of comparisons that halves the lines, so the evaluator drops all lines but one in a small box. Each line costs about 8 nodes.
  - **`xp` has to rise from number to number.** NumPy doesn't check that, and gives meaningless values otherwise. Two equal numbers, which make a jump in NumPy, are refused too.
- **Programs that define a function with one of these names** keep their meaning.

### Review of the finished code

A fresh agent wrote 38 programs, compared about 8,400 random and changed ones with NumPy, and read about 550,000 damaged ones with the address sanitizer. It found six faults:

| Fault | Now |
|---|---|
| `return [f(x) for x in l]` gave the last f(x) instead of the list, without an error | `return` calculates into a value of its own |
| `p[:, :1] + []` read from a null pointer | Results without columns are an error, in the function that makes all values of p |
| A named argument with a name of 19,850 letters took 15 s in a loop | Names are compared by their number |
| Whole numbers above 10^15 lost digits, so the usual generator of random numbers gave other values | Exact up to 2^63 − 1 |
| `np.maximum` can hide a value that isn't a number, and the model is wrong without an error | **Stays:** NumPy's rule would need a change of the evaluator's inner loop. The manual says it |
| The manual left out two limits | Added |

## Review by a fresh agent, 2026-12-31

The agent wrote a model of the plan's rules in Python and tested it. **The approach holds:** all 24 programs run (q1D with its number) and agree with the prototype to 4e-16 of the model's size at 6,300 points each. The rewrites
agree with NumPy to about 1e-15, and no value lay outside its interval. All 18 findings are adopted.

| # | Finding | Change |
|---|---|---|
| 1 | `revolve` of a half circle from sines had a hole along the axis, since r ended at 6e-16 | r near 0 counts as 0 |
| 2 | `revolve` left a slit if the edge on the axis had a vertex in it | Such edges are joined first |
| 3 | `line_of_bad_value` blamed guarded roots | It walks back from the root |
| 4 | Sums of conditions gave 1 instead of their count | Only the operator `+` is "or" |
| 5 | The overlap reached only the cutters | The root is moved by it as well |
| 6 | `curve` had no rule for its ends, and smoothed radii became negative | Both are settled |
| 7 | The limits allowed 400 MB for each thread of the evaluator | 20,000 nodes and 100,000 numbers |
| 8 | The error bound of `pow` was slightly too small | Widened by 4e-12 |
| 9 | Known conditions under `&` would be refused by the evaluator's check, and `!=` was missing | They are removed, `!=` is added |
| 10 | The test of `around` would have failed for correct code | It compares signs, and values only for symmetric shapes |
| 11 | Damaged texts without `sdf` have no line | Line 0 is allowed there |
| 12 | The prototype differs from Python in a few places | Random programs avoid them |
| 13 | Some NumPy forms that work in the prototype were refused | The simple ones work, the others have a hint |
| 14 | Forms that writers are likely to use had no answer | `is None`, docstrings, `sum()` and `pi` work, the others have a hint |
| 15 | `arccos(z/r)` gives poor intervals | The manual recommends `arctan2` |
| 16 | An outline that repeats its first point at the end would be refused | The vertex is dropped |
| 17 | 10 % of time is hard to measure | Median of alternating runs, and the number of nodes |
| 18 | Smaller points: signs of zero, `//` of known numbers, overflow of whole numbers, nesting, seeds of random tests | Worked into the steps |

**Not checked by the review:** the stack of 512 KB, 20 ms for a program and 1 s at the limits. They need the C++ code.
