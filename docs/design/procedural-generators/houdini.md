# Procedural generators: what to take from Houdini

Part of [procedural-generators.md](../procedural-generators.md): its section 7, with the sources it cites.

## 7. Houdini

| Houdini idea | Our verdict | Why we decided this |
|---|---|---|
| Copy to Points with per-point attributes [15] | **Now** (`place.at`) | We consider Copy to Points the best pattern for instancing. The piece attribute of the node matches variants by value, not position. |
| Instance attributes: orientation, scale, pivot and others [16] | **Now, smaller** | Houdini has many overlapping instance attributes with an order of precedence. We need only one transform. |
| Packed primitives [17] | **Now** (`Proto`, `Place`) | A packed primitive shares geometry that stays read-only until unpacked, and `body.realize` works the same way. |
| Groups [18] | **Now, as flag columns** | Flag columns can pass on a selection such as "the front faces". We reject element-number patterns. |
| PolyExtrude's outputs for front, back and side [19] | **Now** | The `extrude` op tags its faces in the same way. |
| Scatter [20] | **Now, changed** | Houdini's points can shift when the input changes. A world grid keeps our points in place. |
| Sweep [21] | **Now, smaller** | We take the frame rule now and add the per-station scale and twist later. |
| Resample [22] | **Now** (`curve.stations`) | The op spaces stations evenly along a curve and keeps the station numbers anchored. |
| Switch, Merge | **Now** (both are built) | `switch` chooses by value. `merge` keeps the ids of the rows and rejects a row that appears in both tables. |
| Sort | **Reject** | No op may depend on the position of a row, and no id may come from that position. |
| For-Each over pieces [23] | **Later** (`group.map`, stage 5) | Most nodes already take whole collections. We reject the renumbering that For-Each performs. |
| Attribute Wrangle [24] | **Later** (the script language) | Until the script language exists, graphs use `column.*` and `attr.join`. The graph for `layout.grid` needs 26 nodes. |
| Boolean [25] | **Later** | We already have a boolean op. We should copy the seam and inside/outside groups of Houdini. |
| Attribute Transfer [26] | **Later** | The Houdini node matches by distance. Our `attr.join` matches exactly by Ref and covers G1 to G5. |
| Heightfield masks and layers [27] | **Later** | Masks are a good model for terrain synthesis, but G3 only imports heights. |
| Digital assets: a network with a chosen interface | **Now** (`group`) | The design already has groups. Version pinning needs extra work in coredcc. |
| Parameter expressions that read other nodes | **Reject** | Such expressions create hidden dependencies, which DEC-025 forbids. |
| `@ptnum` and element numbers as identity | **Reject** | A single insertion upstream changes every later number. |

**Without the script language,** the stage 0 nodes have to cover per-element formulas. If G1 needs more than
about ten math nodes in a row anywhere, that is a reason to bring a small expression node forward. The openings of a
facade need 5 in a row.

## Sources

Read directly on 2026-12-20.

SideFX documentation, under https://www.sidefx.com/docs/houdini/ :
15 `nodes/sop/copytopoints.html`, 16 `copy/instanceattrs.html`, 17 `model/packed.html`, 18
`model/groups.html`, 19 `nodes/sop/polyextrude.html`, 20 `nodes/sop/scatter.html`, 21 `nodes/sop/sweep.html`, 22
`nodes/sop/resample.html`, 23 `nodes/sop/block_end.html`, 24 `nodes/sop/attribwrangle.html`, 25
`nodes/sop/boolean.html`, 26 `nodes/sop/attribtransfer.html`, 27 `heightfields/index.html`.
