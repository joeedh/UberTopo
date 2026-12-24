#pragma once

/* coredcc's commands on a list parameter, and undoable changes of one value, by a path that starts at a graph's own
 * block: "nodes[#10].params.corners". */

#include "proc_graph_rig.h"

#include "coredcc/command/list_commands.h"
#include "coredcc/command/set_property.h"

namespace {

inline cd::Context inside(Doc &d, const Graph &g)
{
  cd::PointerRef r;
  r.data = d.lib.data(g.h);
  r.type = cd::StructId::of(cd::kGraphDefType);
  r.owner = cd::OwnerKey::ofBlock(g.id);
  cd::Context c(&d.rt, &d.lib, r);
  c.setExecutor(&d.executor);
  return c;
}
/* One undo step. @p command is core.list.insert, remove or move. */
inline bool edit_list(Doc &d, const Graph &g, const std::string &path, const char *command,
                      std::initializer_list<Doc::Arg> args)
{
  cd::Context c = inside(d, g);
  const cd::CommandDef *def = d.rt.ext<cd::CommandRegistry>().find(command);
  UT_CHECK(def != nullptr);
  cd::PropertyBag in = def->newInputs();
  UT_CHECK(ok(in.set("path", cd::PropValue::ofString(path))));
  for (const Doc::Arg &a : args) {
    UT_CHECK(ok(in.set(a.name, a.value)));
  }
  return ok(d.executor.run(c, *def, std::move(in)).status());
}
inline bool set_value(Doc &d, const Graph &g, const std::string &path, const cd::PropValue &v)
{
  cd::Context c = inside(d, g);
  return ok(cd::setValueUndo(c, path, v));
}
/* A redo runs the command again, and so looks its path up. */
inline bool redo_inside(Doc &d, const Graph &g)
{
  cd::Context c = inside(d, g);
  return ok(d.executor.redo(c));
}

} // namespace
