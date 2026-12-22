# An unwrap makes its layout the active UV set when there is none

Status: **built** (2026-12-22), approved by the owner. v2, after its fresh-context review. See "As built".

- **Asked for by:** forgedcc (its `docs/plans/2026-12-22-active-uv-set.md`, "For ubertopo-1").
- **Why:** forgedcc draws a UV Map with no set name, and a Flat Image Texture with nothing linked to Vector, from the
  block's active UV set (coredcc's `activeAttributes.uvSet`). After an unwrap that set is empty, so drawing warns "has no
  active UV set" until a script sets the name. Blender makes a model's first UV map active.

## The rule

- After a successful `ubertopo.complex.unwrap`, if the block's active UV set is empty, it becomes the unwrapped layout's
  name.
- **The layout need not be new.** Unwrapping an existing layout again on a block with no active set also makes it
  active. The proposal names a layout the unwrap creates, but the need is the same: something to draw from.
- **A name already set stays,** even one that names no layout (a "ghost" name, which `renameLayout` can make real). An
  unwrap never replaces a name someone set. The owner agreed (2026-12-22).
- **Skipped, and the unwrap still succeeds,** where the name can't be kept:
  - the host hasn't registered coredcc's active attributes (`coredcc.ActiveAttributes` is not an attachment type: a
    host without scene types);
  - the block's names are unread: written by a newer coredcc, or damaged. `setActiveAttribute` refuses those, and an
    unwrap shouldn't fail on them.
- A refused or failed unwrap changes no name: the name is set last, after `uv::unwrap` succeeds.
- **Any other error from the sub-command fails the unwrap,** as in `deleteLayout` and `renameLayout`. coredcc then takes
  back the sub-command and the command's transactions together.

## How

- `ComplexUnwrap::edit` runs `core.attribute.setActive` as a sub-command after the unwrap, as `layouts_detail::run` does
  for `deleteLayout` and `renameLayout`. It is in the same undo step, so one undo takes back the layout and the name.
- `register_complex_unwrap` calls `coredcc::registerActiveAttributeCommands`, which registers the command once, so a host
  that registers only the unwrap still has it.
- A new output, `madeActive` (bool): whether this unwrap set the name.
- The command's description says so.

## Tests

- **`test_dcc_unwrap`, `test_active_set`,** with scene types unless said:
  - a new layout becomes active (`madeActive`). It is one history step, with two journal steps and one sub-command. Undo
    clears the name and the layout, and redo puts both back;
  - unwrapping another layout, or the same one again, doesn't take over, and adds no sub-command;
  - `deleteLayout` of the active layout clears it (`wasActive`). Undo and redo through all four steps check the name at
    each;
  - a name set before, here one no layout has ("ghost"), stays;
  - an existing layout, unwrapped on a block with no name, becomes active;
  - a refusal (no layout name) leaves no name;
  - unread names, an opaque attachment of the type: the unwrap works and leaves them;
  - without scene types: the unwrap works and sets nothing. The other unwrap tests run so too.
- **`test_dcc_render`, `test_active_set`:** it set "main" after unwrapping "main", which now changes nothing. It now
  checks that the unwrap made "main" active, and sets "light".
- **`test_dcc_random`:** each unwrap checks `madeActive` and the name against the name before. Its blocks have a Color
  name from the start, so the attachment is never made or removed there; `test_active_set` covers that.

## Risks

- **Block snapshots (none):** coredcc warns that a first name adds an attachment, after which a block-snapshot step
  recorded earlier can't restore. That is about `setActiveAttribute` called directly. Through the history, the name is
  undone before any earlier step restores.

## Review (fresh context, 2026-12-22)

It confirmed the undo order (sub-commands undone first, redone first), the failure paths, the registry test, the
unread test through public calls, and that registering `core.attribute.setActive` twice is harmless. Taken:

- The block-snapshot risk doesn't apply. The risk above is rewritten.
- `test_dcc_render`'s `test_active_set` would no longer show that setActive works. It sets another name now.
- `test_dcc_random` didn't check the new name. It does now.
- The undo wording was wrong: the name is a sub-command of the same history step, not part of a journal step.
- A TooLarge case can't be made small, so refusals are tested through canRun only. coredcc tests taking back
  sub-commands itself.
- Unexpected errors from the sub-command fail the unwrap (in "The rule").
- Added: deleting the active layout after an unwrap, unread names, and the same layout again.

Not taken: a file round trip of the name. The attachment's saving is coredcc's, and coredcc tests it.

## As built

- `dcc/complex_unwrap.h`: `unwrap_detail::should_activate`, the sub-command after the unwrap, the `madeActive` output,
  and registering `core.attribute.setActive`.
- **Mutants:** the name never set, always set, set without the registry check, and set without the unread check: all
  four are caught by `test_dcc_unwrap`.
