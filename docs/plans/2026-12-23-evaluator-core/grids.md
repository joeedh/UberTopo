# Evaluator core: grids of samples

Part of [procedural plan 3](../2026-12-23-evaluator-core.md), draft 3. Follows PD-012. Paths are in `source/ubertopo/`.

## The type

The new kind `Grid` is rows × columns of finite doubles.
- It replaces the spike's snapshot with a row and a made-up id for each sample. A grid has no ids. An op that needs one per sample makes
  it from the row and column.
- It isn't tied to terrain: heights, densities and masks are grids.
- It is allowed only as a value parameter, like a snapshot. At most 2^24 samples (4,096 × 4,096, 128 MB).
- Snapshots with ids, such as a path, stay in the text. The 8 MB limit bounds them, at about 100,000 points.

**A grid is a counted object that can't be wrong:**
- `Grid::make(rows, columns, samples)` is the only way to get one. It refuses NaN and infinity, computes the hash, and keeps it.
- The hash covers the size and the bits of the samples, hashed as one block of bytes. The type's name isn't in it, so one file can serve two types.
- `Value` holds the hash, the size, and a pointer, which is null if only the text is there. Copying a value copies the pointer.
- **An op never sees the size in the `Value`.** It gets the grid through `OpCall::grid(i)`, which the runner has fetched and compared, and reads the size there.
  `OpCall::param()` gives the literal of the plan, which has no samples for a large grid.
- **An empty grid** has 0 rows and 0 columns; one of them alone is refused. A parameter without a block has that value, and so has a `Value` made from
  a type alone. Its hash is that of an empty grid, the runner doesn't ask for it, and the op decides whether it is an error.
- So `check_values` compares a type and a size, and `Runner::prepare` takes the hash. Neither reads the samples. In draft 1 both did, in each
  translation and each run.

**Measured:** 1,000 × 1,000 samples take 7.3 ms to hash as one block, 31.6 ms number by number with a type tag each, and 0.6 ms to check
for NaN. Draft 1 assumed 50 ms.

## In the values text

```
input 1 2.5
grid d3/10.samples samples 5f1c...e2 5 9
  row 100 100.25 101 ...
grid d3/11.samples samples 88aa...07 1000 1000
end
```

- The line has the address, the type, the hash, the rows and the columns.
- **`grid` lines go with the snapshots,** after the `input` lines, in the graph text's order.
- **A grid of up to 4,096 samples (64 × 64) has its rows in the text. A larger one never has.** The count alone decides, so a program
  still has exactly one text. 4,096 samples are at most about 100 KB.

## Who supplies the data to a run

`RunOptions::data`, a `const DataSource *` with one function:

```
/** The grid with that hash. Null, with a reason, if there is none. */
virtual GridPtr find(Hash128 hash, string &why) const = 0;
```

- `MemoryData` is a map. The bridge fills one with the grids of its translation.
- `FolderData` reads `<hash>.grid` in a folder. The file has a line `ubertopo-grid 1`, the size, and the samples as little-endian
  doubles. `write_grid()` makes one. The file name is made from a parsed hash, so a text can't name another path.
- A saved run is therefore a graph text, a values text and a folder of grids. Without the folder, G3's text couldn't be run without coredcc
  (DEC-027).

**When the runner asks:**
- Only when it calls an op that has the grid. The op's key uses the hash in the text. So data for the side of a `switch` that isn't chosen, or
  for a result that the cache has, isn't needed, and an unchanged run succeeds without the folder.
- **Once for each hash in a run.** The run keeps the pointer for other ops with the same grid.
- **It compares the hash, the rows and the columns of the grid it got with those in the values.** The hash alone isn't enough: a text can have the right hash
  and a wrong size, and without the samples the reader can't notice. Because only `Grid::make` makes grids and hashes what it gets, a
  source can't give wrong samples under a right hash. This needs no list of sources that were checked.

**Errors** have the new code `Data` and name the node, the hash and the reason: missing, cut off, another hash, or another size. `FolderData` checks a file's
length against its size before it allocates.

## The bridge without hashing in every translation

- Today `ProcSnapshotKind::content` hashes the whole block each time, and `check_values` sorts all its ids. Together they are most of the 23 ms
  for 500 × 500 samples with nothing changed [measured].
- `ProcSnapshotKind` gets an optional `stamp(data)` that returns a `Hash128`. The bridge calls `content` only when the stamp or the data
  pointer is another one. Without `stamp` it hashes as now, so forgetting it costs time and never gives a wrong result.
- **The rule for a stamp:** it never comes back for other content, in the whole process. So stamps come from **one counter for the process**
  (`next_stamp()` beside `ProcSnapshotKind`), and a payload takes a new one when it is made, loaded or changed. A counter that starts at 0 in
  each payload is wrong: a payload that replaces another can land at the same address with the same count.
- **For a complex** the stamp is a hash of `topo/stream_stamp.h`'s `StreamStamp`, whose versions are already unique in the process.
  `Complex::version()` doesn't fit, because an undo can bring back an old one (DEC-029).
- coredcc has nothing to use instead: the Library's change log has no entry for edited content, only for a replaced data pointer [read].
- **A checked mode** calls `content` anyway and compares. The bridge's tests run in it, and one of them replaces a payload.
- The bridge keeps its own copy of the samples, as today. `KeptSnapshot`, `snapshot()` and `take_snapshots()` keep rows now, and get a grid pointer beside them.
- `HeightGridProvider` in `tests/dcc/proc_generators.h` reads at most 4,096 samples from a file. Stage 4 raises that, or its large grid can't be loaded.
