# Pressure test of draft 1 of the plan for wires as copies

Part of [the plan](../2026-12-26-wires-as-copies.md).

Done on 2026-12-26 by an agent that had the plan and the code. It built a throwaway prototype in UberTopo's block
`ubertopo.Generated` and linked it into forgedcc, without changing forgedcc. The prototype isn't kept in the repository.

- **[run]** means that the prototype or forgedcc did it. **[read]** means that it was only seen in the code.
- Inputs: the kept document `power-line-1` (9 poles, 32 wires, 28 tubes), the kept document `building-1`, a line 40 km long on
  uneven ground (4,192 wires, 2,084 tubes), and 120,000 random wires.
- Pictures were drawn on the hardware adapter.
- No permanent unit test was run with the prototype.

## Result

The main idea held. forgedcc drew all 32 wires at once, in the right places, with materials, shadows and cuts, and without a change of its
own. Two of the findings below would have been faults that users see in ordinary work. Neither needs another design.

## What broke

| # | Finding | How serious | Shown | What the plan changes |
|---|---|---|---|---|
| 1 | Each picture with bounced light says "Bounced light leaves copies out: ... it may be wrong on them". The preset `studio` has bounced light by default | High: a warning in every such picture of a power line | run | forgedcc says nothing about copies that are wires |
| 2 | The same warning appears for a building without any wire. forgedcc's `hasCopies` asks whether an object has a list, and the empty list counts | High: it affects every generated object | run | `hasCopies` skips empty lists |
| 3 | A rectangle that selects objects takes the line from the empty air beside a wire. 24 of 24 rectangles of 4 pixels did, up to 6 pixels from the wire, and none had a tube in it | High | run | The block tests the tubes' triangles after the boxes |
| 4 | A cut through a pole reports an overlap "Line, Line" of 1.7 or 4.2 cm², because the earth wires start inside the pole. Without wires there is none | Medium | run | forgedcc leaves out overlaps of a wire with its own object's mesh |
| 5 | The error of a tube isn't always below 1.4 `e`. It was 1.57 `e` for very short wires and 1.46 `e` for very thick ones | Low | run | The limit is for wires with `a` of at least 4 radii |
| 6 | Some steep, tiny or thick tubes fold over themselves: 1,065 of 60,000. The printed cases had `a` below the radius | Low: no real wire is like that | run | Said in the plan. They are drawn as they are |
| 7 | Very long and thin wires reach the limit of 256 pieces. With a radius of 1 mm and spans of 1 to 8 km, the error was up to 47 mm | Low | run | Said in the plan |
| 8 | The member `materials` doesn't list `wire`, though the object's materials do | Low | run | It lists the wires' names too |
| 9 | `document.summary` says `instances: 0` for poles and buildings without wires | Low | run | forgedcc leaves the member out there |
| 10 | The plan didn't say which domain a wire's hit has | Low | read | Face |
| 11 | "Keep the old list" can't be done in `GeneratedPicking`, because blocks share that by content, and the version belongs to one block | Low | read | The list is a member of the block's output |
| 12 | The limits are harder than the plan said. Over 1,048,576 copies the whole object is left out, with its poles. If a plane crosses more than 4,096 copies of an object, all of its crossing copies are left out | Low | read | Both are stated |

Finding 3 breaks a rule that `test_dcc_proc_generated_picking` states: an object is in the region if a face is, and not if only its box is.

## What held

- **A moved pole** [run]:
  - In the kept line and in the long one, 8 wires got another tube and 4 of those another place. No key came or went.
  - In the kept line, undo gave the first list again.
- **Other changes of the graph** [run]:
  - Another seed for the poles' materials kept the list and its version.
  - Another material of the wires kept all tubes.
  - Higher poles changed places only.
- **A graph that fails and is repaired** [run]: the list is empty in between. Then it has a new version with the same keys and tubes.
- **Two blocks with one graph** [run]: they share the mesh, and each has its own list.
- **Outputs without wires, or with wires only** [run]: 0 copies, or 24 copies with bounds and no triangles of the block's own.
- **Clicks** [run]: a click at the middle of each of 24 wires hit that wire.
- **forgedcc's `pickKey`** [run]: on a wire it gives `undefined`, also when `cdcc.pick` gives instance 15 and element 0.
- **Mirrored, stretched and flat objects** [run]:
  - Mirrored and stretched lines drew without a new warning, and a cut gave the same area as before.
  - An object with scale 0 in z drew without an error, and its cut was empty.
- **Ordinary wires** [run]: 40,000 random wires of 20 to 100 m, and with a sag of up to the whole span, were off by at most 1.00 `e`.
- **The rest of forgedcc** [run]: bounds include the wires, the horizontal and vertical cuts fill them, and a missing material gives the usual
  sentence once.
- **Threads** [read]: drawing, picking and the runs of the graph use the block on the document's thread.
- **Picking into a sink of its own** [read and run]: `PickSink::add` takes the instance -1, and `pickScene` asks for no key then.

## Pictures

All are of the kept line.

- **At a bend and at an insulator:** the wires meet at the insulator. From 1 m away there is a small notch where two closed ends meet.
- **Near:** the pieces of a tube are just visible as slight bends. The six sides look round.
- **`inspect`:** wires are dark lines with clean outlines. Far wires are dotted.
- **Far, `studio`:** with 64 samples wires fade evenly. With 1 sample they are dotted.
- **Shadow on the ground:** a row of spots and not a line, with 1 sample and with 64. The wire is thinner than a texel of the shadow map
  [inferred]. The pole's shadow is whole.
- **Cut:** a wire that lies in the plane, or crosses it, is filled.

## Times

Whole requests to forgedcc's headless mode at 1,024 pixels, for the line with 4,192 wires [run]. The machine was busy with other
builds, and each time varied by up to half.

| | With wires | Without |
|---|---|---|
| First picture | 2.0 to 2.2 s | 1.8 to 1.9 s |
| Another picture | 230 to 330 ms | 210 to 290 ms |
| First picture after a moved pole | 390, 440, 650 ms | 390, 410, 410 ms |
| First horizontal cut | 2.0 s | 1.0 s |
| The next one, at another height | 0.9 s | 0.6 s |

- The graph's run after a moved pole took 470 to 510 ms with wires, and the block's mesh with its list 120 ms. Without wires it was 94 to
  139 ms.
- Many different tubes didn't make pictures slow. Cuts became slower. They were measured once.

## Not tested

- The changes to forgedcc and the triangle test for rectangles. They are proposals.
- Script commands that use a rectangle on a line of thousands of wires.
- `Failed` for more than 4,194,304 copies, and both of forgedcc's limits.
- One placement shown by two outputs of a graph at once, and mirrored or flat placements inside a graph.
- An equal tube asked for with another UV set.
