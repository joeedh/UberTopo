"""Small programs with sdf(p). make_point_rules.py calculates them at 50 points each.

EXPRESSIONS: one case for each line, returned by an sdf that has x, y and z. PROGRAMS: (name, text). BEYOND: (name, text,
other text): the plan allows the text, but neither the prototype nor NumPy can run it, so the other text gives the value.
FOLLOWS_PROTOTYPE names the cases that the prototype and NumPy calculate differently, with the rule of the plan that decides.
A name that begins with open_ marks a form that the plan neither allows nor refuses."""

EXPRESSIONS = {
    'operator': r"""
x + y
x - y*z
x*y*z
x/(abs(y) + 1)
2/(3 + x*x)
-x + 3
+x - -y
x + 0
0*x + y
x - (y - z)
1 - x
(x + y)*(x - y)
""",
    'floor_division_and_mod': r"""
x // 1
x // 0.7 + 0.1*y
x // -0.7
5 // (abs(x) + 1) + 0.1*y
x // (abs(y) + 0.5) + z
x % 1
x % 0.7
x % -0.7
x % 2 - 1
-x % 1.5
np.mod(x, 0.9)
np.mod(x, -0.9) + y
np.mod(np.arctan2(y, x) + 0.3, 0.6) - 0.3
np.mod(p, 1.5)[:,1] + x
np.sum(p % np.array([1, 0.7, -2]), axis=1)
""",
    'power': r"""
x**2
x**3
x**4
x**6
x**7
x**1
x**0 + x
x**2.0
x**-1.0
(abs(x) + 1)**-1
(abs(x) + 0.5)**-2
x**-3
-x**2
(-x)**3
2*x**2*y
(x/3)**9
(1 + 0.001*x)**1000
(0.98 + 0.001*x)**500
abs(x)**0.5
abs(x)**2.5
abs(x)**0.25
abs(x)**0.1
(x*x + 0.1)**-0.5
(abs(x) + 0.2)**-2.5
(abs(x) + 0.2)**-0.25
(x + 4)**2.7
(abs(x/2)**2.5 + abs(y/3)**2.5 + abs(z)**2.5)**0.4 - 1
np.sum(p**2, axis=1)
np.sum(p**3, axis=1)
np.sum(np.abs(p)**1.5, axis=1)
(x**2 + y**2)**0.5 - 1
""",
    'function': r"""
np.sin(x)
np.cos(2*x + y)
np.tan(x/3)
np.arcsin(x/4)
np.arccos(x/4)
np.arcsin(np.sin(x)*0.999) + y
np.arccos(z/np.sqrt(x*x + y*y + z*z + 0.01))
np.arctan2(y, x)
np.arctan2(x, y)
np.arctan2(y, 2) + np.arctan2(1, x)
np.arctan2(np.hypot(x, y), z)
np.sqrt(x*x + 1)
np.sqrt(abs(x))
np.abs(x) - 1
abs(y - x)
np.exp(-x*x)
np.exp(x)
np.log(x + 4)
np.log(x*x + 0.01)
np.floor(x) + 0.1*y
np.floor(x + 0.5)
np.ceil(x) + 0.1*y
np.ceil(-2.5*x)
np.sign(x)*y
np.sign(x)*abs(x)
np.sign(np.floor(x)) + y
np.hypot(x, y)
np.hypot(x, 2)
np.hypot(3, y) + x
np.minimum(x, y)
np.maximum(x, 0.5)
np.minimum(np.maximum(x, -1), 1) + y
np.clip(x, -1, 1)
np.clip(x, -1, y*y)
np.clip(x, y, y + 1)
np.clip(x, 1, -1) + y
np.clip(0.5, x, y + 4) + z
np.interp(x, [-1, 1], [0, 3])
np.interp(x, [-2, -0.5, 0.1, 1.5], [1, -2, 0.5, 0.25])
np.interp(y*z, [-3, -2, -1, 0, 1, 2, 3], [0, 1, 0, 2, 0, 3, 0]) + x
np.interp(x, [-1, 0, 1], [2, 2, 2]) + y
np.sum(np.interp(p, [-1, 0.5, 2], [1, 0, 4]), axis=1)
np.hypot(x, y) - np.interp(z, [i/4 for i in range(-8, 9)], [1 + 0.1*i*i for i in range(-8, 9)])
np.radians(x)
np.degrees(x)
np.radians(90*x + 10) - 1
np.where(x > 0, x, y)
np.where(x > 0, 2, y)
np.where(y > x, 1.5, -2) + z
np.where(x*x + y*y < 9, np.sqrt(9 - x*x - y*y), 0) + 0.1*x
np.where(x > 0, np.log(x), y)
np.where(x > 0, np.where(y > 0, x, y), z)
np.log(np.exp(x) + np.exp(y))
""",
    'condition': r"""
np.where(x < y, x, z)
np.where(x <= y, x, z)
np.where(x > y, x, z)
np.where(x >= y, x, z)
np.where(np.floor(x) == 0, y, z)
np.where(np.floor(x) != 0, y, z)
np.where(np.floor(x) == np.floor(y), z, z + 5)
np.where(x == 0.5, 7, y)
np.where((x > 0) & (y > 0), x, z)
np.where((x > 0) | (y > 0), x, z)
np.where(~(x > 0), x, z)
np.where(~((x > 0) & (y > 0)) | (z > 1), x, y + 9)
np.where((x > 0) == (y > 0), x, z)
np.where((x > 0) != (y > 0), x, z)
np.where((x > 0) < (y > 0), x, z)
np.where((x > 0) >= (y > 0), x, z)
np.where((x > 0) & (y > 0) & (z > 0), 1, 2) + x
np.where((x > 0) | (y > 0) & (z > 0), 1, 2) + x
np.where(np.floor(x), y, z)
np.where(np.maximum(x, 0), y, z)
np.where(np.floor(x) + 1, 1, 2) + x
np.where(x*(y > 0), 1, 2) + z
np.where(np.sin(x) > np.cos(y), x, y)
(x > 0)*y
y*(x > 0) + x*(y > 0)
(x > 0)*2 + z
(x > 0) + z
1 - (x > 0) + z
(x > 0)/2 + z
2.5*(x > 0)*(y > 0) + z
(x > 0)*(y > 0) + z
((x > 0) + (y > 0))*1 + z
(x > 0) + (y > 0) + z
z + (x > 0) + (y > 0)
(x > 0) + (y > 0) + (z > 0) + x
0 + (x > 0) + (y > 0) + z
1*(x > 0) + 1*(y > 0) + z
((x > 0) + (y > 0) + (z > 0) + 0.0)*x
(x > 0)*1.5 + (y > 0)*2.5 + (z > 0)*4
(1 + (x > 0))*z
(1 + (x > 0))**2*z
np.where((x > 0)*(y > 0), 1, 2) + z
np.where((x > 0) + (y > 0), 1, 2) + z
np.maximum(x > 0, y > 0) + (z > 0) + 0.1*x
np.where(x > 0, y > 0, z > 0) + (y > 0) + 0.1*x
np.where((x > 0)*1.0 > 0.5, x, y)
np.minimum((x > 0)*1.0, z)
np.maximum(x > 0, z)
np.minimum(x > 0, 0.5) + z
np.clip((x > 0)*z, -1, 1) + y
np.where(x > 0, y > 0, z)
np.where(x > 0, y > 0, z > 0) + 0.5*x
np.where(np.where(x > 0, y > 0, z > 0), x, z)
(x > 0)*(x < 1)*(y + 2)
np.sum(p > 0, axis=1) + 0.1*x
np.sum((p > 0)*p, axis=1)
np.mean(p > 0, axis=1)*x
np.linalg.norm(p > 0, axis=1) + z
np.sqrt(2*(x > 0))*z
np.sum(np.where(p > 0, p, 0), axis=1)
np.sum(np.where((p > -1) & (p < 1), p, 2), axis=1)
np.where((p > 0)[:,1], x, z)
np.sum([x > 0, y > 0], axis=0) + z
np.sum([x > 0, y > 0, z > 0], axis=0)*x
np.mean([x > 0, y > 0], axis=0) + z
np.sum(np.stack([x > 0, y > 0, z], axis=1), axis=1)
np.max(np.stack([x > 0, y > 0, z], axis=1), axis=1)
np.max([x > 0, y > 0], axis=0)*x
np.min([(x > 0)*1.0, y], axis=0)
np.min([x > 0, y > 0], axis=0)*x
""",
    'known_condition': r"""
np.where(1 < 2, x, y)
np.where(1 > 2, x, y)
np.where((x > 0) & (1 < 2), x, y)
np.where((1 < 2) & (x > 0), x, y)
np.where((x > 0) & (1 > 2), x, y) + z
np.where((x > 0) | (1 > 2), x, y)
np.where((x > 0) | (1 < 2), x, y) + z
np.where((x > 0) & True, x, y)
np.where(False | (x > 0), x, y)
np.where((x > 0)*(1 < 2), x, y)
np.where((1 > 2) + (x > 0), x, y)
np.where((x > 0) == True, x, y)
np.where((x > 0) == False, x, y)
np.where((x > 0) != (1 > 2), x, y)
np.where((x > 0) == 2, x, y) + z
np.where((x > 0) < 2, x, y)
np.where((x > 0) >= 0.5, x, y)
np.where((x > 0) & (y > 0) & (3 > 2) & (z > -1), x, y)
np.where(~(x > 0) | (1 > 2), x, y)
np.where(1, x, y)
np.where(0, x, y)
np.where(0.5, x, y)
(1 < 2)*x
(1 > 2)*x + y
x*(2 > 1) + (1 > 2)*y
x if 1 < 2 else y
(1 < 2) + (x > 0) + z
np.where(x > 0, 1 < 2, z)
0*(x > 0) + x
np.where(np.array([1, 0, 1]) > 0, p, 2*p)[:,1]
np.sum(p*(np.array([1, 0, 2]) > 0), axis=1)
np.where((p > 0) & (np.array([1, 0, 2]) > 0), p, -1)[:,2] + x
""",
    'indexing': r"""
p[:,0]
p[:, -1]
p[:, 1] + p[:, -3]
p[:,0:2][:,1]
np.linalg.norm(p[:,:2], axis=1)
np.linalg.norm(p[:, 1:], axis=1)
np.linalg.norm(p[:, ::2], axis=1)
p[:, ::-1][:,0]
p[:, -2:][:,0]
p[:, -100:2][:,1]
p[:, 2:0:-1][:,1]
np.linalg.norm(p[:,[0, 2]], axis=1)
p[:,[1]][:,0]
p[:,[0, 0, 1, 2]][:,3]
p[:,[-1, 1]][:,0]
p[:,0:1][:,0]
p[:,:][:,1]
p[:, 7//4]
x[:,None][:,0]
(x[:,None]*np.array([1, 2, 3]))[:,2]
np.sum(x[:,None]*p, axis=1)
np.sum(p*y[:,None], axis=1)
np.min(np.abs(x[:,None] - np.array([-2, 0, 1.5, 2.5])), axis=1)
np.min(np.abs(x[:,None] - np.array([-2, 0, 1.5])[None,:]), axis=1)
np.min(np.hypot(x[:,None] - np.array([-2, 0, 1.5])[None,:], y[:,None] - np.array([1, 2, -1])[None,:]), axis=1)
np.max(p[:,0:1] + p, axis=1)
np.max(p + p[:,[2]], axis=1)
""",
    'vector': r"""
np.linalg.norm(p, axis=1) - 1
np.linalg.norm(p, axis=-1) - 1
np.norm(p, axis=1) - 1
np.linalg.norm(p - np.array([1, 2, 0.5]), axis=1) - 1
np.linalg.norm(p - [1, 2, 0.5], axis=1)
np.linalg.norm((0, 0, 1) - p, axis=1)
np.linalg.norm(p*(1, 2, 0.5), axis=1)
np.linalg.norm(p/np.array([1, 2, 0.5]), axis=1)
np.linalg.norm(2*p + 1, axis=1)
np.linalg.norm(np.abs(p) - 1, axis=1)
np.linalg.norm(np.maximum(np.abs(p) - np.array([1, 0.5, 2]), 0), axis=1)
np.linalg.norm(np.minimum(p, 0.5), axis=1)
np.linalg.norm(np.clip(p, -1, 1) - p, axis=1)
np.linalg.norm(np.clip(p, (-1, -2, 0), (1, 1, 0.5)) - p, axis=1)
np.linalg.norm(np.stack([x, y], axis=1), axis=1)
np.linalg.norm(np.stack([x, y, z, x + y], axis=1), axis=1)
np.linalg.norm(np.stack([x, y, z, x + y, x*y], axis=1), axis=1) - 2
np.linalg.norm(p[:,[0, 1, 2, 0, 1, 2]], axis=1)
np.linalg.norm(x[:,None], axis=1)
np.sum(p, axis=1)
np.sum(p*p, axis=1)
np.sum(p*np.array([1, 2, 3]), axis=1)
np.sum(p*np.array([1, 2, 3]), axis=-1)
np.min(p, axis=1)
np.max(p, axis=1)
np.max(np.abs(p) - np.array([1, 0.5, 2]), axis=1)
np.mean(p, axis=1)
np.mean(p**2, axis=1) - 1
np.min([x, y, z], axis=0)
np.max([x, y, z], axis=0)
np.sum([x, y, z], axis=0)
np.mean([x, y, z], axis=0)
np.min((x, y, z), 0)
np.min([x*i + y for i in range(-2, 3)], axis=0)
np.min(np.array([x, y, z]), axis=0)
np.max(np.stack([x, y, z], axis=0), axis=0)
np.min(np.stack([x, y, z], axis=1), axis=1)
np.max(np.stack([x, y, z], axis=-1), axis=-1)
np.stack([x, y], 1)[:,1]
np.stack([z], axis=1)[:,0]
np.array([x, y, z])[1]
np.stack([x, y, z])[2]
np.array([x, 2*y])[-1]
np.linalg.norm(np.array(p), axis=1)
p @ np.array([1, 2, 3])
p @ np.array([1, 2, 3])/np.linalg.norm([1, 2, 3]) - 1
(p @ np.array([[1, 2, 0], [0, 1, 0.5], [3, 0, 1]]))[:,1]
np.linalg.norm(p @ np.array([[1, 2], [0, 1], [3, 0.5]]), axis=1)
np.linalg.norm(p[:,:2] @ np.array([[0.8, 0.6], [-0.6, 0.8]]) - 1, axis=1)
p[:,:2] @ np.array([1.5, -2])
np.dot(p, np.array([1, 2, 3]))
np.dot(p, [1, 2, 3])
np.dot(p - (1, 0, 0), (0, 0.6, 0.8))
np.linalg.norm(np.dot(p, [[1, 2, 0], [0, 1, 0.5], [3, 0, 1]]), axis=1)
np.linalg.norm(np.cross(p, [1, 2, 3]), axis=1)
np.linalg.norm(np.cross(np.array([0, 0, 1]), p), axis=1)
np.cross(p, [1, 2, 3])[:,1]
np.cross([1, 2, 3], p)[:,0]
np.cross(p - (1, 0, 0), p - (0, 1, 0))[:,2]
np.linalg.norm(np.cross(p - (1, 0, 0), p - (0, 1, 2)), axis=1)/np.linalg.norm(np.array([1, -1, -2]))
np.linalg.norm(np.stack([x, y], axis=1)*2 - (1, 0.5), axis=1)
np.linalg.norm(np.minimum(p, p[:,[1, 2, 0]]), axis=1)
np.linalg.norm(np.hypot(p, 1), axis=1)
np.sum(np.sin(p), axis=1)
np.sum(np.cos(p*(1, 2, 3)) + np.exp(-p*p), axis=1)
np.sum(np.floor(p), axis=1) + 0.1*x
np.sum(np.sign(p)*p*p, axis=1)
np.sum(np.arctan2(p, (1, 2, 3)), axis=1)
np.sum(1/(p*p + 1), axis=1)
np.sum((1, 2, 3)/(p*p + 1), axis=1)
np.sum(np.log(p + (4, 5, 6)), axis=1)
np.sum(np.radians(p), axis=1) + np.sum(np.degrees(p), axis=1)
np.sum(np.where(x[:,None] > 0, p, -p), axis=1)
np.sum(np.where(x[:,None] > 0, p, (1, 2, 3)), axis=1)
np.sum(np.where(p > (0, 1, -1), p, 0), axis=1)
""",
    'shape': r"""
sphere(p, 1.5)
ellipsoid(p, 2, 1.5, 1)
ellipsoid(p, 1, 2.5, 0.6)
ellipsoid(p, 1.2, 0.7, 2)
ellipsoid(p, 2, 2, 0.5)
ellipsoid(p, a=2, c=1, b=1.5)
box(p, 2, 3, 1)
box(p, 2, 3, 1, round=0.2)
box(p, 2, 3, 1, chamfer=0.3)
box(p, 2, 3, 1, 0.2, 0.3)
box(p, 2, 3, 1, chamfer=0.3, round=0.1)
box(p, sx=2, sy=3, sz=1)
box(p, 2, 3, 0)
box(p, 2, 2, 2, round=1)
cylinder(p, 1.2, 2)
cylinder(p, 1.2, 2, round=0.3)
cylinder(p, 1.2, 2, chamfer=0.4)
cylinder(p, 1.2, 2, 0.1, 0.4)
cylinder(p, h=2, r=1.2)
cylinder(p, 2, 0)
cone(p, (0, 0, -1), (0.5, 1, 2), 1, 0.4)
cone(p, (0, 0, -1), (0.5, 1, 2), 0.4, 1)
cone(p, (0, 0, -1), (0.5, 1, 2), 0.7, 0.7)
cone(p, (0, 0, 0), (0.1, 0, 0), 1, 0.4)
cone(p, (0, 0, 0), (0.1, 0, 0), 0.4, 1)
cone(p, (1, 1, 1), (1, 1, 1), 0.5, 0.5)
cone(p, np.array([1, 0, 0]), np.array([-1, 0, 2.0]), 0.5, 0)
cone(p, a=(0, 0, -1), b=(0, 0, 1), ra=1, rb=0.5)
sweep(p, [(-2, 0, 0), (0, 1, 0), (2, 0, 1)], [0.5, 0.3, 0.6])
sweep(p, [(-2, 0, 0), (2, 0, 1)], [0.5, 0.3])
sweep(p, ((-2, 0, 0), (0, 1, 0), (0, 1, 2), (2, 0, 1)), (0.5, 0.3, 0.6, 0))
sweep(p, [np.array([i - 2, np.sin(i), i/3]) for i in range(5)], [0.2 + 0.1*i for i in range(5)])
sweep(p, np.array([[-2, 0, 0], [0, 1, 0], [2, 0, 1]]), np.array([0.5, 0.3, 0.6]))
sweep(p, points=[(-2, 0, 0), (0, 1, 0)], radii=[0.5, 0.3])
extrude(p, [(-1, -1), (2, -1), (0, 2)], 1.5)
extrude(p, [(0, 2), (2, -1), (-1, -1)], 1.5)
extrude(p, [(-2, -2), (2, -2), (2, 2), (1, 2), (1, -1), (-1, -1), (-1, 2), (-2, 2)], 1)
extrude(p, np.array([[-1, -1], [2, -1], [0, 2]]), 1.5)
extrude(p, [(np.cos(np.radians(a)), 2*np.sin(np.radians(a))) for a in range(5, 365, 30)], h=2)
extrude(p, outline=[(-1, -1), (2, -1), (0, 2)], h=0)
""",
    'position': r"""
sphere(move(p, (1, 0.5, -1)), 1)
sphere(move(p, [1, 0.5, -1]), 1)
sphere(move(p, np.array([1, 0.5, -1])), 1)
sphere(move(p, by=(1, 0, 0)), 1)
move(p, (1, 2, 3))[:,1]
box(move(move(p, (1, 0, 0)), (0, 1, 0)), 1, 2, 3)
box(turn(p, 'x', 30), 1, 2, 3)
box(turn(p, 'z', 30), 1, 2, 3)
box(turn(p, 'z', -400), 1, 2, 3)
box(turn(p, (1, 2, 3), 50), 1, 2, 3)
box(turn(p, np.array([0, 1, 1]), -75), 1, 2, 3)
box(turn(p, [0, 0, -2], 20), 1, 2, 3)
box(turn(p, axis='x', degrees=30), 1, 2, 3)
turn(p, 'z', 90)[:,0] + 3
box(turn(move(p, (1, 0, 0)), 'z', 30), 1, 2, 3)
box(move(turn(p, 'z', 30), (1, 0, 0)), 1, 2, 3)
cone(mirror(p, 'x'), (0, 0, 0), (1, 1, 1), 0.5, 0.2)
cone(mirror(p, 'y'), (0, 0, 0), (1, 1, 1), 0.5, 0.2)
cone(mirror(p, axis='z'), (0, 0, 0), (1, 1, 1), 0.5, 0.2)
mirror(mirror(p, 'x'), 'z')[:,2]
box(mirror(turn(move(p, (1, 0.5, 0)), 'x', 40), 'y'), 1, 2, 3)
box(p*2, 1, 2, 3)/2
box(np.abs(p) - 1, 1, 0.5, 0.7)
box(np.stack([x, y, 0*z], axis=1), 2, 1, 1)
box(np.stack([x, y, 0.2], axis=1), 2, 1, 1)
box(p[:,[2, 0, 1]], 1, 2, 3)
box(np.stack([np.abs(x), z, y], axis=1) - (1, 0, 0), 1, 2, 0.5)
""",
    'joint': r"""
union(sphere(p, 1), box(p, 3, 1, 1))
union(sphere(p, 1), x, y + 1, z + 2)
union(x)
union(*[sphere(move(p, (i, 0, 0)), 0.5) for i in range(3)])
intersect(sphere(p, 1.5), box(p, 3, 1, 1))
cut(sphere(p, 1.5), box(p, 3, 1, 1))
cut(d=sphere(p, 1.5), tool=x)
smooth_union(sphere(p, 1), box(p, 3, 1, 1), 0.4)
smooth_union(x, y, 1.5)
smooth_union(x, y, 0)
smooth_union(a=x, b=y, k=2)
smooth_union(x, y, abs(z))
smooth_union(x, 0.5, 1.5)
smooth_union(1e9, x, 1.5)
smooth_union(-1, x, 2)
smooth_cut(sphere(p, 1.5), box(p, 3, 1, 1), 0.3)
smooth_cut(x, y, 0)
smooth_cut(x, 0.5, 1.5)
smooth_cut(0.5, x, 1.5)
smooth_cut(d=x, tool=y, k=1 + 0.1*z)
cut(x, 0.5)
cut(0.5, x)
fade(p, (1, 0, 0), 2, 0.5)
fade(p, point=np.array([1, 0, 0]), k=1.5, radius=0)
smooth_union(cone(p, (0, 0, -2), (0, 0, 2), 0.6, 0.5), cone(p, (0, 0, 0), (2, 0, 1), 0.4, 0.2), fade(p, (0.4, 0, 0.2), 0.5, 0.6))
smooth_cut(x, y, fade(p, (0, 0, 0), 1, 0.5))
-union(-sphere(p, 1), -box(p, 3, 1, 1))
np.maximum(sphere(p, 1.5), -p[:,2])
abs(sphere(p, 1.5)) - 0.1
sphere(p, 1.5) + 0.1*np.sin(5*x)*np.sin(5*y)*np.sin(5*z)
0.8*sphere(p, 1.5)
""",
}

HEAD = 'def sdf(p):\n    x, y, z = p[:,0], p[:,1], p[:,2]\n'

PROGRAMS = [
    ('chain_between', HEAD + '    return np.where(0 < x < 1.5, y, z)\n'),
    ('chain_three', HEAD + '    return np.where(-2 < x <= y < 2, y, z)\n'),
    ('chain_known_part', HEAD + '    return np.where(0 < 1 < x, y, z) + np.where(x > 0 > -1, 1, 2)\n'),
    ('not_of_a_number', HEAD + '    return np.where(~np.floor(x), y, z)\n'),
    ('not_of_a_decimal', HEAD + '    return np.where(~np.maximum(x, 0), y, z)\n'),
    ('stack_with_number', HEAD + '    return np.linalg.norm(np.stack([x, 1, z], axis=1), axis=1)\n'),
    ('stack_with_condition_and_number', HEAD + '    return np.sum(np.stack([x > 0, 1, z], axis=1), axis=1)\n'),
    ('stack_number_first', HEAD + '    return np.max(np.stack([0.5, x, y > 0], axis=-1), axis=1)\n'),
    ('open_move_by_points', HEAD + '    return box(move(p, np.stack([0.2*z*z, 0*x, 0*x], axis=1)), 1, 2, 3)\n'),
    ('open_columns_by_tuple', HEAD + '    return np.linalg.norm(p[:, (0, 2)], axis=1)\n'),
    ('open_stack_down_with_number', HEAD + '    return np.max(np.stack([0.5, x, y]), axis=0)\n'),
    ('library_name_as_value', 'def sdf(p):\n    box = globe(p)\n    sphere = box - 1\n    return sphere\ndef globe(p):\n    return sphere(p, 1)\n'),
    ('library_name_as_own_value', 'def sdf(p):\n    box = box(p, 1, 2, 3)\n    return box + 1\n'),
    ('library_name_as_function', 'def sphere(p, r):\n    return np.linalg.norm(p, axis=1)*2 - r\ndef sdf(p):\n    return sphere(p, 1)\n'),
    ('loop_of_unions', 'def sdf(p):\n    d = sphere(p, 0.5)\n    for i in range(5):\n        a = np.radians(72*i)\n        d = union(d, sphere(move(p, (2*np.cos(a), 2*np.sin(a), 0)), 0.4))\n    return d\n'),
    ('loop_by_plus_equals', HEAD + '    d = 0\n    for k in (1, 2, 4):\n        d += np.sin(k*x)/k\n        d -= np.cos(k*y)/k\n    return d\n'),
    ('loop_by_other_updates', HEAD + '    a = x + 0\n    a *= y\n    a /= 2\n    a **= 2\n    a %= 1.5\n    return a\n'),
    ('loop_first_or_union', 'def sdf(p):\n    d = None\n    for i in range(3):\n        s = sphere(move(p, (i, 0, i/2)), 0.6)\n        if i == 0:\n            d = s\n        else:\n            d = smooth_union(d, s, 0.3)\n    return d\n'),
    ('list_of_distances', 'def sdf(p):\n    parts = []\n    for r, (a, b) in zip([0.5, 0.7], [(1, 0), (-1, 0.5)]):\n        parts.append(sphere(move(p, (a, b, 0)), r))\n    return np.min(parts, axis=0) + 0.1*parts[-1]\n'),
    ('list_joined_by_star', 'def sdf(p):\n    parts = [cylinder(turn(p, a, 90), 0.4, 3) for a in (\'x\', \'y\', \'z\')]\n    return cut(sphere(p, 1.2), union(*parts))\n'),
    ('axis_from_a_loop', 'def sdf(p):\n    d = sphere(p, 0.4)\n    for axis, turned, r in [(\'x\', 30, 0.2), (\'y\', -40, 0.3)]:\n        d = union(d, cylinder(turn(p, axis, turned), r, 4))\n        d = union(d, sphere(mirror(move(p, (1, 1, 0)), axis), r))\n    return d\n'),
    ('function_with_defaults', 'def peg(p, at=(0, 0, 0), r=0.5, h=2):\n    return cylinder(move(p, at), r, h, round=0.1)\ndef sdf(p):\n    return union(peg(p), peg(p, (1, 1, 0)), peg(p, h=4, r=0.2), peg(p, *[(-1, 0, 0), 0.3]))\n'),
    ('function_of_points', 'def twist(p, k):\n    a = k*p[:,2]\n    c, s = np.cos(a), np.sin(a)\n    return np.stack([c*p[:,0] - s*p[:,1], s*p[:,0] + c*p[:,1], p[:,2]], axis=1)\ndef sdf(p):\n    return box(twist(p, 0.4), 2, 1, 4)*0.8\n'),
    ('function_returns_two', 'def polar(p):\n    return np.hypot(p[:,0], p[:,1]), np.arctan2(p[:,1], p[:,0])\ndef sdf(p):\n    r, a = polar(p)\n    return r - 1.5 - 0.2*np.sin(6*a)\n'),
    ('smooth_union_loop_from_large_number', 'def sdf(p):\n    d = 1e9\n    for i in range(3):\n        d = smooth_union(d, sphere(move(p, (i, 0, 0)), 0.5), 0.2)\n    return d\n'),
    ('unpack_points', 'def sdf(p):\n    (x, y), z = (p[:,0], p[:,1]), p[:,2]\n    x, y = y, x\n    return x - 2*y + 3*z\n'),
    ('unpack_stacked', 'def sdf(p):\n    x, y, z = np.stack([p[:,0], p[:,1], p[:,2]], axis=0)\n    return x - 2*y + 3*z\n'),
    ('sectors', HEAD + '    s = 2*np.pi/5\n    a = np.mod(np.arctan2(y, x) + s/2, s) - s/2\n    r = np.hypot(x, y)\n    q = np.stack([r*np.cos(a), r*np.sin(a), z], axis=1)\n    return box(move(q, (1.5, 0, 0)), 1, 0.5, 0.4, round=0.1)\n'),
    ('superellipsoid', HEAD + '    n = 2.5\n    return (np.abs(x/2)**n + np.abs(y/1.5)**n + np.abs(z)**n)**(1/n) - 1\n'),
    ('turned_outline', HEAD + '    q = np.stack([np.hypot(x, y), z, 0*x + 5], axis=1)\n    return extrude(q, [(-0.3, -1), (1, -1), (0.6, 0), (1.2, 1.5), (-0.3, 1.5)], 10)\n'),
    ('points_from_known_vectors', 'def direction(a, b):\n    a, b = np.radians(a), np.radians(b)\n    return np.array([np.sin(a)*np.cos(b), np.cos(a)*np.cos(b), np.sin(b)])\ndef sdf(p):\n    a = np.array([0, 0, -1])\n    b = a + 1.2*direction(60, 30)\n    c = b + 0.8*direction(80, 60)\n    return sweep(p, [a, b, c], [0.5, 0.35, 0.2])\n'),
    ('top_level_values', 'R = [0.3*i for i in range(1, 4)]\nBEST = max(R)\nif BEST > 0.8:\n    H = 2\nelse:\n    H = 3\ndef sdf(p):\n    return union(sphere(p, R[1]), cylinder(p, R[0], 2*H)) + (BEST - 0.9)\n'),
    ('if_on_known', HEAD + '    d = x\n    for i in range(4):\n        if i % 2 == 0 and i > 0:\n            d = np.maximum(d, y - i)\n        elif i == 1:\n            d = np.minimum(d, z)\n        else:\n            d = d + 0.25*i\n    return d\n'),
    ('conditional_expression', HEAD + '    return sum_of([x if i % 2 else y*i for i in range(4)]) if len([1]) == 1 else z\ndef sum_of(l):\n    s = l[0]\n    for v in l[1:]:\n        s = s + v\n    return s\n'),
    ('open_known_and_or', HEAD + '    a = None or x\n    b = 0 or 2\n    return a + (1 and y)*b\n'),
    ('is_none', 'def limb(p, r, at=None):\n    if at is not None:\n        p = move(p, at)\n    return sphere(p, r)\ndef sdf(p):\n    return union(limb(p, 1), limb(p, 0.5, (1, 1, 1)))\n'),
    ('sum_of_a_list', HEAD + '    return sum([x, y*2, z]) + sum(i*x for i in range(3))\n'),
    ('sum_of_conditions', HEAD + '    return sum([x > 0, y > 0, z > 0]) + 0.1*x\n'),
    ('pi_alone', HEAD + '    return np.sin(pi*x/4) + 2*pi\n'),
    ('nested_function', 'def sdf(p):\n    r = 0.7\n    def ball(x, y):\n        return sphere(move(p, (x, y, 0)), r)\n    a = ball(0, 0)\n    r = 0.3\n    return union(a, ball(1, 1))\n'),
    ('loop_over_array', 'def sdf(p):\n    d = 1e3\n    for c in np.array([[1, 0, 0], [0, 1, 0.5]]):\n        d = np.minimum(d, np.linalg.norm(p - c, axis=1) - 0.5)\n    for a, b, c in np.array([[1, 0, 0], [0, 1, 0.5]]):\n        d = np.minimum(d, sphere(move(p, (-a, -b, c)), 0.4))\n    return d\n'),
    ('list_grows_shared', HEAD + '    a = [x]\n    b = a\n    b += [y]\n    b.append(z)\n    return a[1] + 2*a[2] + len(a)\n'),
    ('text_expressions', 'def sdf(p):\n    """The distance"""\n    \'nothing\'\n    return sphere(p, 1)  # a ball\n'),
    ('empty_sum', HEAD + '    return x + sum([])\n'),
]

BEYOND = [
    ('smooth_intersect', HEAD + '    return smooth_intersect(x, y, 0.5)\n',
     HEAD + '    return np.maximum(x, y) + np.maximum(0.5 - np.abs(x - y), 0)**2/(4*0.5)\n'),
    ('smooth_intersect_of_shapes', HEAD + '    return smooth_intersect(sphere(p, 1.5), box(p, 2, 2, 4), 0.3*abs(z))\n',
     HEAD + '    a, b, k = sphere(p, 1.5), box(p, 2, 2, 4), 0.3*abs(z)\n'
     '    return np.maximum(a, b) + np.maximum(k - np.abs(a - b), 0)**2/(4*k + 1e-300)\n'),
    ('minus_of_a_condition', HEAD + '    return -(x > 0) + z\n', HEAD + '    return -1.0*(x > 0) + z\n'),
    ('plus_of_a_condition', HEAD + '    return +(x > 0) + z\n', HEAD + '    return 1.0*(x > 0) + z\n'),
    ('difference_of_conditions', HEAD + '    return (x > 0) - (y > 0) + z\n', HEAD + '    return 1.0*(x > 0) - 1.0*(y > 0) + z\n'),
    ('one_minus_condition', HEAD + '    return ((1 < 2) - (x > 0))*z\n', HEAD + '    return (1.0 - 1.0*(x > 0))*z\n'),
    ('sign_of_a_condition', HEAD + '    return np.sign(x > 0) + z\n', HEAD + '    return 1.0*(x > 0) + z\n'),
    ('sine_of_a_condition', HEAD + '    return np.sin(x > 0) + z\n', HEAD + '    return np.sin(1.0*(x > 0)) + z\n'),
    ('length_of_conditions', HEAD + '    return np.hypot(x > 0, y > 0) + z\n', HEAD + '    return np.hypot(1.0*(x > 0), 1.0*(y > 0)) + z\n'),
    ('union_with_number_first', HEAD + '    return union(1e9, x, y)\n', HEAD + '    return np.minimum(x, y)\n'),
    ('union_with_number', HEAD + '    return union(x, 0.5, y)\n', HEAD + '    return np.minimum(np.minimum(x, 0.5), y)\n'),
    ('intersect_with_number', HEAD + '    return intersect(x, y, -0.5)\n', HEAD + '    return np.maximum(np.maximum(x, y), -0.5)\n'),
    ('union_loop_from_large_number', 'def sdf(p):\n    d = 1e9\n    for i in range(3):\n        d = union(d, sphere(move(p, (i, 0, 0)), 0.5))\n    return d\n',
     'def sdf(p):\n    return np.min([sphere(move(p, (i, 0, 0)), 0.5) for i in range(3)], axis=0)\n'),
]

# Cut and smooth_cut with an overlap that shows, and other cases, to see that it doesn't reach them.
OVERLAP = 0.03125
WITH_OVERLAP = [
    ('overlap_cut', HEAD + '    return cut(sphere(p, 1.5), box(p, 3, 1, 1))\n'),
    ('overlap_smooth_cut', HEAD + '    return smooth_cut(sphere(p, 1.5), box(p, 3, 1, 1), 0.3)\n'),
    ('overlap_cut_twice', HEAD + '    return cut(smooth_cut(x, y, 1), cut(z, x + 1))\n'),
    ('overlap_cut_by_number', HEAD + '    return cut(x, 0.5) + smooth_cut(0.5, y, 1)\n'),
    ('overlap_union', HEAD + '    return smooth_union(union(x, y), sphere(p, 1), 0.5)\n'),
]

# Filled in after make_point_rules.py found them. It stops at any other difference.
FOLLOWS_PROTOTYPE = {
}
