# Bridge spike, stage 3: the evaluator

Part of the [bridge spike's outcome](../2026-12-23-bridge-spike-outcome.md). The plan is
[2026-12-23-bridge-spike.md](../2026-12-23-bridge-spike.md); section numbers (§) are its.

## Stage 3: evaluator (2026-12-23)
**Result:** the rule for element ids and the cache key hold. 60,000 graphs with five runs each gave the same as a
reference that has neither a cache nor levels: the same values, ids that match one to one, `Ref`s that name the same
elements, and ids that stay the same between runs exactly where the reference's do. Without any one part of the rule or
of the key, some graphs differ.

One case that the plan didn't answer came up and was decided in the review, below. No case of §6 came up.

**Built:** in `source/ubertopo/proc/`, linking `ubertopo_ident` and litestl's `util` only.

| File | What it has |
|---|---|
| `run.h` | `run()`: outputs and the next state, dropped state, counters, limits; the `Cache` kept between runs |
| `ids.h`, `datum.h` | The rule of §3.5; a value with the levels and pairs of its ids |
| `object.h`, `op_call.h` | What a value type brings (hash, list ids, rename, write, read); what an op's function gets |
| `state.h` | The state, its text form and its hash |
| `script.h`, `number_ops.h` | The spike's script language and the four ops it is made of |

**Copies in the document (decided in the review of this stage).** A generated body is copied into the document with
its ids, and a later run of the same graph reads the copy. The copy's ids have level -1, and those the graph makes again
have level 0.
- **An op that gets both** first ended in an error, as one id had two levels. It is one element, so the graph's level
  and pair count now. Nothing is lost by that: nothing ever completes an id of the root, so the two levels differ only
  in whether there is a pair.
- **Inside a group the copy isn't recognised,** and nothing reports it. The copy has completed ids, the group has inner
  ones, and only a pair connects them. Whoever needs it has to save the pairs with the copy, as state does. A feedback
  pair does this already, and is what the design has for reading the graph's own earlier result.
- **A value's hash has to cover the levels** (§3.4) for the same reason. With a hash of the content alone, a value took
  the copy's cached result and lost its pairs on the way back into its group.
- `test_other_levels` in `test_proc_eval.cc` has all three.

**What each part is for.** Each was switched off alone, over 5,000 of the same graphs:

| Switched off | Graphs that differ |
|---|---|
| Completing ids on leaving a group | 1,647 |
| Levels in the saved state | 368 |
| Depth in the cache key | 205 |
| `NodeId` in the cache key | 128 |
| Depth in an id | 66 |
| Changing ids back on entering their group | 64 |
| Levels in a value's hash | None can: it needs the copy above, so a test of its own has it |

**How many of the 60,000 graphs had what:**

| In the graph or a run | Graphs | In the graph or a run | Graphs |
|---|---|---|---|
| Op that makes elements | 58,124 | One element by two routes | 11,599 |
| An id completed on leaving a group | 43,146 | A duplicated definition beside its original | 11,576 |
| One definition used several times | 32,001 | An element that names one elsewhere | 10,593 |
| State of the run before | 27,020 | A run that ends with an error | 10,294 |
| Feedback in the root | 24,755 | Merge that fails | 10,294 |
| Follow finds an earlier position | 21,838 | One definition used at two depths | 9,917 |
| An input goes straight to an output | 20,342 | Ids from the document | 9,628 |
| Place | 19,741 | A Ref its body doesn't have | 9,611 |
| A group in a group | 18,874 | A group's output feeds its own input | 5,999 |
| A Ref finds its element | 18,760 | State of a read that wasn't evaluated | 5,170 |
| `none` on an input | 17,777 | Extrude without a face | 4,792 |
| Op that keeps some elements and makes others | 16,209 | A group node that gets another definition between runs | 4,731 |
| Feedback in a group | 13,239 | An id changed back on entering its group | 4,072 |
| Merge | 12,958 | An op meets what it made in an earlier run | 675 |

**Different from the plan, or left open by it:**

| Subject | Now | Why |
|---|---|---|
| A rename that gives wrong ids | The ids are listed again after a rename and compared with what was asked for | A type's own function does the renaming, and a wrong one would only show much later |
| Ids an op gives | Each has to come from an input or a snapshot, or be made with `make_id()`. Any other is an error | Its level would be unknown |
| Pairs of an inner id | Kept too, when the inner id was itself completed further in | Else an element that comes back through two groups isn't recognised in the second |
| Cached results | An op's results only. Leaving and entering groups is done again in each run and instance (changed after stage 4) | The plan has no cache for groups |
| Converting a float to an int | Drops the fraction; beyond the range it is the nearest int | It is coredcc's rule |
| Scripts | `def LABEL script` with the interface and one `text` line, not a `proc.script` node | The brief for this stage; there is nothing else such a definition could hold |
| A script's `op` lines | List the ops the script is made of | Its hash then covers their versions |
| Limits (`RunLimits`) | 2 million steps, 1 million op calls, 2^20 states, 64 levels, 2^24 ids in a value | A short text can stand for 2^64 instances |

**For stage 4:**
- **An op's function** gets an `OpCall`. `given(i)` is false for `none`. `make_id(...)` takes numbers and the ids of
  what the element was made from. Results may not depend on the order of ids, as ids differ between depths.
- **A body's type functions:** list the ids of vertices and faces only. Edge and region ids follow from them, so
  `rename` derives them again. What it can't carry over (§3.5) is refused with a message, and the error names the
  group node.
- **A `Ref` to an edge** holds two vertex ids. Give both to `IdList::mention()`.
- **Renaming costs** a build whenever a body leaves the group that made any of it, or goes back in. That happens in
  every run, even if nothing changed. A body that only passes through a group isn't built again. If it shows in the
  times, keep renamed values in the cache under the value's hash, the group node and the direction.
- **The list of ids with another level** is as long as the body when a body from outside is used in a group.
- **Two extrudes in a row** by one node through feedback make the same ids again, as the ids are made from the face.
  The op has to handle finding its own earlier result.
- **`fail(message, input)`** adds the node that the input's value came from, looked for through the groups.
- **Building a fence by hand:** `proc_bench.h` in the tests runs a graph from its text. `write_state()` and
  `hash_state()` give what run C has to save and compare.

**For stage 5:**
- A script is `Definition::is_script` and `script`, without nodes and results. The interface's names have to be
  identifiers; `check()` says so if they aren't.
- A run's error has the instance too (`Error::instance`, `30/9/41`: the group nodes from the root, then the node).

**Tested:** with clang-cl in RelWithDebInfo, in forgedcc's build tree.
- `test_proc_eval` (every row of §3.5's table, two place nodes on the same points, equal content with other levels,
  what runs again after a change, errors, limits, a chain of 200,000 nodes, 20,000 damaged state texts),
  `test_proc_script` and `test_proc_random`, which takes 2 s with 1,500 graphs.
- `test_proc_random --long`, which gave the numbers above in 108 s. It is registered as `test_proc_random_long` with the
  label `long`.
- The four older `test_proc_*`, `test_ident`, `test_dcc_proc`, `test_dcc_proc_pairs` and the scan
  `check_coredcc_includes`.
- The three new tests and `test_proc_text` ran without a finding under ASan and UBSan, in a build made by hand, with 400
  random graphs.

**Not tested:** a Debug build; memory and speed on large values. gcc, cl, Linux and UberTopo's other tests passed later
in [CI](../2026-12-23-bridge-spike-outcome.md#ci), and values with geometry came in stage 4. The reference shares the
ops' functions with the evaluator, so a mistake in an op shows in neither. The random graphs have no copy of generated
ids in the document and no scripts.
