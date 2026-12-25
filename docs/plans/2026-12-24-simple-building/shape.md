# Plan 5: shapes and bodies

Part of [the plan](../2026-12-24-simple-building.md). Both types are built, and described here as they are ([outcome](../2026-12-24-simple-building-outcome.md)).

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
| `material` | text | A name such as `brick`. The host finds the material for it. Empty means not stated |
| `thickness` | float | In metres. 0 means not stated |
| `corner` | text | The key of the outline's corner where the wall starts. A pitched roof's slopes and gables have the corner of the wall below. Empty for floors and flat roofs. A graph finds a wall by it |
| `storey` | ref | The row of the storey |
| `number` | int | The storey's number, from the table of storeys |
| `front`, `back` | ref | The space on each side. Null is the outside |
| `fills` | bool | The face fills a hole of another face, as a pane does |

**Agreed columns of `spaces`:**

| Column | Type | Meaning |
|---|---|---|
| `class` | text | `storey`, or `attic` under a pitched roof |
| `storey` | ref | The row of the storey |
| `number` | int | The storey's number |

- **The roof and the parapet** have the `storey` and `number` of the highest storey.
- **A pitched roof:**
  - All its faces and the attic have the `storey` and `number` of the highest storey too. So has the attic's floor, which was the flat roof. It has the class `floor`, like the floor of the highest storey itself.
  - A slope has the class `roof`, and the material and thickness of the former roof.
  - An upright face has the class `gable`, and the material and thickness of the wall below. That includes the high side of a shed roof, although it is a rectangle.
- **A pane and its reveals** have the `corner`, `storey`, `number`, `front` and `back` of their wall, and the thickness 0. A reveal has the wall's material, a pane that of the opening. Only the pane has `fills`.
- **A graph can add columns of its own** to `faces`. `body.finish` keeps `class`, `material` and `thickness`, and drops all others.
- **A row that an op adds** gets the empty text, 0, false or no ref in every column that the op doesn't set, because a column can't have gaps. A column of frames gets the frame that moves nothing. There is no empty prototype, so with such a column the op fails.
- **Empty shapes are allowed,** for `switch.shape`. `shape.empty` makes one.
- **Limits:** a coordinate has at most 26 bits, so a shape reaches ±8,192 m.

### Checks when an op makes a shape

- Every point is used, and equal positions have one point.
- Points, faces and spaces all have ids, and no two are equal.
- A face has a loop with at least three points.
- Both sides name a space of the shape, or none.
- Flatness, regions and crossings are left to `body.finish` and to each op's own checks.

## Ids and draw keys

| Element | Its id is made from | Its draw key from |
|---|---|---|
| Corner of an outline | its key in the list | the same key |
| Storey | its number (`series`) | the same number |
| Point | corner and the storey above it; at the roof and at the parapet's rim the corner alone, each with a name of its own | – |
| Wall | corner where it starts, storey | the draw keys of both |
| Parapet | corner where it starts | the draw key of the corner |
| Floor | the storey above it | that storey's draw key |
| Roof | nothing else, since `extrude` makes one. As the attic's floor it keeps its id | – , it is always the same |
| Slope, gable | the roof's point where its lower edge starts, slope or gable | the draw key of that corner, slope or gable |
| Attic | nothing else | – , it is always the same |
| End of a ridge | the roof's point where the short side below it starts | – |
| Top of a pyramid | nothing else | – |
| Upper corner of a shed roof | the roof's point below it | – |
| Space of a storey | the storey | the same |
| Pane | opening | the opening's draw key |
| Reveal | opening, which side: `bottom`, `right`, `top` or `left`, seen from the front | the opening's draw key and the side |
| Point of an opening | opening, in front or behind, which corner | – |
| Opening | wall, number of the bay | the wall's draw key and the number |

- **Adding a storey on top** changes no id of the others. Only the roof stays the roof, at another height, and the new storey gets the floor between.
- **Moving a corner** changes no ids. Adding a corner changes one wall per storey and adds one.
- **Another pitch** changes no ids, and neither does another storey below the roof. Between the kinds of roof, the faces that both have keep their ids: the long slopes of a gable and a hip roof are the same faces.
- **If the longer side becomes the shorter one,** slopes and gables change places and get other ids.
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
- **Renaming** a body that leaves a group outside a prototype builds the complex again, because its rows are sorted by id: 8 ms for 811 faces [run]. G1 doesn't need it, since its group gives a prototype.
- **Its hash** is made from the complex's content hash and the names.
- **Its saved form** is that of `topo/io.h`, and the names. Reading it builds the body again and compares the bytes, so a body that `body.finish` couldn't have made is refused.
