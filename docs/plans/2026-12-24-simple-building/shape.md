# Plan 5: shapes and bodies

Part of [the plan](../2026-12-24-simple-building.md).

## A shape

A value of the type `shape` has:

| Part | Content |
|---|---|
| Points | An id and three whole numbers, in steps of the grid |
| Loops | For each face its outer loop and its holes, as numbers of points |
| `faces` | A collection. A row is a face, in the same order. Its id is the face's id, and its draw key is that of the face |
| `spaces` | A collection. A row is a room that the shape should enclose, such as a storey |

**Agreed columns of `faces`:**

| Column | Type | Meaning |
|---|---|---|
| `class` | text | `wall`, `floor`, `roof`, `parapet`, `gable`, `pane`, `reveal`, or a name that the graph gives |
| `material` | text | A name such as `brick`. The host finds the material for it |
| `thickness` | float | In metres. Missing means not stated |
| `side` | ref | What the face was made from: a corner of the outline |
| `storey` | ref | The row of the storey |
| `front`, `back` | ref | The space on each side. Null is the outside |
| `fills` | bool | The face fills a hole of another face, as a pane does |

- **A graph can add columns of its own.** `body.finish` drops them, and says in its documentation which it keeps.
- **Empty shapes are allowed,** for `switch.shape`.
- **Limits:** a coordinate has at most 26 bits, so a shape reaches ±8,192 m.

### Checks when an op makes a shape

- Every point is used, and equal positions have one point.
- A face has a loop with at least three points.
- Both sides name a space of the shape, or none.
- Flatness, regions and crossings are left to `body.finish` and to each op's own checks.

## Ids and draw keys

| Element | Its id is made from | Its draw key from |
|---|---|---|
| Corner of an outline | its key in the list | the same key |
| Storey | its number (`series`) | the same number |
| Point | corner, storey, bottom or top of all | – |
| Wall | corner where it starts, storey | the draw keys of both |
| Floor | the storey above it; the roof has a name of its own | that storey's draw key |
| Space of a storey | the storey | the same |
| Pane, reveal | opening, which side | the opening's draw key and the side |
| Opening | wall, number of the bay | the wall's draw key and the number |

- **Adding a storey on top** changes no id of the others. Only the roof stays the roof, at another height, and the new storey gets the floor between.
- **Moving a corner** changes no ids. Adding a corner changes one wall per storey and adds one.
- **Another window spacing** keeps the walls and the first bays.
- **A wall has one id at every level of detail,** because the same `extrude` makes it, before the `switch`.

## Names in the finished complex

- The body has a sorted list of the names that its faces use, one for classes and one for materials.
- Each face has two whole numbers in columns, `sem.class` and `mat.name`, and `mat.thickness` as a float. A face without a value has the number of the empty name.
- The names use the namespaces that the core data model reserves ([03-attributes.md](../../design/core-data-model/03-attributes.md)) [read].
- The draw key becomes the column `proc.draw`, so that a later op on bodies can go on from it.

## A body

A value of the type `body` has the frozen complex, on the grid, and the two lists of names. Nobody changes it.

- **Its ids** are those of the points, edges, faces and regions. Inside a prototype they are sealed (plan 4).
- **Renaming** a body that leaves a group outside a prototype builds the complex again, because its rows are sorted by id: about 5 ms for 786 faces. G1 doesn't need it, since its group gives a prototype.
- **Its hash** is made from the complex's content hash and the names.
- **Its saved form** is that of `topo/io.h`, and the names.
