# Pressure test: wires between copied masts

Part of [the plan](../2026-12-29-wires-between-copies.md). Two fresh agents tested drafts 1 and 2 with throwaway prototypes. No permanent test was run.

- **Draft 1** had the ops `assembly.table`, `assembly.place_linked` and `attr.next`. The first four sections are about it.
- **Draft 2** had `assembly.table` and `attr.join_equal`: [below](#draft-2).

## What broke in draft 1

- **Two kinds of mast in one line.** With a tension tower among plain masts, each kind is copied by its own node. The link of a mast before the tower leads to a station, not to a part, and `attr.join` fails with `names a row that from doesn't have, in "next"`.
- **"`assembly.table` alone isn't enough."** It is, with about 14 nodes: each insulator gets a text, the places are joined twice, a text "key/slot" is made on both sides, and `column.lookup` gives the frame of the other end. Stations between corners need their number written out as digits. It made all 18 wires of a line with two kinds of mast (counted, the ends weren't checked).
- **The recipe for a wire within a mast.** `place.connectors` removes `attached_to`, and joining by `connector_of` finds no row. Joining the parts themselves gives wires between their origins, without an error.
- **The recipe for the key.** The join also brings `frame`. Without a prefix that is an error, and with one `place.turn` and `assembly.place` later refuse the table.
- **`attr.next` on two separate rows of masts in one table** links the end of one row to the start of the other: 6 wires instead of 4. With `closed` and two masts every wire is there twice.
- **Masts placed one by one can have `next` today:** `curve.polyline` through the places, and `curve.stations` with `even` and a very large spacing. That gives one station for each point, with the point's name in `corner`.
- **A link column takes 32 bytes for each part,** not 16.

## What survived

- Wire ends met their connectors, with a miss of at most 6e-5 m: for masts on points and on stations, open and closed lines, with poses, a mirrored mast, two insulators for each mast, and one side filtered out.
- The keys of the copies are found after `assembly.table`, also outside the group in which the masts were copied.
- Ids and draw keys were unique, also with a group that is used twice.
- A second run called no op. One changed angle at the end of the line changed 2 of 8 wires and no ids.
- The wires can be put back into the assembly, and the result copied again.
- Linking took about 5 ms more for 10,000 masts of 4 parts: 43 to 44 ms against 37 to 39 ms, and 54 to 55 ms against 49 to 51 ms with poses.

## For the guide

- A table that was taken out and changed can't go back into the same assembly, because its name and ids are there already. The assembly has to be put together again from its tables.

## Not checked

- Groups nested deeper than one level, random graphs, uneven ground, mirrored masts on stations, forgedcc, and undo.

## Draft 2

### What broke

- **"If the author forgets slot, that is an error and not a wrong wire."** With plain masts of two insulators and a tower with one, both wires went to the tower's only insulator, without an error.
- **Empty texts matched each other.** Joining stations by corner matched 9 of 13 rows to one station.
- **A copy of connector as slot** stops with an error after place.mate and place.joint, which drop that column.
- **Not named in the plan:** a mirrored mast gets crossing wires, and a closed line with two masts gets every wire twice.

### What survived

- **80 random lines with 2,242 wires:** none was missing, wrong or doubled, and the worst end was 0.08 mm off. They mixed one and two kinds of mast, open and closed lines, poses, mirrored masts, filtered masts and insulators, and one or two arms with two or three insulators each. The expected pairs were worked out from the order of the places.
- **Other recipes:** from out to in, stays within a mast, a kind without masts, a group used twice, a group in a group, masts placed one by one through a line, wires put back and the whole line copied again.
- **The join equals a search over all pairs** on 60 random graphs, 11 of them with two partners.
- **Cached and fresh runs were equal** after a changed pose on all 80 lines.
- **The key recipe works.** A lamp on a station between the points gets an empty rowKey, because the station has no name.
- **The ops can be added** without moving others, except for the terrain and road lines [read].

### Times

| Op | 1,200 rows | 40,000 rows |
|---|---|---|
| attr.join_equal with two columns, not tuned | 1.6 to 1.8 ms | 52 to 55 ms |
| attr.join | 0.1 ms | 4 to 5 ms |

### Not checked

- What the changes of draft 3 add: one_to_one, ref, and the rule for empty texts.
- The keys in nested groups, uneven ground, forgedcc, and whether turning one arm changes only the wires at its mast.
