# Plan 5: the proof graph and the tests

Part of [the plan](../2026-12-24-simple-building.md). Built, and all of it holds ([results](../2026-12-24-simple-building-outcome/stage-5-proof.md)).

## The proof graph

An L-shaped house in the world, slanted by about 20°, with its door on one named side. All its numbers are inputs of the group `building`.

1. `profile.make` → `frame.fit`
2. `series` (storeys, with the column `number`) → `column.compare`, `select` (the ground floor is higher) → `attr.set` `height` → `extrude`, with a parapet
3. `shape.faces` → `column.is` (`class` is `wall`) → `filter`
4. The door's wall: `column.is` (`corner` is the given key) and `column.compare` (`number` is 0) → `logic` → `filter`. This gives the wall with the door and all others
5. `layout.grid` twice: windows for the other walls, one door for the door's wall → `random.pick` (the kind of window) → `face.openings` twice
6. `switch.shape` for the level of detail: the block of step 2, or the block with openings
7. `shape.faces` → `column.is`, `column.text`, `select`, `attr.set` (materials and thickness) → `shape.set_faces`. After the switch, so that the block has materials too
8. `body.finish` → `proto.make.body` → `place.set` with the frame of step 1

A second graph has a rectangle with `roof.pitched`, whose kind is an input, and a third level of detail: the block with a roof.

## What it has to show

| # | Proof |
|---|---|
| P1 | The graph runs from its text without coredcc, and the same graph as a `GraphDef` gives an equal result |
| P2 | One more storey changes no id, face or random choice of the storeys below, except for the roof and the parapet |
| P3 | Another window spacing changes no id of a wall, floor or space |
| P4 | A wall has the same id at every level of detail |
| P5 | Each storey is one region and is empty. With an open window its region is the outside |
| P6 | Each opening is a real hole with a pane of its own |
| P7 | The group used at two depths with one seed gives the same windows |
| P8 | The body passes the full check, and a Boolean with it runs |

## Other tests

- **Random buildings against the full check:** thousands of outlines, storeys and openings, some of them wrong on purpose. Whatever the ops accept has to pass `validate` at the global level. This is the test of the ops' own checks.
- **Too strict:** the same test counts what the ops refuse although the full check accepts it. The 2 cm rule explains all of those cases, or the check is wrong.
- **Corners at exactly half a step,** and rectangles turned by random angles before `frame.fit`: no bent face.
- **What the pressure test found:** a corner 0.03 mm from another wall, a narrow neck, a hip roof on a square, a face without a thickness beside faces that have one.
- **Saved and read again:** each new type, with equal hashes.
- **The same bits** with all compilers of CI: the hash of the proof graph's body is a constant in a test.

## Measured in stage 5

A first run, a change of one number, and an unchanged run, for 3 and 30 storeys; the cache's estimate against the measured size; the share of `body.finish`.

## Pictures

From stage 2 on: the building as points and faces for forgedcc's script function that makes a complex from arrays, rendered with colors for the classes. The conversion from the grid to metres is exact.
