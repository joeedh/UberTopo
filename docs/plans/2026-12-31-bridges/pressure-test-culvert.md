# Culverts: the pressure test before stage 4

Part of the [plan](../2026-12-31-bridges.md), section "Culverts". Done on 2026-12-31 with a throwaway prototype, before the op is built.

- **Result:** the construction holds. A culvert is a gap in the road that is closed again above the water. No other construction was found that is better.
- **Changes needed:** the gap has to be wider than the plan said, and `water.crossings` has a fault that makes the tunnel too low. The op takes a table instead of one gap.
- **Marks:** [run] means that a throwaway program showed it, [read] that it is in the code, [reasoned] that nobody ran it.

## The claims

| # | Claim | Result |
|---|---|---|
| 1 | The top of the culvert continues the dam without a visible step | Held [run]. The slope can have a slight crease |
| 2 | The abutments of the gap are the side walls, and end cleanly in the slopes | Held [run] |
| 3 | The body is closed, and the full check accepts it | Held [run] |
| 4 | Low and high dams, bends, grades, crossfall, changing lanes and different slopes all work | Held [run] |
| 5 | The gap is only as wide as the river at the road's line | **Broke** [run]. The dam's slopes then stand in the water |
| 6 | Water and bed go through, and nothing else stands in the water | Held [run] with the wider gap |
| 7 | The graph gets position, width and roof from the water | Held [run], but the roof was too low because of a **fault** in `water.crossings` |
| 8 | The ground stays below the top of the culvert | **Broke for wide tunnels** [run]: it can come through the slopes, never through the lanes |
| 9 | One road can have a bridge and a culvert | Held [run], if the two are found one after the other |
| 10 | One gap and one roof as inputs are enough | **Broke** [read]. Several culverts would need a group for each row. A table is simpler |
| 11 | The cross sections of the deck can be used as they are | **Broke** [run]. They have to be measured on the slopes and head walls too |

## What was run

The prototype made the part above the tunnel as an op. All else came from the real ops, but for a copy of `water.crossings` with its fault repaired. Every body had the full check.

| Kind of road | Tried | Made | Culverts | Wrong |
|---|---|---|---|---|
| Margin 0.5 m | 275 | 267 | 340 | 0 |
| No margin | 132 | 130 | 165 | 0 |
| Margin 3 m | 88 | 86 | 109 | 0 |
| Ground tilted by up to 20% across the road | 165 | 130 | 161 | 0 |
| Road up to 9 m higher | 165 | 158 | 197 | 0 |
| Bends with a radius of 15 to 40 m | 165 | 162 | 203 | 3 |
| Rivers three times as wide | 132 | 129 | 162 | 0 |
| Hardly any earth above the roof | 132 | 128 | 162 | 0 |
| **All** | **1,254** | **1,190** | **1,499** | **3** |

- **Each kind** mixes slanted and winding rivers, a river crossed twice, two rivers close together or far apart, wide roads, lanes that change their width, hilly and rough ground, and rivers near the edge of the tile.
- **The 3 wrong ones** are good bodies, but useless tunnels. The river only touches the dam's slope and turns back, so there is water on one side only.
- **Not made, 64:** 29 because a slope doesn't meet the ground, 26 because the ground is too steep for the river or the road, 7 because the river is too close to the edge of the tile, and 2 by the culvert, because the road is too low.
- **Lakes:** 40 more roads gave 30 culverts without a fault in the bodies. They are up to 72 m wide, and many don't reach from one shore to the other.
- **A cut beside a culvert** doesn't occur: `water.crossings` raises the road above the ground there, so it becomes a dam.

| Measured on all 1,499 | Result |
|---|---|
| Step on the lanes, where dam and culvert meet | 0.9 mm at most |
| Step on the slopes there | 3.6 mm at most |
| Depth of a slit there | 7.6 mm at most |
| Ends of the culvert inside the dam | At least 1.3 mm below its surface, nowhere outside |
| Top from the road's own surface | 6.6 mm at most |
| Crease in the slope at the joint | Half below 1.6 degrees, 90% below 4.9, at most 28.5 |
| Side walls in the water | None |
| Free height | Never more than 1 mm less than asked |
| Earth above the roof, at the lowest lane | 0.18 to 23 m |
| Dams | Up to 24.5 m high |
| Tunnels, along the river | 5.4 to 78 m |
| Visible height of the head wall | Half below 0.7 m, 90% mostly below 2 m, at most 11 m |

The head wall is high where the foot of the slope is far above the roof, as on a steep bank.

## What broke, and what to do

### The gap has to be as wide as the water from foot to foot

- **The plan's gap is too narrow** unless the river is square to the road. Water under the slopes, for a river with a bed 3 m wide:

  | Off square | 0° | 15° | 30° | 45° | 60° |
  |---|---|---|---|---|---|
  | Dam 1.5 m high | 0 m² | 17 | 43 | 65 | 95 |
  | Dam 6 m high | 0 m² | 70 | 104 | 142 | 203 |

- **`water.crossings` already gives the right gap,** the narrowest one that keeps the dam dry. Only its margin of 3 m is too much for a culvert, and 0.5 m is enough. So the remark in stage 2, that its gap is too long for a culvert, was wrong.
- **The price is a wide tunnel.** Width on flat ground with a road of 7 m, a fill of 2 and a margin of 0.25 m, for the same river:

  | Off square | 0° | 15° | 30° | 45° | 60° |
  |---|---|---|---|---|---|
  | Dam 1.5 m high | 3.5 m | 9 | 15.5 | 24.5 | 39 |
  | Dam 3 m high | 3.5 m | 11 | 19 | 30 | 48 |
  | Dam 6 m high | 3.5 m | 14 | 25.5 | 42 | 69 |
  | Dam 10 m high | 3.5 m | 18.5 | 35 | 58 | 97 |

- **In the random roads** half of the tunnels were wider than 11 m, and 10% wider than 22 m (margin 0.5 m).
- **Better:** lead the river square under the road, with points of its own line. Otherwise use a bridge [reasoned].
- **Walls along the river** would make narrow tunnels, but need slanted abutments. They are "Not in this plan".

### `water.crossings` can give a level that is too low

- **Repaired** on 2027-01-01 in stage 2 ([outcome](stage-2-crossings.md)). The rest of this section describes it as it was found.
- **This was a fault in stage 2.** It looks for water in rounds, while the slopes get wider. A place inside a stretch that is already found isn't looked at again. So `level` misses the higher water upstream that the wider slopes reach later.
- **A case:** a river with a bed 4 m wide goes square under a road that is 8 m above the ground. The ground falls along the river. `level` is too low by:

  | The ground falls by | 1% | 2% | 4% |
  |---|---|---|---|
  | Margin 0.5 m | 0.16 m | 0.31 m | 0.59 m |
  | Margin 3 m | 0.14 m | 0.28 m | 0.52 m |

- **In random roads** it was up to 0.45 m.
- **For a culvert** the roof is too close to the water, by the same amount. For a bridge the lanes still have their room, and only the room beside them is smaller [reasoned].
- **Repair, tried in a copy of the op:** when nothing changes any more, look at all places inside the stretches again with the last slopes. If the level rises by more than 1 mm, go on with the rounds. Then `level` was at most 1 mm too low in all roads.
- **Adding the missing height to `room` isn't enough,** as the road rises and its slopes get wider again [run].
- **Results of existing graphs can change,** as some roads get a little higher.

### The ground comes through the slopes of wide tunnels

- **Why:** the slope above the tunnel goes evenly from one side to the other. The bank between them can be higher.
- **How often:** in 345 of 1,499 culverts by more than 2 cm. With a margin of 0.5 m it was 70 of 340, half of them by less than 11 cm and the worst by 2.5 m. The worst of all was 6.2 m, on tilted ground.
- **It depends on the width,** in a run of 82 culverts with the first head walls:

  | Width | Culverts with ground above the slope | Most |
  |---|---|---|
  | Below 8 m | 0 of 21 | |
  | 8 to 12 m | 3 of 20 | 0.13 m |
  | 12 to 20 m | 10 of 27 | 0.53 m |
  | 20 to 30 m | 5 of 9 | 0.51 m |
  | More than 30 m | 3 of 5 | 2.75 m |

- **It looks** like a mound of grass on the slope [reasoned]. The bodies stay valid, and the tunnel stays open.
- **What to do:** limit the width (see the first question below).

### Head walls and cross sections

- **Head walls have to be straight in plan.** The first prototype put them exactly where the slope is `wall_height` above the roof. That is a wavy line. Now a straight line from side to side is moved toward the road until the slope is high enough everywhere.
  - If this line would come closer than 25 cm to the lanes, the wall follows the wavy line. That was so for 4 of 680 walls.
- **Cross sections** have to fit within 5 mm on the lanes, the slopes and the head walls. `deck_cuts()` only looks at the lanes.
  - Between two sections the distance has to be measured every 0.5 m. With only three places, 3 of 162 culverts in the widest rivers were up to 8 cm off.

## How the graph finds everything

**One culvert or several:**

1. `water.crossings` with `margin` 0.5 and `room` = free height + `wall_height` + 0.05 m, or more for more earth.
2. `curve.raise`, `corridor.fit` and `corridor.place` as for a bridge.
3. The roofs are the column `level` plus the free height, with `attr.get` and `column.math`.
4. `corridor.culvert` gets the table and the roofs.

**A bridge over one river and a culvert over another:**

1. `water.crossings` with the room and margin of the bridge. `filter` with `column.is` keeps the row with the key `river`, and `curve.raise` raises the road for it.
2. `water.crossings` again on the raised line, with the room and margin of the culvert. This table has all gaps. `curve.raise` raises the road for them.
3. `corridor.fit` gets the second table. `filter` splits it into the bridge and the culverts.
4. `corridor.deck` and `corridor.supports` have to name the gap of the bridge. Without a name they take the culverts too.

- **No op or input is missing,** apart from `corridor.culvert` itself.
- **150 roads this way:** 147 had a culvert, and 3 only a bridge, which worked too. No dam stood in water, and every free height was kept.
- **Finding both at once and merging the tables broke:** in 15 of 150 roads a dam stood in water, and 4 culverts had too little free height. The ramp of the bridge raises the road at the culvert, and its slopes get wider.
- **The bridge's gap comes from the second table,** so its margin is the smaller one.

**When the river moves:** it was moved in steps of 1.7 m and raised by 0.1 m each time, 7 places for each of 6 roads. All 42 were right. All faces but at most 8 kept their ids from one step to the next. New ones appear only where a cross section is added. One run took about 1 second with the full check, for the whole graph.

## The design that remains

```text
op corridor.culvert 1 in corridor:corridor in gaps:coll in roofs:column in wall_height:float=0.3 in material:string="concrete" out shape:shape
```

- **`gaps`** is a table with the keys of gaps of the corridor, and **`roofs`** the height of the roof for each row, like `heights` of `curve.raise`. An empty table gives an empty shape.
- **The top** follows lanes and slopes, with their materials. Its ends are 5 cm inside the dam and 2 cm below its surface.
- **The roof** is flat. The head walls are upright and straight in plan, with an upper edge that follows the slope.
- **Side walls and wing walls** are those of the gap. Nothing has to be added.
- **Refused:** a lane less than `wall_height` + 5 cm above the roof, with the missing height and the place. A key that the corridor doesn't have.
- **Before or with it:** the repair of `level` in `water.crossings`.

## Questions for the owner

Answered on 2027-01-01: question 1 with a; question 2 with c, and with a if a prototype shows that c fails; question 3 by putting the repair into stage 2.

1. **May a culvert be as wide as the water makes it?**
   - **a. The op refuses one wider than an input `most_width`, by default 12 m, and the error suggests a bridge or a river that is square to the road. Recommended,** as wide ones look like a low bridge, and ground comes through their slopes. In the random roads it would refuse nearly half of the culverts.
   - b. Any width, with a note in the guide.
2. **How should the head wall look?**
   - **a. Straight in plan, with an upper edge that follows the slope and so is slightly uneven. Recommended.** It is what the prototype makes.
   - b. A level upper edge, with a wall that is wavy in plan.
   - c. A level wall that stands a little above the slope. It wasn't tried.
3. **Should the repair of `water.crossings` be a pull request of its own?**
   - **a. Yes, before stage 4. Recommended,** as it changes the height of some roads with bridges too.
   - b. Together with stage 4.

## Limits

- The opening is rectangular and square to the road. The tunnel has no floor of its own.
- A river that only touches the dam gets a tunnel with water on one side.
- With flat shading the single faces of the slope can be seen above a tunnel, and the crease at the joint.
- Lakes get wide culverts. A bridge is better.

## What was not checked

- The real op, which doesn't exist yet, and the permanent tests.
- Anything drawn by forgedcc. The pictures came from a simple program.
- `most_width`, a level raised wall, and a head wall moved back behind a bump in the ground.
- A drive's mouth beside a culvert, and tiles of 2 km.
- Compilers other than clang-cl on Windows.
