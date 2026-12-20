# Procedural systems: decisions

The owner's decisions on the procedural systems, newest last. Work items are in the
[master tasklist](plans/procedural-tasklist.md).

- Each entry quotes the owner. Readings and consequences are marked as such, and are open to correction.
- Earlier decisions stay where they are: DEC-025 (scripting, cycles, feedback edges, determinism tiers, wired
  IDs) and DEC-027 (where the evaluator lives) in [decisions.md](decisions.md), with the owner's words in
  [procedural-core.md](design/procedural-core.md) §2.

## PD-001: The skeletal system lives in coredcc, deformation in UberTopo (2026-12-20)

> ok for the skeletal system, I suppose it should live in coredcc with deformation code in ubertopo. we
> already plan to author the graphs there anyway. we'll design the exact system later.

- **Decided:** the skeletal system is in coredcc, and the code that deforms geometry is in UberTopo. The exact
  design comes later.
- **Reading:** "skeletal system" covers skeletons, poses, animation curves and their editing.
- **Consequence of DEC-027:** UberTopo's deformation code can't include or link coredcc, so it takes the pose as
  plain data (joint transforms and weights, say).
- **For the later design:** a simulation that runs without coredcc can't evaluate a skeleton. It would need poses
  baked beforehand or supplied by the simulation itself.

## PD-002: Randomness in a group comes from an explicit seed input (2026-12-20)

> group randomness comes from an explicit seed yes.

- **Decided:** a group's randomness is driven by a `seed` input, not by the group instance's path.
- **Why:** group instances with equal inputs can then share cached results. With path-based seeding they never
  could.
- **Consequence:** two instances with the same seed and inputs come out identical.
- **Proposed, not decided:** the editor gives each new instance its own seed.
- **Changes** [procedural-core.md](design/procedural-core.md) §3.6, which keyed randomness by op site.

## PD-003 to PD-008: The minimum set of generators (2026-12-20)

> yes to all six

The answer is to six questions put to the owner on [procedural-generators.md](design/procedural-generators.md)
(its §8). Each question came with a recommendation, and "yes" accepts it. The wording below is mine.

### PD-003: The minimum set, with buildings first
- The set, in order: simple building, barriers and power lines, terrain tile with one road, vegetation stand,
  small fenced site.
- The first generator is the simple building.

### PD-004: Building interiors are empty, with one region per storey
- Walls are single faces that carry a thickness attribute, so an open window leads into a room.
- The generator states the occupancy of each region (DEC-028).

### PD-005: Operators that make a new body may use the bulk builder
- Operators that change an existing body stay plain functions over `Editor<C>`.
- The rule in `CLAUDE.md` is reworded to say so.

### PD-006: The straight skeleton comes right after the minimum set
- Until then, pitched roofs work only on rectangular plans, and other footprints get flat roofs.

### PD-007: Water comes after the straight skeleton
- Bodies of water are in the requirements, so this is a known gap until then.

### PD-008: Generators build in `Lattice` coordinates
- Booleans take only `Lattice` operands.
- **Still to design:** how the quantum is chosen for each prototype and body.

## PD-009: Fastening and mating are one op, `place.mate` (2026-12-20)

> yes that makes sense

- This answers "should `place.fasten` and `place.mate` be one op?"
- Stage 2 ships `place.mate` with the fastened type only. Stage 5 adds revolute and slider, with values and
  limits.
