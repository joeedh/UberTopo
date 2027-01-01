# Reference data for the reader of implicit surfaces

The scripts here write the data in `source/ubertopo/tests/data/implicit_lang/`, which the tests of the
[reader](../2026-12-31-implicit-reader.md) compare with. The values come from real Python with NumPy, and from the
[prototype](../2026-12-29-implicit-experiment-data/prototype/codelang.py) with its shapes. None comes from the text of the plan.

## Running them

They need Python 3 and NumPy (made with 3.15.1 and 2.5.5). They can be started from any folder and need no network. With
`python -B`, no `__pycache__` folder stays here.

| Command | Writes | Time |
|---|---|---|
| `python make_programs.py` | `programs/`: the 24 saved programs, with 100 values each | 80 s |
| `python make_python_rules.py` | `python_rules.txt`. With the argument `report` it lists what the prototype does differently | 1 s |
| `python make_point_rules.py` | `point_rules.txt` | 5 s |
| `python random_programs.py` | `random_programs.txt`: 60 programs | 2 s |
| `python random_programs.py 2000 7 <file>` | 2,000 others, 4 MB. The arguments are count, seed and file | 45 s |
| `python check.py` | Nothing. It reads all files back and calculates each program again with real Python and NumPy | 5 s |
| `python check.py <file>` | The same for another file of random programs | |
| `python differences.py` | Nothing. It prints what Python and the prototype give for the forms below | 1 s |

- The seeds are fixed, so each run gives the same files. Another version of NumPy, or another processor, can change the last places.
- The cases are in `python_cases.py` and `point_cases.py`. A new line there is a new case.

## Files

- Each file describes its format at the top. All are ASCII with LF. Numbers are hexadecimal floats.
- **`programs/<name>.py`** is the text that the agent wrote, byte for byte. In `q1D.py`, the 41 lines that measure the volume are replaced by
  `FLARE = 13.207100591715976`. `q1D_original.py` is the text without that change. It has no values, because the reader has to refuse it.
- **`programs/<name>.txt`** has the box, the cell, the overlap and the points. The value is `sdf(p)` of the prototype, with `EPS` set to the overlap. The
  graph's root is `sdf(p) - overlap`.
- **Git must not change the line ends.** `.gitattributes` needs `source/ubertopo/tests/data/implicit_lang/** -text`.

## Which points are used

A point is left out if one of these holds:

- The value isn't finite.
- The value jumps there, or closer than 1e-7.
- Errors of 2 units in the last place, in the coordinates or in functions such as sine, change the value by more than 2e-13.

So a difference above the tolerance of a file is an error of the reader, not of rounding.

## Where Python, the prototype and the plan differ

`differences.py` shows these and more. A form is in the data only if its row says so.

**The plan's rule gives something else than Python and NumPy:**

| Form | Python and NumPy | Plan |
|---|---|---|
| `(x > 0) & 2` | 0 everywhere, because `&` works on bits. The prototype does the same | A number that isn't 0 counts as true, "as in NumPy". That holds for `np.where`, not for `&` |
| `~True`, `~(1 < 2)` | −2, which counts as true. The prototype gives `False` | `~c` is `c < 0.5` |
| `(1 < 2) + (2 < 3)` | 2 | `+` between conditions is "or". This may only apply if one of them depends on p or is an array. `(1 < 2) + (x > 0)` is an "or" in NumPy |
| `x // 0.1` where x is a multiple of 0.1 | 9 for x = 1.0, as for known numbers | `floor(a / b)` gives 10. Of computed multiples 42 % differ, of other values none |
| `np.sin(x > 0)`, `np.hypot(x > 0, y > 0)` | Calculated with half precision, also in the prototype: 0.8413 instead of 0.84147 | The condition counts as 1 or 0. The data follows the plan (`sine_of_a_condition`, `length_of_conditions`) |
| `x % (abs(y) + 1)`, `2**x`, `abs(x)**y` | Work, also in the prototype | Refused. The list "less works" of the plan doesn't name them |
| `np.mod(1, 0)` | 0 for whole numbers | An error, since it isn't a finite result |
| `2**63`, `2**64 % 10` | Whole numbers without a limit | Exact up to 2⁶³ − 1, and decimal numbers above that. `%` and `//` refuse a left side above 2⁵³ that isn't exact |

**The plan doesn't say it, and a writer can notice it:**

| Form | What happens |
|---|---|
| `x = p[:,0]`, then `x += 1` | NumPy changes the array itself: `p` moves too. So does `b += 1` for `a` after `b = a`, with arrays of known numbers. In the prototype only the name on the left changes. The 60 random programs use `+=` this way and follow the prototype |
| `np.max([x > 0, y > 0], axis=0) + (z > 0)` | 2 in the prototype, where `np.max` makes numbers, and 1 in NumPy. The plan lists only `sum`, `mean` and `np.stack` |
| `np.maximum(x > 0, y > 0)`, `np.where(x > 0, y > 0, z > 0)`, `np.abs(x > 0)` | They stay conditions in both, so a `+` after them is an "or". The first two are in the data |
| `2 < 1 < 1/0` | Python stops at the first false comparison. The prototype calculates all, and divides by 0. The data follows Python (`short_circuit_20`, `order_chain_middle_once`) |
| `for ... else` | The prototype ignores the `else` part without a word. The reader has to run or refuse it (`open_for_else`) |
| `f(1, a=2)` where a is the first argument, `def f(a, a)` | An error in Python. The prototype takes the later value |
| `x = 1`, then `def f(): x += 1`, or a use of x before its assignment in the function | An error in Python. The prototype, and the plan's rule for names, find the x outside |
| `range(3.0)`, `range(np.ceil(2.5))`, `l[0.5:2.5]` | An error in Python. The prototype cuts the number off, also in `range(2.7)` |
| `l[a[0]]`, `range(a[0])` with `a = np.array([1, 2])` | Work in Python, because the array holds whole numbers. If arrays hold decimal numbers only, 1.0 has to be allowed there (`open_36`, `open_37`) |
| `np.array([1, 2])**-1` | An error in NumPy for whole numbers. The prototype gives 1 and 0.5 |
| `(-8)**(1/3)` | A complex number in Python and in the prototype. The reader needs an error |
| `1 and x`, `None or x` | x in Python, which never tests the last operand. The prototype refuses it (`open_known_and_or`) |
| `sum([1e16, 1, -1e16])` | 1.0, because `sum` of decimal numbers corrects its rounding since Python 3.12. A plain loop gives 0.0 |
| `min(l)`, `max(l)` | The element itself in Python, so 3 stays a whole number in `max([3, 2.5])`. The prototype gives 3.0. The data follows Python (`built_in_15`) |
| `[1, 2]*2`, `2*(1, 2)` | Python repeats the list. The prototype and its manual refuse it (`open_23`, `open_24`) |
| `np.norm` | Isn't in NumPy, but the manual of the prototype promises it. It is in the data |
| `move(p, by)` where by depends on p, `p[:, (0, 2)]` | Work in both (`open_move_by_points`, `open_columns_by_tuple`) |
| `p[:, [True, False, True]]` | NumPy selects columns 0 and 2. The prototype reads 1, 0, 1 |

## Not covered

- `part`, `curve`, `revolve` and `around`, since neither oracle has them.
- Programs that have to be refused, and the texts of the errors. `differences.py` prints which forms Python and the prototype refuse.
- Points on a jump, and the sign of a zero.
