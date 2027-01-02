# The text of a procedural graph

Status: **built** (2026-12-23), by the [bridge spike](../plans/2026-12-23-bridge-spike.md) and the [evaluator
core](../plans/2026-12-23-evaluator-core-outcome.md). The [placement record](../plans/2026-12-24-placement-record-outcome.md) added types and ops
(2026-12-24), and left the grammar as it was. Since plan 5, later versions still read what this one wrote (see ["Old texts"](#old-texts)). A whole
example is `facade.graph.txt` with `facade.values.txt` in `source/ubertopo/tests/data/proc/`, and one with placements is `placement.graph.txt`
with `placement.values.txt`. The code is `source/ubertopo/proc/`; its grammar in short form is in `proc/text/format.h`.

A procedural graph is written as two texts:

- The **graph text** lists the ops that run and the links between the ops.
- **The values text** has everything a user changes without changing the graph: parameters, literals, the inputs of the
  run, and curves or terrain taken from a document. It names the graph text it belongs to by hash. The samples of a large
  grid are the exception: the text names them by hash, and they are in a file (see "Grids").

## One text for a program

- Two programs that mean the same have the same bytes. The order in which someone made nodes or links doesn't show.
- The reader enforces this. It reads a text, checks it, writes it again and compares. A text in another order, with
  another spacing or with `1.50` for `1.5` is refused, and the error shows the line as it should be.
- So any text the reader accepts comes back unchanged, and a hash of the text can stand for the graph.

## Lines

- Every line ends with a newline (never with a carriage return), also the last one.
- Tokens are separated by exactly one space. A line that belongs to a definition is indented by 2, one that belongs to
  a node by 4.
- There are no comments and no empty lines.
- Both texts end with the line `end`. A text that was cut off is therefore always noticed.

## The graph text

```
ubertopo-proc 1
op body.make 1
op num.clamp 1
op num.scale 2
def d1 group
  in 811 float "height"
  in 812 float "limit"
  out 902 body "body"
  out 903 float "a \"quoted\" name"
  node 41 body.make
    size = 57 y
  node 57 num.scale
    param mode up
    x = in 811
  node 60 num.clamp
    x = value
    limit = in 812
  result 902 = 41 body
  result 903 = 60 y
def d2 root
  in 2 int "count"
  out 3 body "body"
  node 20 group d1
    811 = in 2
    812 = none
  result 3 = 20 902
end
```

| Line | Meaning | Order |
|---|---|---|
| `op NAME VERSION` | An op that some node uses, and the version it was written for | By name. Unused ops aren't listed |
| `def LABEL group` or `def LABEL root` | Starts a definition. Labels are `d1`, `d2`, ... | Depth first from the root, following group nodes by id; each after those it uses, so the root is last. Unused definitions aren't written |
| `def LABEL script` | Starts a definition that is a script (see "Scripts"). It has no nodes and results | As above; never the root |
| `text "SCRIPT"` | The script, one string in quotes | After the outputs |
| `in ID TYPE "NAME"` | An interface input of the definition | By id, before the outputs |
| `out ID TYPE "NAME"` | An interface output | By id, before the nodes |
| `node ID OP` | A node that runs an op | Nodes go by id |
| `node ID group LABEL` | A node that stands for a whole definition | |
| `param NAME LITERAL` | A structural parameter | In the op table's order, before the inputs |
| `NAME = SOURCE` | An input of an op's node | In the op table's order |
| `ID = SOURCE` | An input of a group node, by the definition's interface id | By id |
| `result ID = SOURCE` | What an interface output gives | By id, after the nodes |

A source is one of:

| Source | Meaning |
|---|---|
| `in 811` | The definition's own input 811 |
| `57 y` | Output `y` of node 57 |
| `20 902` | Output 902 of the group node 20 |
| `value` | A literal. The values text has it |
| `none` | Nothing is given |

- **Every input, structural parameter and output has its line.** Nothing is left to a default, so a default that
  changes in the op table can't change an old graph without anyone noticing.
- **Value parameters have no line** in the graph text. The op table says that they exist, and the values text has them.
- **Ids** go from 1 to 2^52 - 1. Nodes and interface sockets of one definition share them, as in coredcc.

## The values text

```
ubertopo-run 1
graph efd8d0b881c9bb4c14c049f2421629a2
value d1/57.factor 1.5
value d1/60.x -0
value d3/21.812 0.1
value d3/4 3
input 1 2.5
input 7 none
curve d3/31.block 5b2c...
  point 00000000000000010000000000000002 0 0 0
  point 00000000000000010000000000000003 4 0.5 -1e-09
end
```

The example belongs to the graph `kSampleGraph` in `source/ubertopo/tests/support/proc_rig.h`. The curve's hash is cut
short here.

| Line | Meaning |
|---|---|
| `graph HASH` | The hash of the exact graph text. Another graph's values are refused |
| `value ADDRESS LITERAL` | A value parameter, or an input or result whose source is `value` |
| `list ADDRESS TYPE COUNT FIELD...` | A parameter that is a list: its type, how many entries it has, and the names of the type's fields |
| `row LITERAL...` | One entry of the list above it: a literal for each field |
| `input ID LITERAL` or `input ID none` | An input of the root, by its interface id. All of them are listed |
| `TYPE ADDRESS HASH` | A snapshot parameter: data copied from a document. The hash is checked on reading |
| `ROW ID NUMBER...` | One element of the snapshot above it, with its persistent id |
| `grid ADDRESS TYPE HASH ROWS COLUMNS` | A parameter that is a grid: its type, the hash of its samples, and its size |
| `row NUMBER...` | One row of the grid above it, with a number for each column. Only a grid of at most 4,096 samples has them |

- **Addresses:** `d1/57.factor` is a parameter or an input of node 57, `d3/21.812` an input of a group node, and
  `d3/4` the result 4.
- **Order:** the `value` and `list` lines follow the graph text, mixed; the parameters of a node come before its inputs. Then come the
  inputs, then the snapshots and grids, mixed, in the graph text's order.
- The value text must contain every value. A missing value is an error, as is one the graph has no place for.

### Lists

```
value d1/29.closed true
list d1/30.corners corner 2 at key
  row 0 0 1
  row 0.5 0 2
```

The type `corner` has a field `at` of type `vec2` and a field `key` of type `int`.

- **The names of the fields** stand in the type's order. They let a person read the rows. The reader refuses other names, another
  order, another type and another number of rows.
- **A list without entries** has its first line and no rows.
- **At most 65,536 entries,** also after an op joined two lists.
- **Keys:** a type may name one of its fields, an int or a string, as the key. Two entries with one key are an error that names both,
  counted from 0: `d1/30.corners: entries 1 and 4 have the key 7`. The keys 0 and `""` mean that the entry has none.
- **An input of the root** whose type is a list can only be `none`, as a list isn't a literal.
- **Words that no snapshot type can have as its name:** `value`, `input`, `graph`, `end`, `list`, `grid` and `row`.

### Grids

A grid is rows × columns of numbers without ids, such as heights, densities or masks (PD-012, PD-015).

```
grid d1/5.heights samples 38db011d1d8361281a4324e09c337406 2 3
  row 1 2 3
  row 4 5 6
grid d1/6.heights samples 88aa... 1000 1000
```

The second hash is cut short here.

- The text includes the rows of a grid with up to 4,096 samples and omits the rows of any larger grid. The reader refuses a small grid
  without rows, and also a large grid with rows, so each program still has exactly one text.
- **The size:** at most 2^24 samples (4,096 × 4,096). The text writes a grid without samples as `0 0`, and the reader refuses a size where only one of the two numbers is 0. A parameter
  that nobody set holds the empty grid `0 0`.
- **What the reader checks:** the hash of the rows, if there are any. For a large grid it can't notice a wrong hash or size. The run
  notices when it gets the samples.
- **NaN and infinity** are refused, in the text and in a file.

**The file of a large grid** is called `HASH.grid`, with the hash as it is in the text (32 hexadecimal digits). `write_grid()` makes one, and
`FolderData` reads those of a folder (`proc/value/data_source.h`).

```
ubertopo-grid 1
size 1000 1000
```

- After the newline of the second line come the samples, row by row, each as a double of 8 bytes, little-endian. Nothing follows them.
- So the file has the same bytes on every platform. It has to be copied as a binary file, without converting line endings.
- The file doesn't have the type's name, so one file can serve two types.
- A saved run is a graph text, a values text and a folder with these files. An example of the two texts is `terrain_road.graph.txt` with
  `terrain_road.large.values.txt` in `source/ubertopo/tests/data/proc/`; `test_proc_terrain_proof` makes the folder.

**When a run asks for the samples** (`RunOptions::data`):

- Only when it calls an op that has the grid, and once for each hash in a run. A result from the cache doesn't need them, nor does
  an op that nothing uses.
- It compares the hash and the size with the text. If they differ, or if there are no samples, the run fails with the error `Data`. The error
  names the node, the hash and the reason, and nothing of that op is put into the cache.

## Literals

| Type | Form |
|---|---|
| `bool` | `true` or `false` |
| `int` | Decimal, 64 bits |
| `float` | The shortest decimal form that reads back to the same bits, as `std::to_chars` writes it: `0.1`, `-0`, `1e-04`. NaN, infinity and numbers beyond a double's range are refused |
| `string` | In quotes, see below |
| `vec2`, `vec3`, `vec4` | Their floats, separated by a space |
| an enum | The item's name |

- **In quotes,** `"` and `\` get a backslash, a newline is `\n`, a tab `\t`, and any other control character `\xNN`. All
  other bytes stay as they are, so UTF-8 can be read. Nothing else may be escaped.
- **Other types have no literals.** A value of theirs only comes from a node. A `Ref` can't be a parameter either
  (DEC-025).

## Types and links

- Built in: `bool`, `int`, `float`, `string`, `vec2`, `vec3`, `vec4`, and `pair`, which only feedback nodes use.
- Registered in the op table by name: enums, opaque types such as a body, `Ref` types, snapshot types (a row name and
  1 to 4 numbers a row), list types, and grid types. The reader and the evaluator know nothing else about them.
- **`coll` and `column`** are opaque types that come with `proc/nodes/columns/` (`add_collection_ops`): a collection of rows with named columns, and
  the values of one column. They have no literals, so a collection never stands in a text. It comes from an op, for example `NAME.rows`.
- **`frame` and `proto`** are opaque too (`add_frame_ops`, `add_prototype_ops`; [procedural-placements.md](procedural-placements.md)): a position with a
  turn, and a part that can be placed many times. They have no literals. A frame that is known in advance is a node `frame.make` with literals of
  type `vec3`.
- **The list types `connector` and `column_name`** are for the parameters of `proto.make.TYPE` and `attr.remove`. A connector's `name` is its key. Its
  position and its two directions are vectors:

  ```
  list d3/102.connectors connector 2 name kind at x z
    row "foot" "base" 0 0 0 1 0 0 0 0 -1
    row "wire" "wire" 0 0 0.5 1 0 0 0 0 1
  ```

- **The list type `text_number`** (plan 8) gives a number to each text, for `column.by_text`. Its key is the text, for example the name of a species.
- **`row`** (plan 9) is opaque: one row of a collection, for the inputs of groups (below).
- **The list type `place_point`** (plan 9) has the fields `key`, `x`, `y` and `direction` in degrees, for `place.points`.
- The enum `mate` has only the item `fastened`. The enum is a structural parameter of `place.mate`, so the graph text has the line `param type fastened`.
- **The enum `joint`** (plan 9) has the items `revolute` and `slider`, for the structural parameter `type` of `place.joint`.
- **The list type `pose`** (plan 9) has the fields `joint` (the key), `column`, `times` and `plus`, for [`assembly.place`](procedural-assembly-copies.md).
- **The list type `column_pair`** has the fields `column` (the key) and `other`, for [`attr.join_equal`](procedural-assembly-copies.md#wires-between-copies). An empty `other` means the same name.
- **A list type** (`OpTable::add_list`) has a name and fields. A field has a type with literals, so there are no lists in lists (PD-014)
  and no `Ref` fields. No field can be called `length`, `active` or `before`.
  - A list is a value parameter of an op, or a value on links, also through groups. It is never a structural parameter, and it
    can't be fed back.
  - Each list type has an op `NAME.add` with the optional input `before`, an input for each field and the output `items`. It adds one
    entry to a list. A field that is an enum is a value parameter of that op.
  - A list type can also have an op `NAME.rows` (`add_list_rows`). It makes a collection from a list, with a row for each entry and a column
    for each field. An enum becomes a column of strings with the items' names.
  - An op that works on a list has a parameter of the type and an optional input `before`. Its entries are those of `before`, then
    its own (`OpCall::records()`).
  - An entry's key names the elements that are made from it, or its place in the joined list if it has no key. Entries with keys can
    be moved, added and removed, and the elements of the others keep their ids. This holds within one op's node.
- **A grid type** has only a name. It is allowed only as a value parameter of an op, which reads it with `OpCall::grid()`. It is refused as a
  structural parameter, on links, as an interface socket, as a list's field, in feedback and in a state.
- A link needs the same type at both ends. The only conversions are int to float and float to int, done by the run side. A group with a `row` input is the one exception.
- **A group that runs once for each row:** a definition can have one input of the type `row`. The text has nothing new for it.
  - If a `coll` is linked to that input, the group runs once for each row, and its outputs are columns with the collection's ids.
  - If a `row` is linked to it, the group runs once.
  - A column can hold `float`, `int`, `bool`, `string`, `vec3`, `frame` and `proto`. A link to an output of another type is an error.
  - The root can't have a `row` input, and no definition can have a `row` output.
  - Neither the group nor a group inside it can have feedback, since all rows would share one state.
- `none` is allowed for an op's optional input. An input of a definition accepts `none` when everything it feeds does.
  A result is never `none`.

## Feedback

Every type that may be fed back has two ops, `feedback.read.TYPE` and `feedback.write.TYPE`:

```
  node 10 feedback.read.float
    initial = in 5
  node 11 num.add
    a = 10 value
    b = in 5
  node 12 feedback.write.float
    pair = 10 pair
    value = 11 sum
```

- The `pair` link says which write belongs to which read. Each read needs exactly one write, of its type, in the same
  definition.
- A write has no outputs, so the loop above is no cycle in the graph. The value goes back between two runs.

## Switches

Every type that may be switched has an op `switch.TYPE` (`OpTable::add_switch`). The text shows it as any other op:

```
  node 12 math.compare
    param op greater
    a = in 1
    b = value
  node 13 switch.body
    choice = 12 flag
    no = 10 body
    yes = 11 body
```

- `value` is `yes` if `choice` is true, and `no` otherwise. It is that value itself, with its ids.
- **A run evaluates only the chosen side,** and `choice` first.
- **The checks look at both sides.** Both need a link or a literal, and a cycle or a wrong type is refused on either.
- **Feedback that only the other side needs is frozen:** its state stays as it is until the side is chosen again (PD-013).
- More than two choices are a chain of switches.
- Snapshots, grids and `pair` can't be switched. Lists can.

## Scripts

A definition can be a script instead of nodes. Whoever uses it can't tell: a group node stands for it as for any other.

```
def d1 script
  in 1 float "width"
  in 2 int "count"
  out 8 float "gap"
  text "posts = count + 1;\ngap = width / posts;"
```

- The sockets of a script node act as the signature of the script, which reads inputs and assigns outputs by name. So names have to be identifiers
  (letters, digits and `_`, not starting with a digit), and no two sockets of the script may have the same.
- Script sockets can only have the types `int` and `float`. The script computes with floats, and links convert as elsewhere.
- **The text has one form,** the quoted string. Spaces inside the script count: two scripts that differ in a space have
  different hashes, though their values are the same.
- **It is turned into nodes** (`math.add`, `math.sub`, `math.mul`, `math.div`) when a program is checked and again when
  it runs. The `op` lines list those ops, so the script's hash covers their versions.
- The current script language comes from the spike and will be replaced. The language has `name = expression;` with `+ - * /`, numbers and
  parentheses. `proc/graph/script.h` has its grammar.
- **An error** names the definition and the line and column in the script: `line 9, d1: script line 2, column 13: ...`.
- Files without scripts are written as before, with the same hashes.

## What is checked

- **Where:** `check()` checks a program, whoever made it, and `read_graph()` calls it. `check_values()` does the same
  for the values. An error names the definition and the node, and the line if it is about one.
- **Cycles are per socket.** An output of a group that doesn't depend on one of its inputs may feed that input.
- **Limits** (`proc::Limits`): 8 MB of text, 256 interface sockets on a side, groups nested 64 deep, 2^20 outputs in one
  definition. No function in `proc/` recurses, so neither nesting nor a long chain of nodes can use up the stack.
- The reader does not limit the number of instances that a graph stands for. 64 definitions that each use the one before twice are a short,
  correct text with 2^64 instances. The evaluator counts its steps and stops at a limit (`proc::RunLimits`).

## Hashes

- **Of the graph text:** over its exact bytes. The values text uses it, since its addresses contain labels.
- **Of a definition:** over its text without labels, the versions of its ops, and for each group node the hash of the
  definition it uses. It stays the same when the numbering shifts, and changes with anything inside. It doesn't change when a
  plugin's op gets another function: that is in the cache's keys only ([`OpDef::build`](procedural-plugin-ops.md)).
- The hash of a snapshot covers the type's name, the ids, and the bits of the numbers.
- **Of a list:** over the type's name, the names of the fields, the number of entries, and each value: the bits of a number, and
  the name of an enum's item. The text doesn't have it. A list hashes the same as a parameter and on a link.
- **Of a grid:** over the rows, the columns and the bits of the samples, without the type's name. `0` and `-0` are different samples. An op's
  key in the cache has the type's name, this hash, and the size as the text says it.

## Old texts

**Later versions read a text as long as every op in it still has the version that the text names.** Since 2026-12-30 only saved documents are promised to load for good ([PD-054](../procedural-decisions/from-pd-050.md#pd-054-the-migrations-plan-is-approved-2026-12-30)): their nodes are [migrated](procedural-migrations.md), and those of a text aren't. Before that, PD-017 promised it for texts too.

- **A migrated document gives a new text,** with another hash.
- **The result may change** ([PD-052](../procedural-decisions/from-pd-050.md#pd-052-old-graphs-may-give-another-result-and-are-migrated-2026-12-30), since 2026-12-30). Before that, it had to stay the same.
- **The tests still compare the result,** so that it doesn't change by accident. They compare the faces with their ids, draw keys, rooms, positions, classes, materials, thickness and extra columns, the same wires, and the same placements. For tables they also compare the rows, with their ids, draw keys and columns. The hash of a whole value isn't compared, since it depends on how the value is stored.
- **Not tested,** because no kept text has them yet: grids in files, snapshots, feedback and refs from a document. Neither are scripts, whose language will be replaced.
- **Texts made before 2026-12-24** aren't covered. They are made again from their documents.

Code changes affect the hashes as follows:
- **A text names each op with its version, and has a line for each input and parameter.** The reader refuses another version, and a text with a line too few or too many.
- **[procedural-migrations.md](procedural-migrations.md) says how to change an op.** If a kept text has it, the text is written again from the kept document of the same name. Its results must stay equal, unless the change was meant to change them.

**The test:**
- `source/ubertopo/tests/data/proc/kept/` has the texts of two buildings, `building-1` and `house-1`, since plan 6 also `power-line-1`, `barriers-1` and `joined-pole-1`, since plan 7 `terrain-road-1`, since plan 8 `stand-1`, since plan 9 `hedge-1`, `small-site-1` and `small-site-parts-1`, since the wires between copied masts `mast-line-1`, since `merge` `mast-line-merged-1`, since `assembly.merge` `mast-line-one-1`, since `shape.bend` `curved-street-1`, since `place.twist` and `place.bend` `curved-parts-1`, since `curve.chords` `road-barrier-1`, and since `profile.pick` `outline-house-1`. They are copies of the texts in the folder above, which may still change with their documents. `small-site-1` has the graph of `small_site` with other values and a smaller tile. `small-site-parts-1` has no original there: it was made for what the site's graph doesn't use.
- `test_proc_kept_texts` reads them, runs them, and compares the results with hashes in the test. It also has the hash of each file.
- `kept/documents/` has saved documents, which `test_dcc_proc_generated_kept` loads ([procedural-generated-block.md](procedural-generated-block.md#old-documents)).
- `test_shape_all_ops` compares every op's version, inputs, outputs and parameters with `all_ops.txt` in the folder above.
- **Only a new version of an op is a reason to write a file again** (see above). No program writes to that folder. If a file doesn't load for any other reason, the code is wrong and not the file.
- **If a result differs,** find out why. If the change is meant, put the new values into the test's table and say why in the commit. If not, the code is wrong.
- **To add one,** copy a text there under a new name, add its name to the test's table, and take the other values of the row from `test_proc_kept_texts --describe`. Do this when an op that isn't in any of the files is finished. Add a document with the same graph too ([how](procedural-generated-block.md#old-documents)).
