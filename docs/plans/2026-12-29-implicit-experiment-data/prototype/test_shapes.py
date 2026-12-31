"""Shapes with known edges, for tests of meshers (docs/plans/2026-12-30-implicit-mesher-comparison.md).

Each shape has a distance function f of an (n, 3) array, negative inside. Its steepness is at most 1.
The first five are those of the experiment's mesher test, the last two are new.
Run this file to compare the triangle counts of mesher2.py with the table at the end.
"""
from dataclasses import dataclass, field
from typing import Callable

import numpy as np

CELL = .04  # the cell size of all shapes


def turn_matrix(axis, angle):
    x, y, z = np.array(axis, float) / np.linalg.norm(axis)
    K = np.array([[0, -z, y], [z, 0, -x], [-y, x, 0]])
    return np.eye(3) + np.sin(angle) * K + (1 - np.cos(angle)) * K @ K


TURN = turn_matrix([1, 2, 3], .7)  # p @ TURN are a point's coordinates in the turned shape


@dataclass
class Shape:
    f: Callable
    size: float  # the shape lies between -size and size on each axis
    lines: list = field(default_factory=list)  # straight edges: two ends
    circles: list = field(default_factory=list)  # round edges: center, two perpendicular radius vectors

    def edge_points(self, step):
        """Points on all edges, at most a step apart."""
        points = [np.zeros((0, 3))]
        for a, b in self.lines:
            t = np.linspace(0, 1, int(np.ceil(np.linalg.norm(b - a) / step)) + 1)[:, None]
            points.append(a + t * (b - a))
        for center, u, v in self.circles:
            n = int(np.ceil(2 * np.pi * np.linalg.norm(u) / step))
            t = np.arange(n)[:, None] * 2 * np.pi / n
            points.append(center + np.cos(t) * u + np.sin(t) * v)
        return np.concatenate(points)


def turned(f, size, lines=(), circles=()):
    return Shape(lambda p: f(p @ TURN), size, [np.array(a) @ TURN.T for a in lines],
                 [np.array(a) @ TURN.T for a in circles])


def box(p, half):
    q = np.abs(p) - half
    return np.linalg.norm(np.maximum(q, 0), axis=1) + np.minimum(q.max(1), 0)


def box_lines(half, center=(0, 0, 0)):
    corner = [np.array([x, y, z]) * half + center for x in (-1, 1) for y in (-1, 1) for z in (-1, 1)]
    return [(corner[i], corner[i | bit]) for bit in (1, 2, 4) for i in range(8) if not i & bit]


def box_with_hole():
    half, r = np.array([.5, .3, .2]), .12
    f = lambda q: np.maximum(box(q, half), r - np.hypot(q[:, 0], q[:, 1]))
    return turned(f, .7, box_lines(half), [([0, 0, z], [r, 0, 0], [0, r, 0]) for z in (-.2, .2)])


def sheet(cells):
    """A turned square sheet of 0.8 x 0.8, whose thickness is given in cells."""
    half = np.array([.4, .4, cells * CELL / 2])
    return turned(lambda q: box(q, half), .7, box_lines(half))


def cone():
    """Its point is at z = 0.5, its base at z = 0."""
    f = lambda p: np.maximum(np.hypot(p[:, 0], p[:, 1]) * .8 + (p[:, 2] - .5) * .6, -p[:, 2])
    return Shape(f, .7, circles=[np.array([[0, 0, 0], [.375, 0, 0], [0, .375, 0]])])


def blend():
    """Two balls that flow into each other. It has no edges."""
    def f(p):
        a = np.linalg.norm(p - [-.2, 0, 0], axis=1) - .25
        b = np.linalg.norm(p - [.2, 0, .05], axis=1) - .2
        d = np.maximum(.1 - np.abs(a - b), 0)
        return np.minimum(a, b) - d * d / .4
    return Shape(f, .6)


def aligned_box():
    """A box whose faces should lie on grid planes. With CELL and the grid of mesher2.contour only two of them nearly
    do: the faces at x = -0.5 and 0.5 are 0.0037 cells beside one. For exact ties use cells of 1/32 and a grid that
    begins at -20/32: lo = -20/32 + 1.5037/32 in mesher2.contour."""
    half = np.array([.5, .25, .125])
    return Shape(lambda p: box(p, half), .6, [np.array(a) for a in box_lines(half)])


def wedge(degrees=20):
    """A turned wedge, 0.8 long and wide, with its sharp edge at x = -0.4."""
    a = np.radians(degrees)
    top = .8 * np.tan(a)
    f = lambda q: np.max([-q[:, 2], q[:, 2] * np.cos(a) - (q[:, 0] + .4) * np.sin(a), q[:, 0] - .4,
                          np.abs(q[:, 1]) - .4], axis=0)
    ends = [[(-.4, y, 0), (.4, y, 0), (.4, y, top)] for y in (-.4, .4)]
    return turned(f, .7, [(e[i], e[i - 1]) for e in ends for i in range(3)] + list(zip(*ends)))


def touching_boxes():
    """Two turned boxes that have only the edge x = y = 0 in common. Its surface isn't manifold there."""
    half, center = np.array([.2, .2, .3]), np.array([.2, .2, 0])
    f = lambda q: np.minimum(box(q - center, half), box(q + center, half))
    first = [a for a in box_lines(half, center) if np.abs(np.array(a)[:, :2]).max() > 0]  # without the common edge
    return turned(f, .7, first + box_lines(half, -center))


SHAPES = {
    'box with hole': box_with_hole(),
    'thin sheet': sheet(.2),
    'cone': cone(),
    'blend': blend(),
    'aligned box': aligned_box(),
    'wedge': wedge(),
    'touching boxes': touching_boxes(),
}

# Triangles of the unchanged mesher2.py, from contour(f, [-size] * 3, [size] * 3, CELL, lipschitz=1.)
MESHER2_TRIANGLES = {'box with hole': 61084, 'thin sheet': 36456, 'cone': 24964, 'blend': 26480, 'aligned box': 35296}

if __name__ == '__main__':
    from mesher2 import contour
    for name, s in SHAPES.items():
        count = len(contour(s.f, [-s.size] * 3, [s.size] * 3, CELL, lipschitz=1.)[1])
        print(f'{name:15} {count:7}  table: {MESHER2_TRIANGLES.get(name, "-")}')
