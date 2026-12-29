# Procedural generators: what to take from Houdini

Part of [procedural-generators.md](../procedural-generators.md): its section 7, with the sources it cites.

## 7. Houdini

| Idea | Verdict | Reason |
|---|---|---|
| Copy to Points with per-point attributes [15] | **Now** (`place.at`) | The best pattern for instancing. Its piece attribute matches variants by value, not position |
| Instance attributes: orientation, scale, pivot and others [16] | **Now, smaller** | Houdini has many overlapping ones with an order of precedence. We need one transform |
| Packed primitives [17] | **Now** (`Proto`, `Place`) | Shared geometry that can't be edited until unpacked, which is how `body.realize` works |
| Groups [18] | **Now, as flag columns** | Useful for passing on "the front faces". Element-number patterns are rejected |
| PolyExtrude's outputs for front, back and side [19] | **Now** | `extrude` tags its faces the same way |
| Scatter [20] | **Now, changed** | Its points can shift when the input changes. A world grid keeps them |
| Sweep [21] | **Now, smaller** | Take the frame rule and the per-station scale and twist later |
| Resample [22] | **Now** (`curve.stations`) | Even spacing along a curve, but with anchored station numbers |
| Switch, Merge | **Now** (both are built) | Choice by value. `merge` keeps the ids of the rows, and a row in both tables is an error |
| Sort | **Reject** | No op may depend on a row's place, and no id comes from it |
| For-Each over pieces [23] | **Later** (`group.map`, stage 5) | Most nodes already take whole collections. Its renumbering is rejected |
| Attribute Wrangle [24] | **Later** (the script language) | Until then: `column.*`, `attr.join`. `layout.grid` takes 26 nodes |
| Boolean [25] | **Later** | Ours exists. Its seam and inside/outside groups are worth copying |
| Attribute Transfer [26] | **Later** | Matches by distance. `attr.join` by Ref is exact and covers G1 to G5 |
| Heightfield masks and layers [27] | **Later** | Masks are a good model for terrain synthesis. G3 only imports heights |
| Digital assets: a network with a chosen interface | **Now** (`group`) | Already in the design. Version pinning is extra work in coredcc |
| Parameter expressions that read other nodes | **Reject** | Hidden dependencies, against DEC-025 |
| `@ptnum` and element numbers as identity | **Reject** | One insertion upstream changes everything after it |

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
