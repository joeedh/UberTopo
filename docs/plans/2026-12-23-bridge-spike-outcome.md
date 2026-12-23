# Bridge spike: what each stage gave

Status: **in progress**. Of six stages, stage 1 is done. The plan is [2026-12-23-bridge-spike.md](2026-12-23-bridge-spike.md);
section numbers (§) are its.

## Stage 1: IR and text (2026-12-23)
**Built:** `ubertopo_proc` in `source/ubertopo/proc/`, the tests `test_proc_ops`, `test_proc_text`, `test_proc_check` and
`test_proc_hostile`, and the scan `check_coredcc_includes`. The format is described in
[procedural-ir-text.md](../design/procedural-ir-text.md). None of §6's cases came up.

**Different from the plan, or left open by it:**

| Subject | Now | Why |
|---|---|---|
| Reading | The reader accepts only the one form that the writer gives | Then every accepted text comes back with the same bytes, and its hash stands for the graph |
| End of a text | Both texts end with `end` | A text cut off at a line end would otherwise look complete |
| `op` lines, `def` lines | `op` lines go by name; `def` says `group` or `root` | §3.3 didn't say |
| Structural parameters | Lines `param NAME LITERAL` | §3.3's example had none |
| Value parameters | No line in the graph text; every one is in the values text | The op table already says that they exist |
| Inputs of a run | `input ID`, not `input spacing` | Names in coredcc can repeat and hold any character |
| Snapshots | One general form: a type name, a row name, 1 to 4 numbers a row | It covers both the curve and G2's terrain |
| `none` | Only where an op's input is optional, also through groups | §2 asks for `none` but not where it may stand |
| Feedback | One `pair` type for all value types; `check()` compares the types of the two partners | §3.7 left open whether each value type has its own |
| Limits | 8 MB of text, 256 interface sockets on a side, 64 levels of groups, 2^20 outputs in a definition | Checking cycles per socket takes time that grows with the square of the interface. coredcc allows 4,096 sockets |

**Left to stage 3:**
- Scripts aren't in the IR yet.
- Value types have a name and a kind only. The functions that hash a value, list its ids and rename them (§3.1) are
  missing.
- An op's function has the type `void (*)(OpCall &)`, and `OpCall` is only declared.
- A short text can stand for a huge number of instances (2^64 with 65 definitions), so state kept by path needs a limit.

**For stage 2:**
- **Sockets:** `InputDef::default_value` and `ParamDef::default_value` are there to make node types from.
- **Building the text:** keep one `Definition` per `BlockId` at a fixed index in `Program::defs`, one
  `write_definition()` result for each, and call `assemble()` for the whole. `check()` has to run on the whole program,
  since an inner edit can close a cycle further out.
- **Errors:** set `Definition::label` to the block's name. It isn't written, and errors use it.
- **Every input needs a source.** For an input without a link, the bridge writes `value` or `none`. An input of a group
  node without a link takes the interface's default in coredcc, so its value has to be copied from there.
- **To decide:** an optional number input in coredcc always has a literal, so nothing says when it means `none`.
- **Feedback node types** need a coredcc payload type for `pair`. `check()` finds a read without a write, a second write
  and partners of two types, so half of a copied pair is reported.
- **Conversions:** coredcc converts between more types than the IR. `check()` refuses the others as `NoConversion`.

**Tested:** the four tests and `test_ident`, with clang-cl in RelWithDebInfo. The four also ran without a finding under
ASan and UBSan, in a build made by hand. The scan failed on an include planted in `proc/text.cc` and passes without it.
Not run here: gcc, cl, Linux, and `check_shared_symbols`, which needs the objects of all tests.
