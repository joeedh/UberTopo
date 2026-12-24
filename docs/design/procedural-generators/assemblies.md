# Procedural generators: assemblies

Part of [procedural-generators.md](../procedural-generators.md): its section 5, with the sources it cites. A **proposal**: only a part
of the placement record is built. It is plan 4 of the [tasklist](../../plans/procedural-tasklist.md), which is in progress.

## 5. Assemblies

### Onshape and SolidWorks compared

| Topic | Onshape | SolidWorks | Better for generators |
|---|---|---|---|
| What a mate joins | Two mate connectors: frames on or between entities [1][2] | Usually the geometry itself: faces, edges, planes; also named mate references with up to three entities [6] | Frames |
| Mates per pair | Exactly one, whose type gives the free motion [1] | Often about three, each removing part of the motion, by Onshape's own account [3] | One typed mate |
| Types | Fastened, revolute, slider, cylindrical, planar, pin slot, ball, parallel; also tangent and width [1] | Geometric mates, limit mates, and mechanical ones such as hinge, gear, screw and slot (†, help search) | About equal in reach |
| Limits | Per free motion of the mate [1] | Limit distance and limit angle mates; the help advises using few, as they solve slowly [7] | Onshape's, as plain data |
| Coupled motion | Relations between mates: gear, rack and pinion, screw, linear [4] | Mechanical mates | Relations; not needed yet |
| Solving | Not verified | All mates at once, in any order; the help warns against loops and redundant mates [7][8] | Neither: directed placement first |
| Rigid sets | Group; it goes by part origins and ignores geometry changes [5] | Rigid subassemblies (unverified) | A subtree does this |
| A referenced face disappears | The connector loses its reference. The repair tool can't replace connectors [9] | The mate dangles and needs a new face; many can be fixed at once [10] | Neither |
| A part is replaced | Mates are reapplied. By a staff forum answer, that needs matching internal ids; explicit connectors are the usual workaround [11] | Mates can reattach by entity name [12] | Both work best with **names** |
| Editing in context | A saved context, updated only on command [13] | Updates while the assembly is open; references can be locked or broken [14] | Explicit update |

### Does "Onshape is better in some respects" hold?
- **Yes, for the model.** One typed mate per pair is less data, can't contradict itself within a pair, and
  states the free motion directly. That motion is what a joint needs.
- **Yes, for editing in context.** An explicit context fits DEC-025: a dependency is a wired input, never a
  hidden one.
- **No, for surviving changes.** Onshape's connectors still rest on faces and edges unless someone places them
  with care, and its repair tool leaves them out. SolidWorks has named references and broader tools for
  replacing them.
- **No, for closed loops.** One mate per pair doesn't remove loops through several parts. Those need a solver
  in either program.

### Recommendation
- Take Onshape's mate, and take naming from both. **Connectors are always declared and named by the graph that
  makes the part.** None is inferred from a face.
- A connector's frame is computed from the part's parameters. If the part changes, the frame follows, and the
  mate names the same connector.
- A missing name is an error that says which part and which connector. Nothing silently attaches to another
  one.

### Minimum version
- **One placement record:** id, parent, prototype, transform, mirrored flag, attributes. Instances, assemblies
  and joints all use it. Scattered objects use the same record in flat arrays, usually with one shared parent.
- **Mates:** fastened (stage 2), then revolute and slider with values and limits (stage 5). The other types
  differ only in which motions are free, so they can be added as data.
- **Directed:** each part has one parent. A value outside its limits is an error.
- **Loops are reported** with the path of parts, like untagged cycles in a graph.
- **Joint motion is an input of the run.** The skeletal system in coredcc (PD-001) or a simulation can supply
  it.

### What waits
- A solver for closed loops, relations such as gears, tangent and width mates.
- Attaching parts by searching for matching geometry, as Onshape's Replicate does. `place.connectors` covers
  the need with names.
- Editing one part against another in the editor.

## Sources

Read directly on 2026-12-20, except where marked. † means read through a search summary only: SolidWorks help
pages didn't load, and the Onshape pages so marked weren't opened.

1. Onshape, Mates: https://cad.onshape.com/help/Content/Assembly/mates.htm
2. Onshape, Mate connector: https://cad.onshape.com/help/Content/mateconnector.htm
3. Onshape blog (marketing): https://www.onshape.com/en/blog/build-assemblies-faster-mate-connectors
4. Onshape, Relations: https://cad.onshape.com/help/Content/Assembly/relations.htm
5. Onshape, Group: https://cad.onshape.com/help/Content/Assembly/group.htm . Replicate (§5):
   https://cad.onshape.com/help/Content/Assembly/replicate.htm
6. † SolidWorks, Mate References: https://help.solidworks.com/2025/English/SolidWorks/sldworks/c_Mate_References_Overview_SWassy.htm
7. † SolidWorks, Best Practices for Mates: https://help.solidworks.com/2023/english/SolidWorks/sldworks/c_best_practices_for_mates_swassy.htm
8. † SolidWorks, Mates: https://help.solidworks.com/2021/English/SolidWorks/sldworks/c_Mates_Overview_Assemblies.htm
9. † Onshape, Repairing: https://cad.onshape.com/help/Content/Document/repairing.htm
10. † SolidWorks, Mates to Dangling Geometry: https://help.solidworks.com/2021/english/SolidWorks/sldworks/c_Example_Mates_to_Dangling_Geometry.htm
11. † Onshape, Replace instance: https://cad.onshape.com/help/Content/Assembly/replace_instance.htm ; forum:
    https://forum.onshape.com/discussion/15231/how-to-keep-the-mates-when-i-do-a-replace-instance
12. † SolidWorks, Replace: https://help.solidworks.com/2025/english/SolidWorks/sldworks/hidd_dve_replace_comps.htm
13. † Onshape, Modeling in context: https://cad.onshape.com/help/Content/Assembly/modeling_in_context.htm
14. † SolidWorks, Update Path:
    https://help.solidworks.com/2020/English/SolidWorks/sldworks/c_Understanding_the_Update_Path.htm ; locking and breaking: https://help.solidworks.com/2020/english/SolidWorks/sldworks/t_locking_and_breaking_external_references.htm
