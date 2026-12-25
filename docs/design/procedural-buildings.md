# Buildings from a procedural graph

Status: **built** by [plan 5](../plans/2026-12-24-simple-building-outcome.md), merged on 2026-12-24 ([UberTopo#15](https://github.com/joeedh/UberTopo/pull/15)). For people who build graphs, or write a host for them.

- [How to make a building](#how-to-make-a-building) has the order of the nodes, and [what can go wrong](#what-can-go-wrong) what to look out for when users can change the inputs.
- [ops.md](../plans/2026-12-24-simple-building/ops.md) has every op with its inputs, outputs and errors. [shape.md](../plans/2026-12-24-simple-building/shape.md) has the columns of the faces, the ids and the draw keys.
- **Two whole examples** are in `source/ubertopo/tests/data/proc/`: `building.graph.txt`, an L-shaped building with a door and two kinds of windows, and `house.graph.txt`, a house with a pitched roof.
  `tests/dcc/proc_building_proof.h` makes both node by node, which is easier to read than the texts.

## Two types

- **`shape`** is the building while it is being made: points, flat faces, and a table with a row for each face. Making and changing one is cheap.
- **`body`** is the finished building, a cell complex with its rooms. `body.finish` makes it from a shape, once, at the end. A prototype takes only a `body`, so the step can't be forgotten.

## How to make a building

| Step | Nodes | What they do |
|---|---|---|
| 1. Outline | `profile.make`, then `frame.fit` | Checks the corners. Then moves the outline into a frame of its own, with the longest side along x. Its second output is the frame that puts the building back in its place |
| 2. Storeys | `series`, then `attr.set` for the column `height` | A row for each storey, numbered from the first one. Compare `number` with 0 to give the ground floor another height |
| 3. Block | `extrude` | Walls, floors, a flat roof, and a parapet if its height isn't 0 |
| 4. Roof, if it is pitched | `roof.pitched` | Replaces the flat roof on a rectangle. The parapet has to be 0 |
| 5. Walls | `shape.faces`, `column.is`, `filter` | The table of faces with their length, height and area. Keep the rows whose `class` is `wall` |
| 6. Openings as a table | `layout.grid`, `random.pick`, `attr.set` | A row for each window, with its wall, place and size. Change the rows as you like: a `class` such as `window`, another height, or `open` for a window without a pane |
| 7. Cut them | `face.openings` | Cuts the holes and adds panes and reveals. Use it again for openings with another depth |
| 8. Level of detail | `switch.shape` | Chooses between the shapes of steps 3, 4 and 7 |
| 9. Materials | `shape.faces`, `column.is`, `select`, `attr.set`, `shape.set_faces` | Chooses a material and a thickness for each `class`, and writes both columns back |
| 10. Finish and place | `body.finish`, `proto.make.body`, `place.set` | Makes the body, then a part that can be placed, and places it with the frame of step 1 |

**Why in this order:**
- **`frame.fit` comes before `extrude`,** because `extrude` rounds all points to a grid of about 0.12 mm. Along the axes walls stay exactly flat. Far from the origin of the world the grid wouldn't reach.
- **The roof comes before the openings,** so that the shape between the two is the level of detail "block with a roof". The other order works too.
- **The materials come after the switch,** so that the plain block has them as well.
- **The group gives a prototype,** not a body. The ids inside a prototype stay as they are in every group. A body gets new ones whenever it leaves a group, and has to be built again for that.

**A door:**
1. Split the walls with `filter`: `corner` is the key of the corner where the door's wall starts, and `number` is 0. Walls start at a corner and go counter-clockwise around the outline. The other output has the walls for the windows.
2. Use `layout.grid` on the door's wall and keep the row with the `number` 0, since `layout.grid` can't be asked for exactly one opening. Then set `x`, the middle of the door, from the wall's `length`.
3. Give it a sill of 2 cm. Every opening has to stay that far from the edges of its wall.

**Columns of the wall on its openings:** `attr.join` with `by` = `wall` copies them, for example the storey, so that a graph can leave out the panes of one storey.

**Ids stay the same if:**
- the corners keep their keys. A renamed corner is another corner, and its walls get other ids and other random choices;
- storeys are numbered by `series`. A list whose keys can be 0 gives ids by the place in the list, so a storey that is added in front changes them.

## What can go wrong

An error stops the run, and there is no building. The message names the node, and for an opening also its row, wall, corner and storey. A host whose users change the inputs should limit them, or show these messages.

**Errors:**

| Input | What happens | What to do |
|---|---|---|
| A sill or height that reaches the top of the wall | `face.openings`: "reaches over the top edge: 0.1 m beyond it, but it has to stay 0.02 m inside" | Limit sill + height to the storey's height less 2 cm |
| A window size that the graph sets after `layout.grid`, such as for tall windows | The same error. `layout.grid` saw only the ordinary size | Check the larger size, or use a `layout.grid` for each kind |
| A door too close to a corner | `face.openings`: "reaches over the left edge" | Keep the middle at least half a door and 2 cm away from both ends |
| Windows wider than their spacing | `layout.grid`: "the openings are wider than the spacing" | The spacing has to be at least the width and 2 cm |
| A spacing only a little larger than the width | `face.openings`: "is only 0.01 m from the one in row 3" | The same |
| Deep reveals in a sharp or narrow corner of the outline | `face.openings`: the reveals or panes meet another face | A larger margin or a smaller depth |
| A depth, storey height or parapet below 1 cm | An error. 0 is allowed for the depth and the parapet | – |
| No storeys | `extrude` refuses an empty table | At least 1 |
| Corners closer than 1 cm to another side, crossings | `profile.make` names the corners | – |
| `roof.pitched` on an outline that isn't a rectangle | An error | A `switch.shape` around it, if users choose the outline |

**No error, but not what was meant:**
- **A door corner that doesn't exist** gives a building without a door. The wall then gets windows.
- **Walls that are too short or too low** for a window get none.
- **An opening without a pane** joins its storey to the outside. The storey then isn't a room any more, which matters for sound and for volumes.
- **Two buildings with the same seed** have the same windows at corners and storeys of the same name. Give each building a seed of its own.
- **A thickness of 0 or an empty material** means "not stated". The reveals of the examples have the thickness 0.
- **Two buildings that touch** can't be one body. As two placed bodies they are fine.

**While a building is changed often,** choose the block as its level of detail. The switch then doesn't run the openings at all, and their errors don't appear either.
