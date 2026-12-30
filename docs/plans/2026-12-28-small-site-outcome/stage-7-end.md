# Stage 7: guide, kept texts and the end

Part of the [outcome of plan 9](../2026-12-28-small-site-outcome.md). Built on 2026-12-28.

## What was built

- **The guide for sites:** [procedural-sites.md](../../design/procedural-sites.md). It has the order of the steps, recipes, what each number changes, messages and their cures, and what isn't reported.
- **Three kept texts** in `source/ubertopo/tests/data/proc/kept/`. Every op of plan 9 is in at least one of them.

| Text | What it is | What it has |
|---|---|---|
| `small-site-1` | The graph of the site with other values: a tile of 200 m with samples 4 m apart, everything turned by odd angles | 13 lamps, 3 buildings of different sizes, 4 masts with their own poses, 414 trees, 18 shrubs |
| `small-site-parts-1` | A graph made for this text, with what the site doesn't use | Lists made inside a group, places without a key, a slider, a gate whose joints read `values`, `offsets`, `leasts`, `mosts` and `names` from columns, `times` and `plus`, a mirrored copy, copies of copies, `text_number.add` |
| `hedge-1` | The graph `hedge` of plan 8 | 45 plants and 5 nest boxes |

- **`test_proc_kept_texts`** can now compare outputs of the type `assembly`. Its old rows and hashes didn't change.

## The names were read one last time

Names, inputs, defaults, fields and columns of all new ops agree with the guides and with [ops.md](../2026-12-28-small-site/ops.md). There was no reason to stop. They can't change any more once this is merged ([PD-017](../../procedural-decisions.md)).

One default isn't the safe value: `corridor.keep_clear` has `distance` = 0, because the op can't know a better one for every ground. The guide says to take two spacings.

## Faults put in on purpose

20 faults were put into the ops, one after the other. The kept texts' test found all of them. "Error" means that the run failed.

| Fault | In `small-site-1` | In `small-site-parts-1` |
|---|---|---|
| A turning joint turns the other way | found | found |
| A slider forgets its gap | – | found |
| A mirrored copy isn't marked as mirrored | – | found |
| All parts of a table in one copy get the draw key of the first part | – | found |
| `copy_of` always names the first place | found | found |
| References lead to the first copy | found | found |
| A place draws by the text of its key only | found | found |
| `row.seed` forgets the row | found | found |
| `row.seed` forgets its name | found | found |
| Level ground reaches one spacing instead of two | found | found |
| Slopes 10% steeper | not found | found |
| `ground.drape` forgets `above` | found | found |
| Points of a draped line get other ids | found | not found |
| The drive's bed forgets `above` | found | found |
| `place.joint` forgets `names` | error | error |
| A joint's limits aren't read for each row | – | error |
| A part that stands beside its connector loses that offset in a pose | – | found |
| `plus` is added before `times` | – | error |
| Kept places give way to the drive's bed | found | not found |
| Cut and fill exchanged | – | found |

- **"–"** means that this text doesn't use what is wrong.
- **For one fault the text had to change:** parts that stand beside their connector were added to `small-site-parts-1`.
- **A kept text can't find faults in the check of `corridor.keep_clear`,** because the op gives the same road back. `test_road_keep_clear` has those cases.

## What was tried for the guide

Every recipe ran with the real graph: a shed, a lamp, a mast, other gate and camera angles, a gate of 10 m, a larger compound, and a drive to the store. For the recipes the site's checks looked for parts that stand in each other, hang or are buried, and for plants that are too close. They found none.

**Found on the way:**
- **`ground.drape` refuses a line that it made itself,** with `two points have the key "a~1"`. The cure is to drape the original line, as the site does. It is in the [guide](../../design/procedural-level-ground.md#lines-on-the-ground) now.
- **A drive with a corner of 90 degrees is refused** after draping, because its points are 1 m apart and the drive is 5 m wide. Several points with smaller turns are the cure.
- **A lamp that ends up in the longer drive isn't reported,** like all parts that stand in each other.

## Older ops that no kept text has

13 ops of earlier plans aren't in any kept text: `series.each`, `vec.make2`, `vec.split3`, `column_name.add`, `attr.remove`, `frame.split`, `column.split_frame`, `switch.proto`, `place.move`, `shape.empty`, `switch.body`, `bend_point.add` and `lane_width.add`. All ops of plan 9 are.

**Since 2026-12-29 all 13 are in one:**

- `column_name.add` and `attr.remove` in `mast-line-1` and later ones.
- The other 11 in `curved-street-1`, with `shape.twist` and `shape.bend` ([outcome](../2026-12-29-graph-bending/stage-3-bend.md#the-kept-text)).

## The review of the branch

The whole difference to `master` was searched for leftovers.

- **Nothing was left over:** no `CLAUDENOTE`, no temporary file, no document that no index names, no dead link, no source above 40 KB and no document above 35 KB.
- **Three comments were shortened.** Five more have 6 to 9 lines and stay: `frame.h`, `test_dcc_proc_site.cc`, `test_proc_buildings.cc`, `test_proc_kept_texts.cc` and `test_proc_poses.cc`. Each is the overview at the top of its file, and four of them list the program's options.

## What wasn't checked

- **Tests that ran here:** `test_proc_kept_texts` only, with clang-cl in RelWithDebInfo. This stage changed no other code.
- **CI:** the commit with the kept texts passed on all 11 configurations, so gcc, clang and MSVC give the same hashes, also with the address, undefined and thread sanitizers. The full tier has the tests labelled `long` and `san_slow`, and it passed on all 11 configurations too, with commit `bf6c046`. Only documents changed after that.
- **The recipes in a document or in forgedcc.** They ran as texts. Stages 5 and 6 edited the same lists in documents.
