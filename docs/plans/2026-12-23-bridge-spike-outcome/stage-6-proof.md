# Bridge spike, stage 6: the proof

Part of the [bridge spike's outcome](../2026-12-23-bridge-spike-outcome.md). The plan is
[2026-12-23-bridge-spike.md](../2026-12-23-bridge-spike.md); section numbers (§) are its. Generators G2 and G3 have a
file of their own, [stage-6-generators.md](stage-6-generators.md).

**Result:** runs A, B and C agree in all three frames. No case of §6 came up in the proof.

## Runs A, B and C
`test_dcc_proc_runs` makes the fence in a document, node by node (`tests/dcc/proc_fence.h`), and reads no file for that.
Its nodes, interface sockets and path vertices have the ids of the committed files. The document's command
`ut.path.move` moves the path before the second and the third frame.

| Run | Gets | How the runs are kept apart |
|---|---|---|
| A | The bridge's program and values, as they are in memory | Its function has no parameter for a text |
| B | The two texts, and its own state as text | Its function gets nothing but text |
| C | The files in `tests/data/proc/` | `test_proc_run`, a program that doesn't link coredcc |

- A and B each have a cache and a state of their own. The comparison comes after both have run.
- **Compared in every frame:** the graph text and the values text byte for byte, `topo::content_hash` of the body, and
  the hash of the state. A's texts are written after its run, only to be compared.

| Frame | Body | State |
|---|---|---|
| 1 | `dc86e6a4…` | `f43fcf36…` |
| 2 | `1371e18b…` | `2d440202…` |
| 3 | `33c59ffd…` | `519d02a4…` |

- Made in 10 other random orders, the document gives the same frames.
- Run A's OBJ files have the same vertices and faces as those of run C.

**The comparison can fail.** Each change was made in the document, and A and B were compared with the files again:

| Changed | Reported |
|---|---|
| One number (the distance of an extrusion) | Its line of the values text, and the body, in all frames |
| One point of the path, in frame 2 only | The point's line in frame 2; body and state in frames 2 and 3, as the state remembers it |
| One link (the third row's posts come from the node before the right one) | One line of the graph text, and the body |
| The version of one op | The op's line in the graph text. The committed text is then refused, and so is the new one by the old op table, both as `OpVersion` |

## Which test covers each line of §5

| §5 | Test |
|---|---|
| **1.** Built in another order | `test_dcc_proc` (40 orders), `test_dcc_proc_runs` (10), `test_dcc_proc_generators` (12 for each generator) |
| After undo and redo | `test_dcc_proc`: `test_undo_and_files`; `test_dcc_proc_generators`, with every edit of G2 and G3 undone and redone; `test_dcc_proc_random` |
| After save and load | The first two of those |
| From a duplicated definition | `test_dcc_proc_pairs`: `test_duplicate_block` |
| Another link, parameter or op version gives another text and hash | `test_proc_text`: `test_differences`; `test_dcc_proc`: `test_links`, `test_versions`; `test_dcc_proc_runs`: `test_differences` |
| **2.** Runs A, B and C agree | `test_dcc_proc_runs` and `test_proc_run` |
| Numbers worked out by hand | `test_proc_run`: `test_post_by_hand`. A and B have the same hashes |
| **3.** Two equal `capped_post` run each inner op once | `test_proc_run`: `test_sharing` |
| Each case of §3.5's table | `test_proc_eval`: `test_through` (rows 1 and 2), `test_state_in_instances` (3), `test_state_of_the_past` (4), `test_pair_outside` (5), `test_other_levels` (6), `test_duplicate` (7) |
| Two place nodes on the same points | `test_proc_eval`: `test_two_places` |
| Equal content with different levels | `test_proc_eval`: `test_other_levels` |
| **4.** 100 changes with `setParam`, and 100 of `height` | `test_dcc_proc_fence`: `test_changes_of_values` |
| **5.** A script gives the same values as nodes | `test_proc_script`: `test_values` |
| Each frame reads the state of the one before | `test_proc_run`: `test_frames`; `test_proc_eval`: `test_state_in_instances` |
| A group with feedback works inside a loop | `test_proc_eval`: `test_feedback_in_a_loop` (new) |
| G2 and G3 come back from text unchanged | `test_dcc_proc_generators`; `test_proc_run`: `test_generator_texts`, without coredcc (both new) |
| **Random graphs** against a reference evaluator | `test_proc_random` |
| Random edits against a fresh translation | `test_dcc_proc_random` |
| **Measured** | Below; renaming against making in [stage 4](stage-4-geometry.md) |

## Times
clang-cl, RelWithDebInfo, medians, one run of each program. Other sessions were building on the machine, and two runs of
the same program differed by up to a factor of two. They come from the option `--times` of `test_dcc_proc_runs` and
`test_dcc_proc_generators`. "Translate" is the bridge alone, with both texts made.

**The fence:**

| | 10 stations | 1,000 stations |
|---|---|---|
| Translate, the first time | 0.134 ms | 0.127 ms |
| Translate, nothing changed | 0.030 ms | 0.029 ms |
| Translate, after a value change | 0.043 ms | 0.040 ms |
| Translate, after a structural change | 0.087 ms | 0.082 ms |
| Read the graph text | 0.041 ms | 0.070 ms |
| Read the values text | 0.008 ms | 0.013 ms |
| Evaluate, the first time | 29.7 ms | 1,002 ms |
| Evaluate, nothing changed | 0.051 ms | 0.050 ms |
| Evaluate, a number of the third row changed | 9.4 ms | 512 ms |
| Evaluate, `height` changed | 18.2 ms | 813 ms |
| Evaluate, the end of the path moved | 12.9 ms | 936 ms |

The path has four vertices in both columns, so the graph and its texts are the same size.

**Hashing a path block,** which every translation does for each block that the graph points to:

| Vertices | 4 | 1,000 | 100,000 |
|---|---|---|---|
| Time | 0.019 ms | 0.231 ms | 20.7 ms |

**Larger graphs.** A chain is one definition with that many number nodes, each linked to the one before.

| | G2, 115 nodes | G3, 38 nodes | Chain of 100 | Chain of 1,000 | Chain of 10,000 |
|---|---|---|---|---|---|
| Translate, the first time | 0.54 ms | 0.25 ms | 0.17 ms | 2.2 ms | 28.5 ms |
| Translate, nothing changed | 0.055 ms | 0.024 ms | 0.020 ms | 0.046 ms | 0.92 ms |
| Translate, after a value change | 0.11 ms | 0.092 ms | 0.053 ms | 0.20 ms | 6.4 ms |
| Translate, after a structural change | 0.30 ms | 0.21 ms | 0.27 ms | 2.8 ms | 46 ms |
| Read the graph text | 0.31 ms | 0.11 ms | 0.13 ms | 0.77 ms | 18.3 ms |
| Read the values text | 0.089 ms | 0.12 ms | 0.046 ms | 0.41 ms | 6.1 ms |
| Graph text | 9.7 KB | 4.3 KB | 5.1 KB | 52 KB | 538 KB |

**G3 with more terrain samples:**

| Samples | Translate, first | Translate, nothing changed | Read the values text | Values text |
|---|---|---|---|---|
| 100 × 100 | 10.8 ms | 0.57 ms | 16 ms | 0.66 MB |
| 300 × 300 | 76 to 99 ms | 5.1 to 8.4 ms | 142 ms | 6.1 MB |
| 500 × 500 | 260 to 277 ms | 22 ms | Refused: "the text is too long" | 17 MB |

## Why extruding a box takes 2 ms
Timed with temporary code in `test_proc_run`, which wasn't committed. Medians of 201 rounds; nothing in `ops/` was
changed.

| Part of `body.extrude` | Time |
|---|---|
| Copying the complex | 0.02 ms |
| Making the `Editor` and beginning a transaction | 0.005 ms |
| The changes themselves | 0.6 to 0.7 ms |
| **Validation when the transaction is committed** | **1.6 to 1.7 ms** |
| Building the body again with the graph's ids | 0.14 to 0.16 ms |

- With `ValidateMode::None` the commit takes 0.004 ms, so the validation is about two thirds of the whole.
- `topo::validate` at the Global level takes 0.5 to 0.8 ms for the same body. The editor's check, which looks only at
  what was touched, is slower here, where nearly everything was touched. Why wasn't found in the time allowed.
- It isn't a cost of the first use: a second extrusion in the same `Editor` takes as long.
- The 0.6 ms of the changes weren't broken down.
- For comparison, making a whole box with `build_body` takes 0.11 ms.

## Pictures
Pushed to the artifact viewer, and kept in `C:/dev/artifacts` as `NAME_ubertopo_forgedcc-procedural_2026-12-23`:
- `bridge-spike-run-a-frames`: run A's fence in the three frames.
- `bridge-spike-run-a-fence`: its third frame as a model.
- `bridge-spike-g2-graph`, `bridge-spike-g3-graph`: the nodes and links of the two generators.

## Tested and not tested
- **Tested** with clang-cl in RelWithDebInfo: `test_dcc_proc_runs`, `test_dcc_proc_generators` (0.8 s each),
  `test_dcc_proc`, `test_dcc_proc_pairs`, `test_dcc_proc_fence`, `test_proc_run` and `test_proc_eval`.
- **Not tested:** see [the entry page](../2026-12-23-bridge-spike-outcome.md#not-tested).
