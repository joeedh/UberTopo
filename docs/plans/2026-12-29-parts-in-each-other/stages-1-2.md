# Stages 1 and 2: names of tables, and the comparison

- **Status:** built on 2026-12-29. Stage 3, the command, comes next. The plan: [2026-12-29-parts-in-each-other.md](../2026-12-29-parts-in-each-other.md).
- **No stop rule was reached:** the fenced site needs 4.65 million units (limit 10), finding the materials takes 8 ms against about 1.2 s for the comparison, and correct sites give 9 or 10 groups (limit 12).
- **The permanent tests are written and compile, but were never run,** as the owner asked. All results below come from throwaway programs.

## Stage 1: the name of a part's table

- `shape::PlacedBody::table` has the table's name in an assembly, and the output's name for a single body or a table that is an output itself.
- `GeneratedOutput::tables` is a `dcc::GeneratedTables` (`dcc/proc/generated_tables.h`). `table(i)` is the name for the part at place `i` of `PlacedMesh::placements`.
- Names are found by id, matrix and body. If another run made the mesh, the bodies are other objects. Then id and matrix decide, and if two names are possible, the content of the body does.
- `GeneratedRowKeys` is unchanged.

**Shown:**

- The hashes of the site's mesh are the same as with the old code, with repeated bodies as copies and without. Kept texts and data files weren't touched.
- Two single bodies, both with the null id, keep their own names, also when their blocks share a mesh.
- With a mesh from another run, all 567 bodies were other objects and no name was wrong. It took about 1 ms. The names of the whole site take 3.4 KB.

## Stage 2: the comparison

- `shape/overlap/part_overlaps.h` is the interface: `find_part_overlaps(parts, options)`. Stage 3 makes an `OverlapPart` of each placement: object, table, keys, id, body, world matrix, material, and whether it was asked for.
- `shape/overlap/part_solid.h` has a body's solid, made once for each different body, and the search for crossed faces with the search tree of the larger solid.

**The fenced site** gives what the plan's tables say, for the correct site and for each mistake:

| Site | Groups | What is added to the 9 |
|---|---|---|
| Correct | 9 | |
| 17 other correct sites | 9 or 10 | fence / ground in steeper ground or a turned site |
| Lamp in the drive | 10 | drive / poles |
| Lamp in the office | 11 | buildings / poles through concrete; arms wholly inside |
| Office on the fence | 12 | fence posts, 2 through brick and concrete and 3 through concrete; the fence through brick |
| Mast in the drive | 10 | drive / masts |
| Two lamps in one place | 11 | poles / poles, arms / arms |
| Lamp and mast on the road | 11 | each through asphalt, 1 |
| Guard's hut in the office | 10 | buildings / buildings, wholly inside, 3.5 m |

**Also shown:**

- The same answer, to the last digit, for five random orders of the parts and the reversed order, also when the work runs out.
- Parts that are mirrored, turned or scaled; a part wholly inside; parts that only touch; several objects, and the same parts in two objects; sheets and wires are counted.
- **3,600 trees 1.5 m apart:** 178,506 pairs, of which 9,471 were compared within 30 million units. The lamp in the drive was found, and 169,035 pairs were counted as skipped.

**Times** (one run each, while other programs were running):

| | Solids | Comparing | Materials | All |
|---|---|---|---|---|
| Fenced site | 20 ms | 1.0 to 1.3 s | 7 to 8 ms | 1.0 to 1.35 s |
| With 3,600 trees, at the limit | 30 ms | 6.4 to 7.0 s | 50 ms | 6.5 to 7.1 s |

## What differs from the plan

- **The limit of 30 million units takes about 7 s, not 4 s.** Stage 3 can pass a lower `total_work`. At 8 million units (2.2 s) the site and the lamp were still complete.
- 1,263 pairs of boxes meet, not 847. The boxes here are made from the body's box and not from each corner, so they are a little larger. The extra pairs cost almost nothing.
- The table of the ground is called `tile` in the answer, because that is the name of its output.
- **When a face counts as crossed** is stricter than in the prototype:
  - Two triangles have to reach through each other's planes by more than the tolerance. At first one was enough, and then boxes that shared a turned wall were reported as crossed.
  - Two neighbouring triangles that meet exactly in the plane of the other count together. The fence has corners exactly in the planes of the office's end walls, and was missed without this.
- **`inside` is decided by the boxes** once no face is crossed. A part that overlaps, crosses nothing and doesn't lie in the other's box has neither materials nor `inside`.
- The work for the materials is counted (`triangle_pairs`) but isn't part of the limit, because it is under 1 % of the time.
- For each pair of tables at most about a million pairs of parts are kept in memory. The rest is counted as skipped.

## Mistakes put into the code

Each was taken out again, and the clean build then gave the same answers as before.

- **Stage 2, eight:** no margin for touching faces; neighbouring triangles not joined; joined on the wrong side; parts not sorted; no turns between pairs of tables; the part's own material ignored; `inside` left out; sheets counted as broken. All were noticed.
  - The missing turns were only noticed after a change to the check: the forest's table came last, so the lamp was found anyway. It now comes first, in the permanent test too.
- **Stage 1, three:** names found without the body, nothing found for a mesh of another run, single bodies without a name. All were noticed.
  - A fourth change made no difference to any answer, because the content of the body then decides.

## What wasn't tested

- The permanent tests: `test_shape_part_overlaps`, `test_dcc_proc_generated_tables`, `test_shape_placed_mesh`. `test_dcc_proc_generated_row_keys` was also changed, to share its document.
- Other compilers, and builds with sanitizers.
- A building with an open window. Only a fence that is a sheet was tried.
- **Two parts that cross only where both have an edge in the same line.** They are still reported, but without materials. Two equal boxes, one moved along its own axis, are an example.
- The limit of a million pairs for one pair of tables.
