/* implicit/lang: the texts of the reader's errors, with their places (plan 2026-12-31-implicit-reader).
 *
 * The programs have the mistakes that writers make who know Python and NumPy, but not this language. Each text has to
 * say what is wrong and, where that is possible, what to write instead. Lists of all available functions aren't compared,
 * since they change with the library.
 *
 *   test_implicit_lang_errors [--print]
 *     --print: prints all texts */

#include <cstdio>
#include <cstring>
#include <string>

#include "litestl/tests/test_harness.h"
#include "ubertopo/implicit/lang/read.h"

using litestl::test::FailureLog;
using ubertopo::implicit::ModelText;
using ubertopo::implicit::read_model;
using ubertopo::implicit::ReadFault;

test_init;

namespace {

using std::to_string;

struct Wrong {
  const char *program;
  int line, column;
  const char *text;
};

/** Compares the fault of a program with the one that is wanted. */
void check_text(FailureLog &log, const std::string &program, const Wrong &wrong, bool print)
{
  ModelText text;
  ReadFault fault;
  const bool ok = read_model(program, {}, text, fault);
  const auto show = [](int line, int column, const char *words) {
    return to_string(line) + ":" + to_string(column) + ": " + words;
  };
  const std::string got = ok ? "no error" : show(fault.line, fault.column, fault.text.c_str());
  const std::string wanted = show(wrong.line, wrong.column, wrong.text);
  if (print) {
    printf("%s\n  %s\n", wrong.program, got.c_str());
  }
  log.count_case();
  log.check(got == wanted, [&] {
    fprintf(stderr, "%s\n  wanted %s\n  got    %s", wrong.program, wanted.c_str(), got.c_str());
  });
}

/* ---- single lines in sdf(p) ---- */

/* They stand in line 5, and begin in column 5. The names x, y, z, d (a distance), parts (a list of two distances), i (a
 * whole number) and size (a tuple of 3 numbers) have values. */
const char *const kBefore = "import numpy as np\n"
                            "def sdf(p):\n"
                            "    x, y, z = p[:, 0], p[:, 1], p[:, 2]\n"
                            "    d = sphere(p, 1); parts = [d, box(p, 1, 2, 3)]; i = 3; size = (1, 2, 3)\n"
                            "    ";
const char *const kAfter = "\n    return d\n";

constexpr Wrong kLines[] = {
    /* what Python has and this language doesn't */
    {"f = lambda q: sphere(q, 1)", 5, 9,
     "`lambda` isn't available. Write a function with `def` in a line of its own."},
    {"while i > 0:", 5, 5, "`while` isn't available. Use `for i in range(n)`."},
    {"name = f'limb{i}'", 5, 12,
     "f-strings aren't available. To number parts, write the number as the fourth argument, as in "
     "`part(d, 'limb', 'steel', i)`."},
    {"name = 'limb' + str(i)", 5, 21,
     "`str` isn't available. Texts can't be made from numbers. To number parts, write the number as the fourth "
     "argument, as in `part(d, 'limb', 'steel', i)`."},
    {"name = 'limb%d' % i", 5, 21,
     "texts can't be calculated with or joined. To number parts, write the number as the fourth argument, as in "
     "`part(d, 'limb', 'steel', i)`."},
    {"name = 'limb{}'.format(i)", 5, 12,
     "`.format` isn't available. Texts can't be put together. To number parts, write the number as the fourth "
     "argument, as in `part(d, 'limb', 'steel', i)`."},
    {"sizes = {'r': 1}", 5, 13, "dicts and sets aren't available. Use a list of tuples."},
    {"print(d)", 5, 5, "`print` isn't available. Leave it out."},
    {"assert i > 0", 5, 5, "`assert` isn't available. Leave it out."},
    {"d = x if i in (1, 2) else y", 5, 16, "`in` is only available in `for`. Write `x == a or x == b`."},
    {"d = (r := np.hypot(x, y)) - 1", 5, 12, "`:=` isn't available. Assign the name in a line of its own."},
    {"d = x^2 + y^2", 5, 10, "`^` isn't available. A power is written `a**b`."},
    {"d = max(d, !i)", 5, 16, "the character `!` can't be used here. Write `not`, or `~` for a condition on p."},
    {"box_size = {1, 2}", 5, 16, "dicts and sets aren't available. Use a list of tuples."},
    {"import math", 5, 5,
     "`math` can't be imported. `np` has `sin`, `cos`, `sqrt`, `pi` and more, and is already there."},
    {"from scipy.spatial import cKDTree", 5, 5, "nothing can be imported. The shapes and `np` are already there."},

    /* writing */
    {"d = box(p, 1, 2, 3", 6, 5,
     "expected `,` or `)`, because the `(` in line 5 isn't closed yet"},
    {"d = max(1, 2))", 5, 18, "there is no opening bracket for this `)`"},
    {"d = sphere(p 1)", 5, 18, "expected `,` or `)`, but found `1`"},
    {"d = 2x", 5, 9, "`2x` is neither a number nor a name. To multiply, write `*`."},
    {"d = 2(x + 1)", 5, 9, "the number 2 isn't a function. To multiply, write `*`."},
    {"d = x(y + 1)", 5, 9, "`x` isn't a function here, but one number for each point. To multiply, write `*`."},
    {"if i = 3:", 5, 10, "expected `:`, but found `=`. To compare, write `==`."},
    {"if i == 3", 5, 14, "expected `:`, but found the end of the line"},
    {"d = x if i > 0 && i < 3 else y", 5, 20,
     "`&&` isn't available. Write `and`, and `&` for conditions on p, as in `(x > 0) & (y > 0)`."},
    {"d = x; // the first one", 5, 12, "a value can't begin with `//`. A comment begins with `#`."},
    {"points = [(0, 0) (1, 0)]", 5, 15,
     "a tuple with 2 elements isn't a function. Is a comma missing before the `(`?"},
    {"d = np.max([x, y], axis=0", 6, 5, "expected `,` or `)`, because the `(` in line 5 isn't closed yet"},
    {"d = np.max([x, y, axis=0)", 5, 27, "expected `,` or `]`, but found `=`. To compare, write `==`."},
    {"for i in range(3) d = 1", 5, 23, "expected `:`, but found `d`"},
    {"i++", 5, 8, "expected a value, but found the end of the line"},
    {"d = 'a", 5, 9, "this text has no closing quote"},
    {"d = min(d, \xe2\x88\x92x)", 5, 16,
     "the character `\xe2\x88\x92` can't be used here. Outside comments and texts, only ASCII can be used."},

    /* names */
    {"d = spere(p, 1)", 5, 9, "unknown name `spere`. Did you mean `sphere`?"},
    {"d = 2*PI*x", 5, 11, "unknown name `PI`. Did you mean `pi`?"},
    {"d = sqrt(x*x + y*y) - 1", 5, 9, "`sqrt` isn't available. Write `np.sqrt(...)`."},
    {"d = minimum(x, y)", 5, 9, "`minimum` isn't available. Write `np.minimum(...)`."},
    {"d = math.sqrt(2)*x", 5, 9, "`math` isn't available. Use `np`, which has `sin`, `cos`, `sqrt`, `pi` and more."},
    {"d = numpy.sqrt(2)*x", 5, 9, "`numpy` isn't available. It is called `np` here."},
    {"d = union(d, late)\n    late = d", 5, 18, "`late` has no value yet here"},
    {"total += x", 5, 5, "`total` has no value yet here"},
    {"d = length3", 5, 9, "unknown name `length3`"},
    {"q = translate(p, (0, 0, 1))", 5, 9, "`translate` isn't available. Write `move(p, (x, y, z))`."},
    {"q = rotate_z(p, 45)", 5, 9, "`rotate_z` isn't available. Write `turn(p, 'z', degrees)`."},
    {"d = difference(d, x)", 5, 9, "`difference` isn't available. Write `cut(d, tool)`."},
    {"d = torus(p, 2, 1)", 5, 9,
     "`torus` isn't available. Write `np.hypot(np.hypot(p[:, 0], p[:, 1]) - R, p[:, 2]) - r`."},
    {"d = smin(d, x, 0.1)", 5, 9, "`smin` isn't available. Write `smooth_union(a, b, k)`."},

    /* np */
    {"d = np.tanh(x)", 5, 9, "`np.tanh` isn't available. Write `1 - 2/(1 + np.exp(2*x))`."},
    {"d = np.arctan(y/x)", 5, 9, "`np.arctan` isn't available. Write `np.arctan2(y, x)` for the angle of `y/x`."},
    {"d = np.zeros(len(p))", 5, 9,
     "`np.zeros` isn't available. Write `[0 for i in range(n)]` for a list. If all points have the same value, it is "
     "only a number: `0`."},
    {"d = np.sphere(p, 1)", 5, 9, "`np.sphere` isn't available. Write `sphere` without `np.`."},
    {"d = np.sqr(x)", 5, 9, "`np.sqr` isn't available. Did you mean `np.sqrt`?"},
    {"d = np.linalg.inv(x)", 5, 9, "`np.linalg` only has `norm`"},
    {"d = np.linalg.norm(x, y)", 5, 9,
     "the second argument of `np.linalg.norm` can't depend on p. For the length of two coordinates, write "
     "`np.hypot(x, y)`."},
    {"r = np.linspace(0, 1, 5)", 5, 9,
     "`np.linspace` isn't available. Write `[a + (b - a)*i/(n - 1) for i in range(n)]`, or `/n` to leave out the end."},
    {"d = np.random.rand(3)", 5, 9,
     "`np.random` isn't available. Nothing is random here. For a rough surface, add sines."},
    {"d = np.minimum(x, y, z)", 5, 9,
     "`np.minimum` got 3 arguments, but has at most 2: a, b. For more values, write `np.min([a, b, c], axis=0)`."},
    {"d = np.minimum.reduce(parts)", 5, 9,
     "`.reduce` isn't available. Write `np.min([a, b, c], axis=0)`."},
    {"q = np.stack(x, y, z)", 5, 9,
     "`np.stack` got 3 arguments, but has at most 2: values, axis. Write the values as a list: `np.stack([x, y, z], "
     "axis=1)`."},
    {"d = np.linalg.norm(p, axis=1, keepdims=True)", 5, 9,
     "`np.linalg.norm` has no argument `keepdims`. It has: x, ord, axis. To make a column of the result, write "
     "`x[:, None]`."},
    {"d = np.where(x > 0)", 5, 9,
     "`np.where` needs three arguments: a condition, the value where it is true, and the value where it is false"},
    {"q = p[:, np.newaxis]", 5, 14, "`np.newaxis` isn't available. Write `None`, as in `x[:, None]`."},

    /* methods and attributes */
    {"d = x.min()", 5, 9,
     "`.min` isn't available. Each point is calculated by itself, so its values can't be combined with those of other "
     "points."},
    {"d = p.max(axis=1)", 5, 9, "`.max` isn't available. Write `np.max(p, axis=1)`."},
    {"m = size.max()", 5, 9, "`.max` isn't available. Write `np.max(size)`."},
    {"d = p.x", 5, 9, "`.x` isn't available. Write `p[:, 0]`."},
    {"d = size.y", 5, 9, "`.y` isn't available. Write `size[1]`."},
    {"x, y, z = p.T", 5, 15,
     "`.T` isn't available. The columns are `p[:, 0]`, `p[:, 1]` and so on. To turn points, use `turn`."},
    {"q = np.stack([x, y, z]).T", 5, 9,
     "`.T` isn't available. Write `np.stack([x, y, z], axis=1)`, which has the coordinates of each point side by "
     "side."},
    {"n = p.shape[0]", 5, 9,
     "`.shape` isn't available. The number of points isn't known. If all points have the same value, it is only a "
     "number, such as `0`."},
    {"d = x.sqrt()", 5, 9, "`.sqrt` isn't available. Write `np.sqrt(...)`."},
    {"d.append(x)", 5, 5, "only lists have `.append`, not one number for each point"},
    {"parts.extend([x, y])", 5, 5, "`.extend` isn't available. Write `values += [...]`."},

    /* columns and axes */
    {"d = sphere([x, y, z], 1)", 5, 9,
     "the first argument of `sphere` has to be p, or points made from it with x, y and z, not a list with 3 elements. "
     "Write `np.stack([x, y, z], axis=1)`."},
    {"d = sphere(np.array([x, y, z]), 1)", 5, 9,
     "the first argument of `sphere` has to be p, or points made from it with x, y and z, not values for each point, "
     "stacked with `axis=0`. Write `np.stack([x, y, z], axis=1)`."},
    {"d = np.abs(parts)", 5, 9,
     "a list of values for each point can't be calculated with. Calculate with each element by itself, or write "
     "`np.stack([x, y, z], axis=1)` for points."},
    {"x, y = p", 5, 12,
     "the points can't be divided into 2 values. The columns are `p[:, 0]`, `p[:, 1]` and `p[:, 2]`."},
    {"q = np.array([[1, 0], [0, 1]]) @ p", 5, 36,
     "values for each point have to be on the left side of `@`: `p @ matrix`, with the rows and columns of the matrix "
     "exchanged"},
    {"q = p @ np.array([[1, 0], [0, 1]])", 5, 11,
     "the sizes of the two sides of `@` don't fit: an array of shape (n, 3) and an array of shape (2, 2)"},
    {"d = np.linalg.norm(p) - 1", 5, 9,
     "this would combine all points, but each point is calculated by itself. Write `axis=1` to combine the columns."},
    {"d = np.linalg.norm(p, axis=0) - 1", 5, 9,
     "this would combine all points, but each point is calculated by itself. Write `axis=1` to combine the columns."},
    {"d = np.linalg.norm(p, 1) - 1", 5, 9,
     "write the axis of `np.linalg.norm` as `axis=1`. Other lengths than the usual one aren't available."},
    {"d = np.min(parts)", 5, 9,
     "this would combine all points, but each point is calculated by itself. Write `axis=0` for a list `[a, b, ...]` of "
     "values."},
    {"d = np.max(x, axis=0)", 5, 9,
     "this would combine all points, but each point is calculated by itself. There is only one number for each point "
     "here, so there is nothing to combine. For several values, write a list: `np.max([a, b], axis=0)`."},
    {"d = np.min(x, y)", 5, 9,
     "the second argument is the axis, which can't depend on p. For the smaller of two values, write `np.minimum(a, "
     "b)`."},
    {"d = p[0]", 5, 9,
     "single points can't be picked, since each point is calculated by itself. x, y and z are `p[:, 0]`, `p[:, 1]` and "
     "`p[:, 2]`."},
    {"d = p[:, 3]", 5, 9, "the index 3 is out of range: there are 3 elements, and the first has the index 0"},
    {"d = x[x > 0]", 5, 9,
     "points can't be picked by a condition, since each point needs a result. Use `np.where(condition, a, b)`."},
    {"for q in p:\n        d = 1", 5, 14,
     "the number of points isn't known, since each point is calculated by itself. The coordinates of p are `p[:, 0]`, "
     "`p[:, 1]` and `p[:, 2]`."},
    {"d = p*x", 5, 10,
     "an array of shape (n, 3) and one number for each point can't be combined. Write `x[:, None]` for the one with one "
     "number for each point, or calculate with single columns such as `p[:, 0]`."},
    {"p[:, 2] -= 1", 5, 5,
     "a part of a list or an array can't be changed. Make a new one: `np.stack([x, y, z], axis=1)` for points, "
     "`np.where(condition, a, b)` to change only some points, or `[... for ... in ...]` for a list."},
    {"d[x > 0] = 1", 5, 5,
     "a part of a list or an array can't be changed. Make a new one: `np.stack([x, y, z], axis=1)` for points, "
     "`np.where(condition, a, b)` to change only some points, or `[... for ... in ...]` for a list."},

    /* conditions */
    {"if x > 0:\n        d = 1", 5, 8,
     "this depends on p, so it isn't the same for all points. Use `np.where(condition, a, b)` instead of `if`, `&`, "
     "`|` and `~` instead of `and`, `or` and `not`, and `np.minimum` and `np.maximum` instead of `min` and `max`."},
    {"d = min(x, y)", 5, 9,
     "`min` can't compare values that depend on p. Write `np.minimum(a, b)`, or `np.min([a, b, ...], axis=0)` for "
     "several."},
    {"d = np.where(x > 0 & y > 0, x, y)", 5, 24,
     "both sides of `&` have to be comparisons, in parentheses: `(x > 0) & (y > 0)`"},
    {"d = float(x)", 5, 9,
     "`float` needs a known number, not values that depend on p. Those have decimals already."},

    /* calculations */
    {"d = x/0", 5, 10, "there is a division by zero here"},
    {"n = 1/(i - 3)", 5, 10, "there is a division by zero here"},
    {"d = 2**x", 5, 10,
     "an exponent can't depend on p. If only the exponent does, write `np.exp(x*np.log(a))` for `a**x`."},
    {"d = x**1001", 5, 10, "a whole exponent can be at most 1000 here"},
    {"n = np.sqrt(i - 4)", 5, 9, "this is the square root of a negative number, -1"},
    {"n = np.log(i - 3)", 5, 9, "this is the logarithm of 0, which isn't above 0"},
    {"q = size*2", 5, 13,
     "a list or tuple can't be calculated with. Write `np.array(...)` for a vector. To repeat a value, write "
     "`[0 for i in range(n)]`."},
    {"d = parts[2]", 5, 9, "the index 2 is out of range: there are 2 elements, and the first has the index 0"},
    {"a, b = size", 5, 12, "there are 3 values for 2 names"},
    {"d = i[0]", 5, 9, "the number 3 has no elements"},
    {"for a, b in [1, 2]:\n        d = a", 5, 9, "there is 1 value for 2 names"},
    {"for k in 3:\n        d = 1", 5, 14, "the number 3 has no elements. To count, write `range(...)`."},

    /* the library */
    {"d = box(p, size)", 5, 9,
     "`box` needs `sy`. Its arguments are: p, sx, sy, sz, round, chamfer. Write the sizes one by one, not as a list."},
    {"d = box(p, 1, 2, 3, radius=0.1)", 5, 9,
     "`box` has no argument `radius`. It has: p, sx, sy, sz, round, chamfer"},
    {"d = sphere(p, 1, center=(0, 0, 1))", 5, 9,
     "`sphere` has no argument `center`. It has: p, r. To place a shape, move the points: `move(p, (x, y, z))`."},
    {"d = sphere((0, 0, 1), 1)", 5, 9,
     "the first argument of `sphere` has to be p, or points made from it with x, y and z, not a tuple with 3 elements. "
     "Write `np.stack([x, y, z], axis=1)`."},
    {"d = cylinder(p, 1 + 0.1*z, 2)", 5, 9,
     "`r` can't depend on p here. It has to be the same for all points. Calculate such a distance yourself, as in "
     "`np.hypot(x, y) - r`."},
    {"d = sphere(p, i - 4)", 5, 9, "`r` can't be negative, but is -1"},
    {"q = move(p, 1, 2, 3)", 5, 9,
     "`move` got 4 arguments, but has at most 2: p, by. Write the vector in parentheses: `move(p, (x, y, z))`."},
    {"q = move(p, (1, 2))", 5, 9, "`by` has to be 3 numbers x, y, z, not a tuple with 2 elements"},
    {"q = turn(p, 45, 'z')", 5, 9,
     "the second argument of `turn` is the axis and the third the angle, as in `turn(p, 'z', 90)`"},
    {"q = turn(p, 'Z', 45)", 5, 9, "the axis can be 'x', 'y', 'z' or a vector, not `Z`"},
    {"q = turn(p, 'z', 90*z)", 5, 9,
     "`degrees` can't depend on p here. It has to be the same for all points. For a twist, calculate the turned "
     "coordinates with `np.cos` and `np.sin`."},
    {"d = mirror(d, 'x')", 5, 9,
     "the first argument of `mirror` has to be p, or points made from it with x, y and z, not one number for each "
     "point. Change the points first, and make the shape from them: `sphere(move(p, (x, y, z)), r)`."},
    {"d = cylinder(p, 1, 2, axis='x')", 5, 9,
     "`cylinder` has no argument `axis`. It has: p, r, h, round, chamfer. A cylinder stands along z. To lay it down, "
     "turn the points: `turn(p, 'x', 90)`."},
    {"d = sphere(p, (0, 0, 1), 1)", 5, 9,
     "`sphere` got 3 arguments, but has at most 2: p, r. To place a shape, move the points: `move(p, (x, y, z))`."},
    {"d = cylinder(p, (0, 0, 1), 1)", 5, 9,
     "`r` has to be a number, not a tuple with 3 elements. To place a shape, move the points: `move(p, (x, y, z))`."},
    {"d = union(parts)", 5, 9,
     "`union` needs distances, one number for each point, not a list with 2 elements. For a list, write a star before "
     "it, as in `union(*parts)`."},
    {"d = cut(d, parts)", 5, 9,
     "`cut` needs distances, one number for each point, not a list with 2 elements. Join the shapes of a list first, "
     "with `union(*parts)`."},
    {"d = cut(d, x, y)", 5, 9,
     "`cut` got 3 arguments, but has at most 2: d, tool. For several tools, write `cut(d, union(a, b))`."},
    {"d = intersect(d, x, k=0.1)", 5, 9,
     "`intersect` has no argument `k`. For a rounded edge, write `smooth_intersect(a, b, k)`."},
    {"d = smooth_intersect(d, x, y, 0.1)", 5, 9,
     "`smooth_intersect` got 4 arguments, but has at most 3: a, b, k. For more shapes, write one `smooth_intersect` "
     "inside another."},
    {"d = smooth_intersect(d, x, -0.1)", 5, 9, "`k` can't be negative, but is -0.1"},
    {"d = smooth_max(d, x, 0.1)", 5, 9, "`smooth_max` isn't available. Write `smooth_intersect(a, b, k)`."},
    {"d = np.interp(x, [0, 1], [y, z])", 5, 9,
     "`fp` of `np.interp` has to be a list of known numbers, which can't depend on p"},
    {"d = np.interp(x, y, [1, 2])", 5, 9,
     "`xp` of `np.interp` has to be a list of known numbers, which can't depend on p"},
    {"d = np.interp([0, 1], [2, 3], x)", 5, 9,
     "`fp` of `np.interp` has to be a list of known numbers, which can't depend on p"},
    {"d = np.interp(x, 0, 1)", 5, 9, "`xp` of `np.interp` has to be a list, not the number 0"},
    {"d = np.interp(x, [(0, 1), (2, 3)], [1, 2])", 5, 9,
     "`xp` of `np.interp` has to be a list of numbers, not of lists"},
    {"d = np.interp(x, [0, 1, 2], [1, 2])", 5, 9,
     "`np.interp` needs one value in `fp` for each number in `xp`, but got 2 for 3"},
    {"d = np.interp(x, [0], [1])", 5, 9, "`np.interp` needs at least 2 numbers in `xp`"},
    {"d = np.interp(x, [0, 2, 1], [1, 2, 3])", 5, 9,
     "the numbers in `xp` of `np.interp` have to rise, but 1 follows after 2"},
    {"d = np.interp(x, [0, 1, 1], [1, 2, 3])", 5, 9,
     "the numbers in `xp` of `np.interp` have to rise, but 1 follows after 1"},
    {"d = np.interp(x, [0, 1e-300], [0, 1e300])", 5, 9, "the values in `fp` of `np.interp` rise too fast"},
    {"d = np.interp(x, [0, 1], [1, 2], left=0)", 5, 9,
     "`np.interp` has no argument `left`. It has: x, xp, fp. Below the first number of `xp`, the first value of `fp` "
     "counts."},
    {"d = union(d, x, k=0.1)", 5, 9, "`union` has no argument `k`. For a rounded joint, write `smooth_union(a, b, k)`."},
    {"d = sweep(p, [(0, 0, 0), (0, 0, 1)], 0.1)", 5, 9, "`radii` has to be a list, not the number 0.1"},
    {"d = sweep(p, [(0, 0, 0), (0, 0, 1)], [0.1])", 5, 9,
     "`sweep` got 2 points and 1 radius. It needs one radius for each point."},
    {"d = sweep(p, [(0, 0), (1, 0)], [1, 1])", 5, 9,
     "each element of `points` has to be 3 numbers x, y, z, not a tuple with 2 elements"},
    {"d = union(*x)", 5, 15, "a list is needed here, not one number for each point"},
    {"d = extrude(p, [(0, 0), (1, 0)], 1)", 5, 9, "the outline of `extrude` needs at least 3 different points"},
};

/* ---- whole programs ---- */

constexpr Wrong kPrograms[] = {
    {"", 0, 0, "the program has to define a function `sdf(p)` that returns the distance of each point"},
    {"def shape(p):\n    return sphere(p, 1)\n", 0, 0,
     "the program has to define a function `sdf(p)` that returns the distance of each point"},
    {"def sdf():\n    return 1\n", 1, 1, "`sdf` needs an argument p, the points"},
    {"def sdf(x, y, z):\n    return x\n", 1, 1,
     "`sdf` can only have one argument, the points p. Their coordinates are `p[:, 0]`, `p[:, 1]` and `p[:, 2]`."},
    {"def sdf(p):\n    d = sphere(p, 1)\n", 1, 1,
     "`sdf` returns nothing. It has to end with `return` and the distance."},
    {"def sdf(p):\n    d = leg(p)\ndef leg(p):\n    return sphere(p, 1)\n", 1, 1,
     "`sdf` returns nothing. It has to end with `return` and the distance."},
    {"def leg(p):\n    return p\ndef sdf(p): return leg(p)\n", 3, 13,
     "`sdf` returns 3 columns for each point, but it has to return one number for each point"},
    {"def sdf(p):\n    d = 1\n    return\n", 3, 5,
     "`sdf` returns nothing. It has to end with `return` and the distance."},
    {"def sdf(p):\n    d = 1\n    return [sphere(p, 1), sphere(p, 2)]\n", 3, 5,
     "`sdf` returns a list with 2 elements, but it has to return one number for each point, which depends on p. To join "
     "shapes, write `union(a, b)`, or `union(*parts)` for a list."},
    {"def sdf(p):\n    d = 1\n    return p\n", 3, 5,
     "`sdf` returns 3 columns for each point, but it has to return one number for each point"},
    {"def sdf(p):\n    d = 1\n    return p[:, 0] < 0\n", 3, 5,
     "`sdf` returns a condition, but it has to return a distance, which is negative inside the solid"},
    {"def sdf(p):\n    d = 1\n    return d\n", 3, 5,
     "`sdf` returns the number 1, but it has to return one number for each point, which depends on p"},
    {"def sdf(p):\n    d = 1\n    return 0*p[:, 0] + 2\n", 3, 5,
     "the result of `sdf` is 2 at all points. It has to depend on p."},
    {"def sdf(p):\nreturn sphere(p, 1)\n", 2, 1, "an indented line has to follow after `def` in line 1"},
    {"def sdf(p):\n    d = 1\nreturn d\n", 3, 1,
     "`return` is outside a function. Its line has to be indented as the others of the function."},
    {"def sdf(p):\n    d = sphere(p, 1)\n      return d\n", 3, 7, "this line is indented further than the line before it"},
    {"def sdf(p):\n        d = sphere(p, 1)\n    return d\n", 3, 5,
     "the indentation of this line matches none of the lines above"},
    {"def sdf(p):\n    d = sphere(p, 1)\n\treturn d\n", 3, 2,
     "this line mixes tabs and spaces in its indentation. Use only spaces."},
    {"  def sdf(p):\n    return sphere(p, 1)\n", 1, 3, "this line is indented, but no line above it begins a block"},
    {"def sdf(p)\n    return sphere(p, 1)\n", 1, 11, "expected `:`, but found the end of the line"},
    {"```python\ndef sdf(p):\n    return sphere(p, 1)\n```\n", 1, 1,
     "a backtick can't be used here. The text has to be only the program, without ``` around it."},
    {"def sdf(p):\n    return union(\n        sphere(p, 1),\n        box(p, 1, 1, 1)\n\ndef f(p):\n    return 1\n", 6, 1,
     "expected `,` or `)`, because the `(` in line 2 isn't closed yet"},
    {"def sdf(p):\n    d = union(sphere(p, 1),\n              sphere(p, 2) +\n    return d\n", 4, 5,
     "expected a value, but found `return`. The `(` in line 2 isn't closed yet."},
    {"def sdf(p):\n    return union(\n        sphere(p, 1)\n        box(p, 1, 1, 1))\n", 4, 9,
     "expected `,` or `)`, because the `(` in line 2 isn't closed yet"},
    {"def sdf(p):\n    if True:\n        d = 1\n    else if False:\n        d = 2\n", 4, 10,
     "write `elif` instead of `else if`"},
    {"def sdf(p) {\n    return sphere(p, 1)\n}\n", 1, 12, "expected `:`, but found `{`"},
    {"This program makes a leg.\ndef sdf(p):\n    return sphere(p, 1)\n", 1, 6,
     "`program` can't stand after `This`. The text has to be only the program, and comments begin with `#`."},
    {"import trimesh\n", 1, 1, "nothing can be imported. The shapes and `np` are already there."},
    {"import numpy as num\n", 1, 17, "numpy is always called `np` here"},
    {"x = p[:, 0]\ndef sdf(p):\n    return x\n", 1, 5,
     "`p` isn't available. The points are the argument of `sdf(p)`. Other functions that use them need an argument for "
     "them too."},
    {"def sdf(p):\n    return sphere(p, 1)\nif __name__ == '__main__':\n    sdf(1)\n", 3, 4,
     "`__name__` isn't available. Leave this block out. Only `sdf(p)` is called."},
    /* a function without `return` */
    {"def leg(p):\n    d = sphere(p, 1)\ndef sdf(p):\n    return union(leg(p), sphere(p, 2))\n", 4, 12,
     "`union` needs distances, one number for each point, not `None`. Does the function that made it end with "
     "`return`?"},
    {"def leg(p):\n    d = sphere(p, 1)\ndef sdf(p):\n    return leg(p) - 1\n", 4, 19,
     "`None` can't be used in a calculation. Does the function that made it end with `return`?"},
    /* own functions */
    {"def leg(p, h):\n    return box(p, 1, 1, h)\ndef sdf(p):\n    return leg(p)\n", 4, 12,
     "`leg` needs `h`. Its arguments are: p, h"},
    {"def leg(p, h):\n    return box(p, 1, 1, h)\ndef sdf(p):\n    return leg(p, 1, 2)\n", 4, 12,
     "`leg` got 3 arguments, but has at most 2: p, h"},
    {"def leg(p, h):\n    return box(p, 1, 1, h)\ndef sdf(p):\n    return leg(p, height=2)\n", 4, 12,
     "`leg` has no argument `height`. It has: p, h"},
    {"def leg(q, h):\n    return box(p, 1, 1, h)\ndef sdf(p):\n    return leg(p, 2)\n", 2, 16,
     "`p` isn't available. The points are the argument of `sdf(p)`. Other functions that use them need an argument for "
     "them too. (called from line 4)"},
    {"def leg(p, h):\n    return box(p, 1, 1, 1/h)\ndef sdf(p):\n    d = sphere(p, 1)\n    return union(d, leg(p, 0))\n",
     2, 26, "there is a division by zero here (called from line 5)"},
};

/* What the texts say to write instead, with names that have values. All of it has to be available. */
const char *const kAdvice[] = {
    "d = np.hypot(np.hypot(p[:, 0], p[:, 1]) - 3, p[:, 2]) - 1",
    "d = cone(p, (0, 0, 0), (0, 0, 1), 1, 1)",
    "d = smooth_intersect(d, x, 0.1)",
    "d = np.interp(np.mod(x, 2), [0, 1, 2], [0, 1, 0])",
    "d = smooth_cut(d, x, 0.1)",
    "d = cut(d, union(x, y))",
    "d = union(*parts)",
    "d = 1 - 2/(1 + np.exp(2*x))",
    "d = (np.exp(x) + np.exp(-x))/2",
    "d = np.sign(x)*np.abs(x)**(1/3)",
    "d = np.sign(x)*np.floor(np.abs(x))",
    "d = np.floor(x + 0.5)",
    "d = np.exp(x*np.log(2))",
    "d = x - y*np.floor(x/y)",
    "d = np.log(x)/np.log(2)",
    "d = np.min([x, y, d], axis=0)",
    "d = np.max(p, axis=1)",
    "d = np.where(x < y, x, d)",
    "d = np.sum(p*p, axis=1)",
    "d = np.linalg.norm(p, axis=1)",
    "d = (p*x[:, None])[:, 0]",
    "d = np.where(~(x > 0) & (y > 0) | (z > 0), x, y)",
    "d = sphere(p - np.stack([x, 0*x, z], axis=1), 1)",
    "d = sphere(turn(move(p, (1, 2, 3)), 'z', 45), 1)",
    "d = part(d, 'limb', 'steel', i)",
    "d = [1 + (2 - 1)*k/(i - 1) for k in range(i)][::-1][0]*x",
    "d = max(size)*x + np.max(size)*y",
    "parts += [x]; parts = parts[:-1] + [y]; d = union(*parts)",
    "d = p @ np.array([[1, 0, 0], [0, 1, 0], [0, 0, 1]]); d = d[:, 0]",
};

void test_advice()
{
  FailureLog log("what the texts say to write");
  for (const char *line : kAdvice) {
    ModelText text;
    ReadFault fault;
    log.count_case();
    log.check(read_model(std::string(kBefore) + line + kAfter, {}, text, fault), [&] {
      fprintf(stderr, "%s: line %d: %s", line, fault.line, fault.text.c_str());
    });
  }
  test_assert(log.finish());
}

void test_texts(bool print)
{
  FailureLog log("texts of errors", 200);
  for (const Wrong &wrong : kLines) {
    check_text(log, std::string(kBefore) + wrong.program + kAfter, wrong, print);
  }
  for (const Wrong &wrong : kPrograms) {
    check_text(log, wrong.program, wrong, print);
  }
  test_assert(log.finish());
}

} // namespace

int main(int argc, char **argv)
{
  test_texts(argc > 1 && !strcmp(argv[1], "--print"));
  test_advice();
  return test_end();
}
