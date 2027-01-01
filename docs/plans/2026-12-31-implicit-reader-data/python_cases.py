"""Pieces of top-level code that set `result`. make_python_rules.py lets real Python and NumPy calculate them.

EXPRESSIONS: one case for each line, `result = <line>`. PROGRAMS: (name, text). A name that begins with open_ marks a form
that the plan neither allows nor refuses."""

EXPRESSIONS = {
    'precedence': r"""
-3**2
(-3)**2
2**-1
2**3**2
(2**3)**2
-2**-2
2*3**2
-2.5**2
2 + 3*4 - 5
2 - 3 - 4
2 - (3 - 4)
16/4/2
16/(4/2)
7 // 2 * 2
2 * 7 // 4
7 % 4 * 3
3 * 7 % 4
-7 // 2
-(7 // 2)
-7 % 3
-(7 % 3)
- - 3
+-+3
2 - -3
2*-3
2**-2*8
not 3 < 2
not 3 < 2 and 1 > 2
not (3 < 2 and 1 > 2)
not True == False
1 < 2 and 3 or 4
0 or 1 and 0
1 or 0 and 0
(1 or 0) and 0
1 if 0 else 2 if 0 else 3
1 + 1 if 1 > 2 else 5 + 5
(1 + 1 if 1 > 2 else 5) + 5
1 if 1 or 0 else 2
0 and 1 if 1 else 7
1 < 2 if 3 < 2 else 4 + 1
[1 if i % 2 else -1 for i in range(4)]
-abs(-3)**2
-[1, 2, 3][1]**2
2**[1, 2, 3][2]
[4, 5][0]*2
[4, 5, 6][7 // 3]
[4, 5, 6][int(1.5)]
[4, 5, 6][-1 - 1]
(1, 2, 3)[-1] - 1
6 & 3
6 | 3
1 + 1 & 3
1 | 2 & 2
3 & 1 == 1
(3 & 1) == 1
4 | 1 < 2
np.array([[1, 2], [3, 4]]) @ np.array([1, 2])*2
2*np.array([1, 2]) @ np.array([3, 4])
-np.array([1, 2]) @ np.array([3, 4])
""",
    'chain': r"""
1 < 2 < 3
1 < 3 < 2
3 > 2 > 1
1 < 3 > 2
1 < 2 == 2
(1 < 2) == 2
1 == 1 == 1
2 == 2 != 3
1 < 2 <= 2 < 3 >= 3
1 != 2 != 1
0 <= 0.5 < 1
5 > 4 > 4
None is None
0 is not None
[] is None
(None if 1 > 2 else 3) is not None
not None
None is not None or 5
""",
    'numbers': r"""
7/2
6/2
7//2
7//2.0
7.5//2
6.0
2.0 + 1
2 + 1
2*3.0
2*3
2**3
2.0**3
2**3.0
4**0.5
2**0.5
10**-2
0**0
0.0**0
(-2)**3
(-2.0)**-3
1.5e3
10**15
999999999999999 + 1
123456789*1000
3 - 3.0
True + True
True*3
-True
True + 0.5
True & False
True | False
True == 1
1 == 1.0
0.1 + 0.2 == 0.3
0.1 + 0.2
1/3
2/3 - 1/3
5 - 5
-0.5 + 0.5
""",
    'floor_and_mod': r"""
(7 // 3, 7 % 3)
(-7 // 3, -7 % 3)
(7 // -3, 7 % -3)
(-7 // -3, -7 % -3)
(6 // 3, 6 % 3, -6 // 3, -6 % 3)
(6 // -3, 6 % -3)
(0 // 5, 0 % 5, 0 // -5, 0 % -5)
(7.5 // 2, 7.5 % 2)
(-7.5 // 2, -7.5 % 2)
(7.5 // -2, 7.5 % -2)
(-7.5 // -2, -7.5 % -2)
(7 // 0.5, 7 % 0.5)
(-7 // 0.75, -7 % 0.75)
(1.0 // 0.1, 1.0 % 0.1)
(0.3 // 0.1, 0.3 % 0.1)
(0.7 // 0.1, 0.7 % 0.1)
(6.0 // 0.1, 6.0 % 0.1)
(-1.0 // 0.1, -1.0 % 0.1)
(1 // 0.2, 1 % 0.2)
(1e15 // 7, 1e15 % 7)
(999999999999999 // 7, 999999999999999 % 7, -999999999999999 // 7, -999999999999999 % 7)
(3 // 5, 3 % 5, -3 // 5, -3 % 5)
(-0.25 // 1, -0.25 % 1)
(5.0 // 2.5, 5.0 % 2.5, -5.0 % 2.5, 5.0 % -2.5)
-1e-20 % 3
(True // 1, 5 % True)
np.array([7, -7, 7.5, -7.5]) // 2
np.array([7, -7, 7.5, -7.5]) % 2
np.array([7, -7, 7.5, -7.5]) // -2
np.array([7, -7, 7.5, -7.5]) % -2
np.array([1.0, 0.3, 0.7]) // 0.1
np.array([1.0, 0.3, 0.7]) % 0.1
10 // np.array([3, -3, 4])
10 % np.array([3, -3, 4])
np.mod(-7, 3)
np.mod(7.5, -2)
np.mod([5, -5, 5.5], 3)
np.mod([5, -5], [-3, 3])
""",
    'short_circuit': r"""
0 and 1
2 and 3
0 or 3
2 or 3
0.0 or 2.5
[] or 3
[0] or 3
() or None
None and 1
[] and 1
0 or [] or ()
1 and [2] and (3,) and 4
False or 0
True and 1.0
1 > 2 or 3 > 2
0 != 0 and 1/0 > 1
1 == 1 or 1//0
1 if True else 1/0
1/0 if False else 2
2 < 1 < 1/0
[1/x if x != 0 else 0 for x in [2, 0, 4]]
[x for x in [2, 0, 4] if x != 0 and 1/x < 1]
""",
    'lists': r"""
[1, 2.0, True, None]
[]
()
(1,)
1,
(1, (2, [3, (4,)]))
[1, 2] + [3]
[1] + [] + [2.5]
(1, 2) + (3,)
[[1, 2], [3]][0][1]
[[1, 2], [3]][-1]
len([1, 2, 3]) + len(()) + len((4,))
[1, 2, 3,]
[(1, 2), (3, 4)][1][0]
((1, 2), 3)[0]
""",
    'slices': r"""
[0, 1, 2, 3, 4, 5][1:4]
[0, 1, 2, 3, 4, 5][:2]
[0, 1, 2, 3, 4, 5][4:]
[0, 1, 2, 3, 4, 5][:]
[0, 1, 2, 3, 4, 5][::2]
[0, 1, 2, 3, 4, 5][1::2]
[0, 1, 2, 3, 4, 5][::-1]
[0, 1, 2, 3, 4, 5][::-2]
[0, 1, 2, 3, 4, 5][4:1:-1]
[0, 1, 2, 3, 4, 5][1:4:-1]
[0, 1, 2, 3, 4, 5][-2:]
[0, 1, 2, 3, 4, 5][:-2]
[0, 1, 2, 3, 4, 5][-4:-1]
[0, 1, 2, 3, 4, 5][-1:-4]
[0, 1, 2, 3, 4, 5][-1:-4:-1]
[0, 1, 2, 3, 4, 5][2:100]
[0, 1, 2, 3, 4, 5][-100:2]
[0, 1, 2, 3, 4, 5][100:]
[0, 1, 2, 3, 4, 5][100::-3]
[0, 1, 2, 3, 4, 5][-100::-1]
[0, 1, 2, 3, 4, 5][:-100:-1]
[0, 1, 2, 3, 4, 5][:-100]
[0, 1, 2, 3, 4, 5][3:3]
[0, 1, 2, 3, 4, 5][None:None:None]
[0, 1, 2, 3, 4, 5][None:3]
[0, 1, 2, 3, 4, 5][::10]
[0, 1, 2, 3, 4, 5][1 + 1:2*2]
[][1:]
(0, 1, 2, 3)[1:3]
(0, 1, 2, 3)[::-1]
(0, 1, 2, 3)[2:2]
[0, 1, 2][-3]
[0, 1, 2][-1:][0]
""",
    'np_one': r"""
(np.sin(0.5), np.cos(0.5), np.tan(0.5))
(np.arcsin(0.5), np.arccos(0.5), np.arcsin(-1), np.arccos(-1))
(np.arctan2(1, 2), np.arctan2(1, -2), np.arctan2(-1, -2), np.arctan2(-1, 2), np.arctan2(0, -1), np.arctan2(3, 0))
(np.sqrt(2), np.sqrt(0), np.sqrt(9))
(np.exp(1), np.exp(0), np.exp(-20.5), np.log(10), np.log(1), np.log(1e-9))
(np.floor(2.5), np.floor(-2.5), np.ceil(2.5), np.ceil(-2.5), np.floor(-3.0), np.ceil(3.0))
(np.floor(4), np.ceil(-4))
(np.sign(-2.5), np.sign(0.0), np.sign(3.5), np.sign(-2), np.sign(0))
(np.abs(-2.5), np.abs(3), abs(-2.5), abs(-3), abs(4.5), abs(True))
(np.hypot(3, 4), np.hypot(-1.5, 2.5), np.hypot(0, -2))
(np.radians(180), np.radians(-45), np.degrees(1), np.degrees(-0.5))
(np.minimum(2, 3), np.maximum(2, 3), np.minimum(2, 2.5), np.maximum(-2, -2.5))
(np.clip(5, 0, 3), np.clip(-5, 0, 3), np.clip(1.5, 0, 3), np.clip(2, 2.5, 3))
np.clip(1.0, 3, 0)
(np.where(1 < 2, 3, 4), np.where(1 > 2, 3, 4.5), np.where(2, 5, 6), np.where(0, 5, 6))
(np.pi, pi)
np.sin(np.array([0, 0.5, -1]))
np.cos([0, 0.5, -1])
np.tan([[0.1, 0.2], [0.3, -0.4]])
np.arctan2([1, -1, 0], [1, -2, 3])
np.arctan2([[1.0], [2.0]], [3, -4])
np.sqrt([4, 2])
np.exp([1, -1])
np.log((1, 2, 0.5))
np.floor([1.5, -1.5, 2])
np.ceil([1.5, -1.5, 2])
np.sign([-3.5, 0, 2])
np.abs([-1, 2.5])
np.hypot([3, 5], [4, 12])
np.hypot([3, 5], 4)
np.radians([0, 90, 360])
np.degrees([0, 1])
np.minimum([1, 5, 3], [2, 4, 3])
np.maximum([1, 5, 3], 2.5)
np.maximum([[1], [5]], [2, 4, 6])
np.clip([-1, 0.5, 7], 0, 1)
np.clip([1, 5, 9], [2, 2, 2], [8, 4, 6])
np.where(np.array([1, 5, 3]) > 2, 1, 0)
np.where(np.array([1, 5, 3]) > 2, [10, 20, 30], -1.5)
np.where(np.array([[1], [5]]) > 2, [1, 2, 3], [4, 5, 6])
np.where([1, 0, 2], [1, 2, 3], [4, 5, 6])
np.arcsin([0.1, -0.2])
np.arccos([0.1, -0.2])
(np.interp(-5, [0, 2, 3], [1, 5, 4]), np.interp(0, [0, 2, 3], [1, 5, 4]), np.interp(0.5, [0, 2, 3], [1, 5, 4]))
(np.interp(2, [0, 2, 3], [1, 5, 4]), np.interp(2.9, [0, 2, 3], [1, 5, 4]), np.interp(3, [0, 2, 3], [1, 5, 4]), np.interp(9, [0, 2, 3], [1, 5, 4]))
np.interp([-1, 0.25, 0.7, 1.9, 4], [0, 0.5, 2], [3, -1, 7])
np.interp([[0.1, 0.2], [0.3, 1.4]], np.array([0, 1]), (10, 20))
np.interp(1, range(4), [i*i for i in range(4)])
np.interp(x=0.3, xp=[0, 1], fp=[2, 3])
""",
    'np_array': r"""
np.array([1, 2.5, 3])
np.array((1, 2, 3))
np.array([[1, 2, 3], [4, 5, 6]])
np.array([(1, 2), (3, 4), (5, 6)])
np.array([np.array([1.0, 2]), np.array([3, 4])])
np.array([1, 2, 3]) + 1
1 - np.array([1, 2, 3])
np.array([1, 2, 3])*np.array([4, 5, 6])
np.array([1, 2, 3])/2
2/np.array([1, 2, 4])
np.array([1.5, 2, 3])**2
np.array([1.5, 2, 3])**-1
np.array([4, 9])**0.5
2**np.array([1.0, 2, -1])
-np.array([1.5, -2])
+np.array([1.5, -2])
np.array([1, 2]) + [10, 20]
(10, 20) - np.array([1, 2])
np.array([[1, 2], [3, 4]]) + np.array([10, 20])
np.array([[1, 2], [3, 4]])*np.array([[10], [20]])
np.array([[1], [2]]) + np.array([[10, 20, 30]])
np.array([1, 2, 3])[:, None]*np.array([1, 10])
np.array([1, 2])[None, :] + np.array([10, 20, 30])[:, None]
np.array([1, 2, 3])[None, :]
np.array([1, 2, 3])[:, None]
np.array([1, 2, 3])[None]
np.array([1, 5, 3]) > 2
np.array([1, 5, 3]) == np.array([1, 3, 3])
np.array([1, 5, 3]) != 5
(np.array([1, 5, 3]) > 2) & (np.array([1, 5, 3]) < 4)
(np.array([1, 5, 3]) < 2) | (np.array([1, 5, 3]) > 4)
~(np.array([1, 5, 3]) > 2)
(np.array([1, 5, 3]) > 2)*2.5
(np.array([1, 5, 3]) > 2) + 1
(np.array([1, 5, 3]) > 2)*(np.array([1, 5, 3]) < 4)
(np.array([1, 5, 3]) > 2) + (np.array([1, 5, 3]) < 4)
np.array([1.5, 2, 3])[0]
np.array([1.5, 2, 3])[-1]
np.array([1.5, 2, 3])[1:]
np.array([1.5, 2, 3, 4])[::-1]
np.array([1.5, 2, 3, 4])[::-2]
np.array([1.5, 2, 3, 4])[-3:-1]
np.array([1.5, 2, 3, 4])[2:100]
np.array([1.5, 2, 3, 4])[-100:2]
np.array([1.5, 2, 3, 4])[[3, 0, 0]]
np.array([1.5, 2, 3, 4])[[-1, 1]]
np.array([[1, 2, 3], [4, 5, 6.5]])[1]
np.array([[1, 2, 3], [4, 5, 6.5]])[1, 2]
np.array([[1, 2, 3], [4, 5, 6.5]])[1][2]
np.array([[1, 2, 3], [4, 5, 6.5]])[-1, -3]
np.array([[1, 2, 3], [4, 5, 6.5]])[:, 1]
np.array([[1, 2, 3], [4, 5, 6.5]])[0, :]
np.array([[1, 2, 3], [4, 5, 6.5]])[:, 1:]
np.array([[1, 2, 3], [4, 5, 6.5]])[:, ::-1]
np.array([[1, 2, 3], [4, 5, 6.5]])[::-1]
np.array([[1, 2, 3], [4, 5, 6.5]])[::-1, ::2]
np.array([[1, 2, 3], [4, 5, 6.5]])[0:1]
np.array([[1, 2, 3], [4, 5, 6.5]])[-5:1, -2:50]
np.array([[1, 2, 3], [4, 5, 6.5]])[:, [2, 0]]
np.array([[1, 2, 3], [4, 5, 6.5]])[[1, 0, 1]]
np.array([[1, 2, 3], [4, 5, 6.5]])[1, [2, 0]]
np.array([[1, 2, 3], [4, 5, 6.5]])[:, 1][:, None]
len(np.array([[1, 2, 3], [4, 5, 6]]))
len(np.array([1, 2, 3, 4]))
np.array([1, 2, 3]) @ np.array([4, 5, 6.5])
np.array([[1, 2], [3, 4]]) @ np.array([5, 6.5])
np.array([5, 6.5]) @ np.array([[1, 2], [3, 4]])
np.array([[1, 2], [3, 4]]) @ np.array([[0, 1.5], [1, 0]])
np.array([[1, 2, 3]]) @ np.array([[1], [2], [3.5]])
""",
    'np_many': r"""
np.sum([1, 2, 3.5])
np.sum([1, 2, 3])
np.sum((1.5, 2))
np.sum([[1, 2], [3, 4.5]])
np.sum([[1, 2], [3, 4.5]], axis=0)
np.sum([[1, 2], [3, 4.5]], axis=1)
np.sum([[1, 2], [3, 4.5]], axis=-1)
np.sum([[1, 2], [3, 4.5]], axis=-2)
np.sum([[1, 2], [3, 4.5]], 1)
np.sum(np.array([1, 2, 3.5]), axis=0)
np.sum([1 > 0, 2 > 0, 0 > 1])
np.sum(np.array([1, 5, 3]) > 2)
np.min([3, 1.5, 2])
np.max([3, 1.5, 2])
np.min([[3, 1.5], [2, 7]], axis=0)
np.max([[3, 1.5], [2, 7]], axis=1)
np.max([[3, 1.5], [2, 7]])
np.max([(1, 2), (0, 3.5)], axis=0)
np.min([np.array([1, 5.5]), np.array([3, 4])], axis=0)
np.mean([1, 2, 4])
np.mean([[1, 2], [3, 5]], axis=0)
np.mean([[1, 2], [3, 5]], axis=1)
np.mean([1 > 0, 2 > 5])
np.linalg.norm([3, 4])
np.linalg.norm(np.array([1, 2, 2.0]))
np.linalg.norm([1, 2, 3, 4])
np.linalg.norm([[3, 4], [5, 12]], axis=1)
np.linalg.norm([[3, 4], [4, 3]], axis=0)
np.linalg.norm([[3, 4], [5, 12]], axis=-1)
np.linalg.norm([[1, 2], [3, 4]])
np.linalg.norm(np.array([1, 2, 3]) - np.array([3, 2, 1]))
np.dot([1, 2, 3], [4, 5, 6.5])
np.dot([[1, 2], [3, 4]], [5, 6.5])
np.dot([5, 6.5], [[1, 2], [3, 4]])
np.dot([[1, 2], [3, 4]], [[5, 6.5], [7, 8]])
np.dot(2, 3.5)
np.dot([1, 2], 3.5)
np.cross([1, 2, 3], [4, 5, 6.5])
np.cross([1, 0, 0], [0, 1, 0])
np.cross([[1, 2, 3], [0, 1, 0]], [4, 5, 6.5])
np.stack([[1, 2], [3, 4.5]])
np.stack([[1, 2], [3, 4.5]], axis=0)
np.stack([[1, 2], [3, 4.5]], axis=1)
np.stack([[1, 2, 3], [4, 5, 6.5]], axis=-1)
np.stack([[1, 2], [3, 4.5]], 1)
np.stack([1, 2.5, 3])
np.stack([np.array([1.0, 2]), np.array([3, 4]), np.array([5, 6])], axis=1)
""",
    'built_in': r"""
[i for i in range(4)]
[i for i in range(2, 5)]
[i for i in range(5, 0, -2)]
[i for i in range(0, -3, -1)]
[i for i in range(3, 3)]
[i for i in range(-2)]
[i for i in range(5, 1)]
[i for i in range(int(np.ceil(2.2)))]
[i for i in range(7//2)]
[i for i in range(2*len([1, 2]) - 1)]
(len(range(10)), len(range(1, 10, 4)))
(int(2.9), int(-2.9), int(3), int(True), int(-0.5))
(float(3), float(2.5), float(True))
(min(3, 1, 2), max(3, 1, 2), min(3, 1.5), max(3, 1.5))
(min([3, 1, 2]), max([3, 1, 2]), min((3, 1.5)), max([3, 1.5]))
(min([4]), max(-1, -2))
min(np.array([3, 1.5, 2]))
max(x*x for x in [-3, 2])
min(abs(x) for x in (-3, 2))
sum([1, 2, 3])
sum([1, 2.5])
sum([])
sum(x*x for x in range(4))
sum([x > 1 for x in [1, 2, 3]])
sum(1 for x in range(10) if x % 3 == 0)
sum(np.array([1.5, 2, 3]))
sum([np.array([1, 2]), np.array([3, 4.5])])
sum([0.1 for i in range(10)])
np.sum([x*x for x in range(4)])
[(i, v) for i, v in enumerate([5, 6.5])]
[(a, b) for a, b in zip([1, 2, 3], (4, 5.5))]
[a + b + c for a, b, c in zip([1, 2], [10, 20], [100, 200])]
[(i, a, b) for i, (a, b) in enumerate(zip([1, 2], [3, 4]))]
[a*b for a, b in zip(range(3), range(5, 8))]
[a for a in zip([1, 2], [3, 4])]
[a for a in enumerate([5, 6])]
[x*2 for x in np.array([1.5, 2])]
[r[0] + r[1] for r in np.array([[1.5, 2], [3, 4]])]
[i*v for i, v in enumerate(np.array([1.5, 2]))]
[a*b for a, b in zip(np.array([1.5, 2]), [2, 4])]
[a - b for a, b in np.array([[1.5, 2], [3, 4]])]
abs(np.array([1.5, -2]))
""",
    'comprehension': r"""
[x*x for x in [1, 2.5]]
[x for x in range(10) if x % 2 if x > 3]
[(a, b) for a in range(2) for b in range(3)]
[(a, b) for a in range(4) if a % 2 for b in range(a)]
[a*b for a in [1, 2, 3] if a != 2 for b in (10, 100) if a + b != 11]
[[i*j for j in range(3)] for i in range(2)]
[[a, b] for a, (b, c) in [(1, (2, 3)), (4, (5, 6))] if c > 3]
[x for row in [[1, 2], [3], []] for x in row]
[x for x in [1, 2, 3] if x > 5]
[i for i in range(3) for i in range(i)]
[(x, x > 1) for x in (1, 2)]
[len(v) for v in [[], [1], (1, 2)]]
[a if a > b else b for a, b in [(1, 2), (4, 3)]]
""",
    'tokens': r"""
1_000 + 1_0.5
.5 + 5.
1e-3
1E3 + 2.5e+2
1e3
1_000e-3
0
(1 +
    2
 + 3)
[1,

  2,  # a comment
  # another ) one
  3]
1 + \
    2
(1) \
  + 2
3#comment
3 	+	4
[1,2][ 0 ]
np . pi
np.linalg . norm([3, 4])
( ( ( 1 ) ) )
""",
    'open': r"""
1 <= True
(1, 2) == (1, 2)
[1, 2] == [1, 3]
[1, 2] != [1, 2]
[1, 2.0] == [1.0, 2]
None == None
3 != None
'a' == 'a'
'a' != 'b'
sum([1, 2], 10)
sum([[1], [2]], [])
[(i, v) for i, v in enumerate([5, 6], 1)]
range(5, 10)[2]
[x for x in range(10)[2:5]]
np.array([1.5, 2, 3])[np.array([1.5, 2, 3]) > 1.7]
np.array([[1, 2], [3, 4.5]])[None, 1]
np.array([1.5])[0:0]
np.array([])
np.array(2.5)
0x10 + 0b11 + 0o7
np.sum(5)
np.sum([[1, 2], [3, 4.5]], None)
[1, 2]*2
2*(1, 2)
[*[1, 2], 3]
3 in [1, 2, 3]
4 not in (1, 2)
np.clip(np.array([1, 2.5]), a_min=0, a_max=2)
np.array([1.5, 2]) @ [3, 4]
[1.5, 2] @ np.array([3, 4])
np.array([1, 2, 3])[1,]
True & 1
1if 1 else 2
007.5
00
[4, 5, 6][np.array([1, 2])[0]]
[i for i in range(np.array([3, 1])[0])]
""",
}

PROGRAMS = [
    # ---------------------------------------------------------------- targets
    ('unpack_tuple', 'a, b = 1, 2.5\nresult = (b, a)\n'),
    ('unpack_swap', 'a, b = 1, 2\na, b = b, a\nresult = [a, b]\n'),
    ('unpack_nested', '(a, (b, c)), d = (1, (2, 3)), [4]\nresult = [a, b, c, d]\n'),
    ('unpack_list_target', '[a, [b, c]] = [1, (2, 3)]\nresult = [a, b, c]\n'),
    ('unpack_array', 'x, y, z = np.array([1.5, 2, 3])\nresult = (z, y, x)\n'),
    ('unpack_rows', 'a, b = np.array([[1.5, 2], [3, 4]])\nresult = a*b\n'),
    ('unpack_one', 'a, = [5]\n(b,) = (6,)\nresult = (a, b)\n'),
    ('unpack_parens', '(a) = 3\nresult = a\n'),
    ('unpack_enumerate', 'r = []\nfor i, (a, b) in enumerate([(1, 2), (3, 4)]):\n    r.append(i*100 + a*10 + b)\nresult = r\n'),
    ('unpack_zip', 'r = []\nfor (a, b), c in zip([(1, 2), (3, 4)], [5, 6, 7]):\n    r.append((c, b, a))\nresult = r\n'),
    ('unpack_zip_result', 'a, b = zip([1, 2], [3, 4])\nresult = (a, b)\n'),
    ('unpack_same_name', 'a, a = 1, 2\nresult = a\n'),
    ('chained_assignment', 'a = b = c = 2 + 1\nresult = [a, b, c]\n'),
    ('chained_with_tuple', 'a = (b, c) = (1, 2)\nresult = [a, b, c]\n'),
    ('chained_shares', 'a = b = []\na.append(1)\nresult = (a, b)\n'),
    ('chained_calls_once', 'n = []\ndef f():\n    n.append(1)\n    return len(n)\na = b = f()\nresult = (a, b, n)\n'),
    ('right_side_first', 'a = 1\na = a + (a if a == 1 else 100)\nresult = a\n'),
    ('loop_over_tuple', 's = 0\nfor i in 1, 2, 3:\n    s = s*10 + i\nresult = s\n'),
    ('loop_name_stays', 'for i in range(3):\n    j = i*2\nresult = (i, j)\n'),
    ('loop_name_changed', 'r = []\nfor i in range(3):\n    i = i*10\n    r.append(i)\nresult = r\n'),
    ('loop_empty', 'i = 7\nfor i in []:\n    i = 8\nresult = i\n'),
    ('loop_array', 's = 0\nfor v in np.array([1.5, 2, 4]):\n    s = s*2 + v\nresult = s\n'),
    ('loop_array_rows', 'r = []\nfor a, b in np.array([[1.5, 2], [3, 4]]):\n    r.append(a - b)\nresult = r\n'),
    ('loop_nested', 'r = []\nfor i in range(3):\n    for j in range(i):\n        if (i + j) % 2:\n            r.append((i, j))\nresult = r\n'),
    ('loop_grows_list', 'a = [1]\nfor x in a:\n    if x < 5:\n        a.append(x + 1)\nresult = a\n'),
    ('loop_with_texts', "r = []\nfor name, v in [('leg', 1), (\"arm\", 2.5)]:\n    r.append(v)\nresult = r\n"),
    ('loop_range_fixed', 'n = 3\nr = []\nfor i in range(n):\n    n = 10\n    r.append(i + n)\nresult = r\n'),
    # ---------------------------------------------------------------- functions
    ('def_default', 'def f(a, b=2, c=3.5):\n    return (a, b, c)\nresult = [f(1), f(1, 5), f(1, c=0), f(c=1, a=2)]\n'),
    ('def_star', 'def f(a, b, c=9):\n    return a*100 + b*10 + c\nt = [1, 2]\nresult = [f(*t), f(*(1, 2, 3)), f(4, *[5]), f(*t, 7), f(*t, c=1), f(*[], 1, 2)]\n'),
    ('def_star_twice', 'def f(a, b, c, d):\n    return [a, b, c, d]\nresult = f(*[1, 2], *(3, 4))\n'),
    ('def_star_slice', 'def f(a, b):\n    return a - b\nresult = f(*[5, 1.5][::-1])\n'),
    ('def_star_built_in', 'result = (max(*[1, 5, 3]), min(*(4, 2.5)), [i for i in range(*[1, 4])])\n'),
    ('def_no_return', 'def f(a):\n    b = a\nresult = f(1)\n'),
    ('def_bare_return', 'def f(a):\n    if a:\n        return\n    return 1\nresult = (f(1), f(0))\n'),
    ('def_return_tuple', 'def f(a):\n    return a, a*2\nx, y = f(3)\nresult = [f(1), x, y]\n'),
    ('def_return_in_loop', 'def f(l):\n    for i, v in enumerate(l):\n        if v > 2:\n            return i\n    return -1\nresult = [f([1, 3, 5]), f([]), f([1])]\n'),
    ('def_recursive', 'def f(n):\n    return 1 if n <= 1 else n*f(n - 1)\nresult = f(10)\n'),
    ('def_fibonacci', 'def fib(n):\n    if n < 2: return n\n    return fib(n - 1) + fib(n - 2)\nresult = [fib(i) for i in range(10)]\n'),
    ('def_calls_later_one', 'def f(x):\n    return g(x) + 1\ndef g(x):\n    return x*2\nresult = f(3)\n'),
    ('def_redefined', 'def f():\n    return 1\na = f()\ndef f():\n    return 2\nresult = (a, f())\n'),
    ('def_name_reused', 'def f():\n    return 1\nf = f()\nresult = f\n'),
    ('def_other_name', 'def f(x):\n    return x + 1\ng = f\nresult = g(2)\n'),
    ('def_default_once', 'x = 1\ndef f(a=x):\n    return a\nx = 2\nresult = (f(), x)\n'),
    ('def_default_shared', 'def f(v, l=[]):\n    l.append(v)\n    return len(l)\nresult = [f(1), f(2), f(3, []), f(4)]\n'),
    ('def_default_order', 'def f(a, b=[1, 2][1], c=(3,)):\n    return a + b + c[0]\nresult = f(1)\n'),
    ('def_annotations', 'def f(a: float, b: int = 2, c: list = None) -> float:\n    return a if c is None else c[b]\nresult = (f(1.5), f(1, 0, [7]))\n'),
    ('def_one_line', 'def f(x): return x*2\ndef g(x): y = f(x); return y + 1\nresult = g(3)\n'),
    ('def_docstring', 'def f(x):\n    """A text\n  over lines: with ) and \' and # in it\n"""\n    return x\nresult = f(2)\n'),
    ('def_only_docstring', "def f():\n    'nothing else'\nresult = f()\n"),
    ('def_pass', 'def f(): pass\nresult = f()\n'),
    ('def_trailing_commas', 'def f(a, b=2,):\n    return a - b\nresult = f(1, b=5,)\n'),
    ('def_over_lines', 'def f(\n    a,\n  b=2,  # the second\n        c=3\n):\n    return (a,\nb, c)\nresult = f(\n1,\n    c=5)\n'),
    ('def_keyword_order', 'n = []\ndef v(x):\n    n.append(x)\n    return x\ndef f(a, b, c):\n    return a*100 + b*10 + c\nresult = (f(v(1), c=v(2), b=v(3)), n)\n'),
    ('def_changes_list', 'def f(l):\n    l.append(9)\na = [1]\nf(a)\nresult = a\n'),
    ('def_rebinds_argument', 'def f(l):\n    l = [5]\n    l.append(9)\n    return l\na = [1]\nb = f(a)\nresult = (a, b)\n'),
    ('def_early_return_nested', 'def f(n):\n    for i in range(n):\n        for j in range(n):\n            if i*j == 6:\n                return (i, j)\nresult = (f(5), f(2))\n'),
    # ---------------------------------------------------------------- scopes
    ('scope_global_read', 'k = 3\ndef f(x):\n    return x*k\na = f(2)\nk = 5\nresult = (a, f(2))\n'),
    ('scope_local_only', 'k = 3\ndef f():\n    k = 4\n    return k\nresult = (f(), k)\n'),
    ('scope_argument_hides', 'k = 3\ndef f(k):\n    k = k + 1\n    return k\nresult = (f(10), k)\n'),
    ('scope_nested', 'def f(a):\n    b = a*2\n    def g(c):\n        return a*100 + b*10 + c\n    return g(3)\nresult = f(1)\n'),
    ('scope_nested_late', 'def f():\n    def g():\n        return x\n    x = 1\n    a = g()\n    x = 2\n    return (a, g())\nresult = f()\n'),
    ('scope_nested_returned', 'def adder(n):\n    def add(x):\n        return x + n\n    return add\na = adder(1)\nb = adder(10)\nresult = (a(5), b(5), adder(100)(5))\n'),
    ('scope_nested_hides', 'x = 1\ndef f():\n    x = 2\n    def g():\n        x = 3\n        return x\n    return (g(), x)\nresult = (f(), x)\n'),
    ('scope_nested_global', 'x = 1\ndef f():\n    def g():\n        return x\n    return g()\nx = 5\nresult = f()\n'),
    ('scope_not_the_caller', 'x = 1\ndef g():\n    return x\ndef f():\n    x = 2\n    return g() + x*10\nresult = f()\n'),
    ('scope_three_levels', 'def f(a):\n    def g(b):\n        def h(c):\n            return a*100 + b*10 + c\n        return h(b + 1)\n    return g(a + 1)\nresult = f(1)\n'),
    ('scope_nested_recursive', 'def f(n):\n    def g(k):\n        return 0 if k == 0 else n + g(k - 1)\n    return g(n)\nresult = f(4)\n'),
    ('scope_shared_list', 'def f():\n    l = []\n    def add(v):\n        l.append(v)\n    add(1)\n    add(2)\n    return l\nresult = (f(), f())\n'),
    ('scope_functions_in_list', 'def f():\n    r = []\n    for i in range(3):\n        def g():\n            return i\n        r.append(g)\n    return r\nresult = [g() for g in f()]\n'),
    ('scope_functions_with_default', 'r = []\nfor i in range(3):\n    def g(i=i):\n        return i\n    r.append(g)\nresult = [g() for g in r]\n'),
    ('scope_comprehension_hides', 'x = 5\na = [x for x in range(3)]\nresult = (x, a)\n'),
    ('scope_comprehension_reads', 'def f(k):\n    return [k*i for i in range(3)]\nresult = f(4)\n'),
    ('scope_comprehension_nested', 'def f(k):\n    return [[k*i + j for i in range(2)] for j in range(k)]\nresult = f(3)\n'),
    ('scope_comprehension_function', 'def f(k):\n    def g(i):\n        return i*k\n    return sum(g(i) for i in range(4))\nresult = f(3)\n'),
    ('scope_comprehension_first_list', 'x = [1, 2]\ny = [x for x in x]\nresult = (x, y)\n'),
    ('scope_nested_default', 'def f(a):\n    def g(b=a*2):\n        return b\n    a = 100\n    return (g(), g(1), a)\nresult = f(3)\n'),
    ('scope_library_name', 'def f():\n    max = 3\n    return max + 1\nresult = (f(), max(1, 2))\n'),
    ('scope_library_name_top', 'cone = 5\nlen = 2\nresult = cone*len\n'),
    ('scope_loop_in_function', 'i = 100\ndef f():\n    for i in range(3):\n        pass\n    return i\nresult = (f(), i)\n'),
    # ---------------------------------------------------------------- lists that are shared
    ('list_shared', 'a = [1]\nb = a\nb.append(2)\nresult = (a, b)\n'),
    ('list_plus_equals_shared', 'a = [1]\nb = a\nb += [2]\nresult = (a, b)\n'),
    ('list_plus_new', 'a = [1]\nb = a\nb = b + [2]\nresult = (a, b)\n'),
    ('list_plus_equals_tuple', 'a = [1]\na += (2, 3)\nresult = a\n'),
    ('list_plus_equals_itself', 'a = [1, 2]\na += a\nresult = a\n'),
    ('tuple_plus_equals', 'a = (1,)\nb = a\nb += (2,)\nresult = (a, b)\n'),
    ('list_slice_copies', 'a = [1, 2]\nb = a[:]\nb.append(3)\nresult = (a, b)\n'),
    ('list_nested_shared', 'a = [1]\nb = [a, a]\na.append(2)\nresult = b\n'),
    ('list_inner_append', 'a = [[], []]\nb = a[0]\nb.append(5)\nresult = a\n'),
    ('list_in_tuple', 'a = [1]\nt = (a, 2)\na.append(3)\nresult = t\n'),
    ('list_slice_shares_inner', 'a = [[1], [2]]\nb = a[:1]\nc = b[0]\nc.append(9)\nresult = (a, b)\n'),
    ('list_append_is_none', 'a = []\nb = a.append(1)\nresult = (a, b)\n'),
    ('list_append_list', 'a = [1]\na.append([2, 3])\na.append((4,))\nresult = a\n'),
    ('list_of_function', 'a = [1]\ndef f():\n    return a\nb = f()\nb.append(2)\nresult = a\n'),
    ('list_default_argument', 'a = []\ndef f(x, to=a):\n    to.append(x)\nf(1)\nf(2)\nresult = a\n'),
    ('array_from_list_copies', 'a = [1.5, 2]\nb = np.array(a)\na.append(3)\nresult = b\n'),
    # ---------------------------------------------------------------- += and the like
    ('augmented_numbers', 'a = 7\na += 1\nb = a\na -= 2.5\nc = a\na *= 2\nd = a\na /= 4\nresult = [b, c, d, a]\n'),
    ('augmented_others', 'a = 7\na **= 2\nb = a\na //= 4\nc = a\na %= 5\nresult = [b, c, a]\n'),
    ('augmented_whole_right_side', 'a = 10\na -= 2 + 3\nb = 2\nb *= 3 + 4\nresult = (a, b)\n'),
    ('augmented_logic', 'a = 6\na &= 3\nb = 6\nb |= 1\nresult = (a, b)\n'),
    ('augmented_in_loop', 's = 0\nfor i in range(5):\n    s += i*i\nresult = s\n'),
    ('augmented_copies_number', 'a = 1\nb = a\nb += 1\nresult = (a, b)\n'),
    ('augmented_array', 'a = np.array([1.5, 2])\na += 1\na *= [2, 3]\nresult = a\n'),
    ('augmented_number_by_array', 'a = 2\na *= np.array([1.5, 2])\nresult = a\n'),
    ('augmented_list_by_array', 'a = [1.5, 2]\na += np.array([10, 20])\nresult = a\n'),
    ('augmented_local', 'def f(a):\n    a += 1\n    return a\na = 5\nresult = (f(1), a)\n'),
    ('augmented_condition', 'a = 1 > 2\na += 1\na += True\nresult = a\n'),
    # ---------------------------------------------------------------- if
    ('if_chain', 'r = []\nfor x in [0, 1, 2, 3]:\n    if x == 0:\n        r.append(10)\n    elif x == 1:\n        r.append(11)\n    elif x > 2:\n        r.append(12)\n    else:\n        r.append(13)\nresult = r\n'),
    ('if_dangling_else', 'r = []\nfor a in (0, 1):\n    for b in (0, 1):\n        if a:\n            if b:\n                r.append(1)\n        else:\n            r.append(2)\nresult = r\n'),
    ('if_truth', 'r = []\nfor v in [0, 1, -1, 0.0, 0.5, [], [0], (), (0,), None, True, False]:\n    if v:\n        r.append(1)\n    else:\n        r.append(0)\nresult = r\n'),
    ('if_not_none', 'def f(a=None):\n    if a is None:\n        a = 5\n    return a\nresult = (f(), f(0), f(None))\n'),
    ('if_one_line', 'a = 1\nif a: b = 2; c = 3\nelse: b = 4; c = 5\nresult = (b, c)\n'),
    ('if_array_element', 'a = np.array([1.5, 0])\nresult = [1 if a[0] else 2, 1 if a[1] else 2, 1 if a[0] > 1 and a[1] < 1 else 2]\n'),
    ('open_text_true', "r = 0\nif 'text':\n    r = 1\nif '':\n    r = 2\nresult = r\n"),
    # ---------------------------------------------------------------- order and number of evaluations
    ('order_operands', 'n = []\ndef v(x):\n    n.append(x)\n    return x\na = v(1) + v(2)*v(3) - v(4)**v(2)\nresult = (a, n)\n'),
    ('order_chain_middle_once', 'n = []\ndef v(x):\n    n.append(x)\n    return x\na = v(1) < v(2) < v(3)\nb = v(5) < v(4) < v(6)\nresult = (a, b, n)\n'),
    ('order_conditional', 'n = []\ndef v(x):\n    n.append(x)\n    return x\na = v(1) if v(0) else v(2)\nresult = (a, n)\n'),
    ('order_and_or', 'n = []\ndef v(x):\n    n.append(x)\n    return x\na = v(0) and v(1) or v(2) or v(3)\nresult = (a, n)\n'),
    ('order_tuple_and_index', 'n = []\ndef v(x):\n    n.append(x)\n    return x\na = [v(3), v(4)][v(1)] + (v(5), v(6))[v(0)]\nresult = (a, n)\n'),
    ('order_comprehension', 'n = []\ndef v(x):\n    n.append(x)\n    return x\na = [v(i + 10) for i in [v(1), v(2)] if v(i) > 1]\nresult = (a, n)\n'),
    # ---------------------------------------------------------------- generators
    ('generator_sum', 'k = [1, 2, 3]\nresult = (sum(x*2 for x in k), max(x % 3 for x in k), min(x*y for x in k for y in k if x != y))\n'),
    ('generator_over_lines', 'result = sum(\n    i*j\n    for i in range(3)\n    for j in range(3)\n    if i < j\n)\n'),
    # ---------------------------------------------------------------- tokens and layout
    ('layout_semicolons', 'a = 1; b = 2;\nc = 3 ;d=4\nresult = [a, b, c, d]\n'),
    ('layout_no_last_line_end', 'result = 1 + 1'),
    ('layout_comment_at_end', 'result = 2 # the end'),
    ('layout_crlf', 'a = 1\r\nif a:\r\n    b = 2\r\n\r\n    c = 3 + \\\r\n        4\r\nresult = (b, c)\r\n'),
    ('layout_tabs', 'def f(x):\n\tif x:\n\t\treturn 1\n\treturn 2\nresult = (f(0), f(1))\n'),
    ('layout_tabs_then_spaces', 'def f(x):\n\tif x:\n\t    return 1\n\treturn 2\nresult = (f(0), f(1))\n'),
    ('layout_uneven', 'r = []\nif 1:\n  r.append(1)\n  if 1:\n         r.append(2)\n         if 1:\n          r.append(3)\n  r.append(4)\nif 1:\n        r.append(5)\nresult = r\n'),
    ('layout_leave_two_levels', 'r = []\nfor i in range(2):\n    for j in range(2):\n        if i == j:\n            r.append((i, j))\nr.append(9)\nresult = r\n'),
    ('layout_blank_lines', '\n\n  \n\t\na = 1\n\nif a:\n\n    b = 2\n   \n    c = 3\n\n\nresult = b + c\n\n'),
    ('layout_comments', '# first\na = 1  # one\nif a:  # why\n# at the edge\n        # deep\n    b = 2\n  # between\n    b = b + 1\n    # after\nelse:\n    b = 5\n#result = 0\nresult = b\n'),
    ('layout_comment_first_in_block', 'def f():\n                # far\n  # near\n    return 3\nresult = f()\n'),
    ('layout_brackets_ignore_indent', 'def f():\n    a = [1,\n2,\n            3]\n    b = (a[\n0]\n+ 1)\n    return b\nresult = f()\n'),
    ('layout_backslash', 'a = 1 + \\\n2 + \\\n        3\nif a == 6 and \\\n   a > 5:\n    a = 7\nresult = a\n'),
    ('layout_text_with_escapes', "r = 0\n'a \\' quote and a # sign'\n\"it's\"\nr = 1\nresult = r\n"),
    ('layout_text_over_lines', 'a = 1\n"""\na = 2\nif a:\n        x\n"""\n\'\'\'"" \' " \'\'\'\nresult = a\n'),
    ('layout_other_letters', '# \u00e9\u00e8 \u4e2d\u6587 \U0001f600\na = 2\n"""gr\u00f6\u00dfer"""\nresult = a\n'),
    ('layout_import', 'import numpy as np\nresult = np.sqrt(4)\n'),
    ('layout_expression_lines', '1 + 1\n[2]\na = 3\na\nresult = a\n'),
    ('layout_names', '_a1 = 1\nA = 2\na = 3\nif_ = 4\nformat_x = 5\nnotes = 6\nTrue_ = 7\nresult = [_a1, A, a, if_, format_x, notes, True_]\n'),
    ('layout_no_spaces', 'a=[1,2,3]\nb=a[0]+a[1]*2 if(a[2]>1)else(0)\nresult=b,-b\n'),
    ('layout_for_one_line', 'r = []\nfor i in range(3): r.append(i); r.append(-i)\nresult = r\n'),
    ('layout_suite_ends_with_semicolon', 'r = 0\nif 1: r = 1;\nresult = r\n'),
    # ---------------------------------------------------------------- larger ones
    ('program_curve', 'def curve(pts, n):\n    out = []\n    m = len(pts)\n    for i in range(m - 1):\n        a, b, c, d = pts[max(i-1, 0)], pts[i], pts[i+1], pts[min(i+2, m-1)]\n        for j in range(n):\n            t = j/n\n            out.append(tuple_of(a, b, c, d, t))\n    out.append(pts[m-1])\n    return out\ndef tuple_of(a, b, c, d, t):\n    q = []\n    for k in range(2):\n        q.append(0.5*(2*b[k] + (c[k]-a[k])*t + (2*a[k]-5*b[k]+4*c[k]-d[k])*t*t + (3*b[k]-a[k]-3*c[k]+d[k])*t*t*t))\n    return (q[0], q[1])\nresult = curve([(0, 0), (1, 2), (3, 1.5), (4, 4)], 3)\n'),
    ('program_polar', 'def polar(r, heading, z=0):\n    h = np.radians(heading)\n    return np.array([r*np.sin(h), r*np.cos(h), z])\npts = [polar(10 + i, 30*i, z=i/2) for i in range(4)]\nmid = np.mean(pts, axis=0)\nresult = (pts, mid, np.max(np.linalg.norm(np.array(pts) - mid, axis=1)))\n'),
    ('program_primes', 'p = []\nfor n in range(2, 60):\n    ok = True\n    for q in p:\n        if q*q <= n and n % q == 0:\n            ok = False\n    if ok:\n        p.append(n)\nresult = p\n'),
    ('program_rotation', 'def rot(d):\n    c, s = np.cos(np.radians(d)), np.sin(np.radians(d))\n    return np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])\nresult = rot(30) @ rot(40) @ np.array([1.0, 2, 3])\n'),
    ('program_bisection', 'def f(x):\n    return x**3 - 2*x - 5\na, b = 2, 3\nfor i in range(40):\n    m = (a + b)/2\n    if f(m) > 0:\n        b = m\n    else:\n        a = m\nresult = m\n'),
    ('program_spiral', 'pts, radii = [], []\nfor i in range(8):\n    s = 1.7**(-i/3)\n    a = np.radians(-30 - 45*i)\n    pts.append((s*np.cos(a), s*np.sin(a), 1 - s))\n    radii.append(max(0.1, 0.4*s))\nresult = (pts, radii)\n'),
    ('program_select', 'data = [(\'a\', 3, (1, 2)), (\'b\', 5, (3, 4)), (\'c\', 4, (5, 6))]\nbest = None\nfor name, score, at in data:\n    if best is None or score > best[1]:\n        best = (at, score)\nresult = best\n'),
    # ---------------------------------------------------------------- found by the review of the finished reader
    ('return_calls_in_list', 'def f(x):\n    return x*x\ndef g(l):\n    return [f(x) for x in l]\nresult = g([1, 2, 3])\n'),
    ('return_calls_in_condition', 'def f(x):\n    return x*x\ndef g(l):\n    return [i for i in l if f(i) > 2]\nresult = g([1, 2, 3])\n'),
    ('return_calls_in_inner_list', 'def f(x):\n    return x*x\ndef g(l):\n    return [[f(x), 1] for x in l]\nresult = g([1, 2, 3])\n'),
    ('return_calls_in_two_clauses', 'def f(x):\n    return [x, x + 1]\ndef g(l):\n    return [f(y)[0] + z for y in l for z in f(y)]\nresult = g([1, 2, 3])\n'),
    ('return_calls_everywhere', 'def f(x):\n    return x + 1\ndef g(x):\n    return (f(x), [f(f(x)), f(x)*f(2)], f(x) if f(x) > 2 else -f(x), max(f(x), f(1)), 1 < f(x) < f(5), f(x) and f(3), [f(0), f(1)][f(-1)])\nresult = (g(0), g(3))\n'),
    ('return_nothing_after_call', 'def f(x):\n    return x + 1\ndef g(x):\n    f(x)\n    return\ndef h(x):\n    f(x)\nresult = (g(1) is None, h(1) is None)\n'),
    ('whole_generator', 'seed = 42\nr = []\nfor i in range(40):\n    seed = (seed*1103515245 + 12345) % 2147483648\n    r.append(seed)\nresult = (r, [s % 4 for s in r], [s/2147483648 for s in r])\n'),
    ('whole_generator_bits', 'seed = 7\nr = []\nfor i in range(20):\n    seed = (seed*1103515245 + 12345) & 2147483647\n    r.append(seed // 65536 % 100)\nresult = r\n'),
    ('whole_large', 'a = 9007199254740993\nb = 9223372036854775807\nresult = [a, a + 1, a - 1, -a, a*1000, a // 3, a % 1000, -a // 1000, -a % 1000, a // -1000, a % -1000, b, -b, b - 1, b // 2, b % 10, b & 255, 3**39, (-3)**39, 2**62, 1**100, (-1)**101, 0**70]\n'),
    ('whole_large_compared', 'a = 9007199254740993\nb = a - 1\nresult = [a == b, a != b, a > b, a >= b, a < b, a <= b, (a, 1) == (b, 1), (a, 1) > (b, 1), max(a, b), min(a, b), abs(-a), int(a), int(-1e17), sum([a, 1, 1]), a if a else 0]\n'),
    # ---------------------------------------------------------------- not settled by the plan
    ('open_compare_texts', "r = []\nfor k in ['round', 'flat']:\n    if k == 'round':\n        r.append(1)\n    else:\n        r.append(2)\nresult = r\n"),
    ('open_list_plus_equals_range', 'a = [9]\na += range(3)\nresult = a\n'),
    ('open_for_else', 'a = 0\nfor i in [1, 2]:\n    a = a + i\nelse:\n    a = a + 50\nresult = a\n'),
    ('open_annotated_name', 'a: int = 3\nresult = a\n'),
]
