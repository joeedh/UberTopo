#include "ubertopo/dcc/proc/plugin_ops.h"

#include "ubertopo/dcc/proc/kit_state.h"
#include "ubertopo/dcc/proc/migrate.h"
#include "ubertopo/dcc/proc/node_types.h"
#include "ubertopo/ident/id.h"
#include "ubertopo/proc/value/datum.h"

#include "coredcc/base/kit.h"
#include "coredcc/command/command.h"

namespace ubertopo::dcc::detail {

namespace cd = coredcc;
using proc::Hash128;
using proc::OpDef;
using proc::OpTable;
using proc::string;
using proc::Vector;
using proc::view;

namespace {

/* What a change comes to. Nothing in it is registered yet. */
struct Change {
  OpTable table;
  /* Of the plugin, as they are in the table. */
  PluginOps own;
  /* By type of the table: whether an op of the plugin has a socket of it. */
  Vector<uint8_t> used;
  /* Names of node types that go. */
  Vector<string> removed;
  /* Indices in the table: new node types, and those with other sockets or parameters than before. */
  Vector<int> added, replaced;
  /* The ops themselves are others than before. */
  bool other_ops = false;

  bool any() const
  {
    return other_ops || removed.size() > 0 || added.size() > 0 || replaced.size() > 0;
  }
};

string plugin_text(std::string_view owner)
{
  return string("the plugin '") + string(std::string(owner)) + "'";
}

cd::Status error(cd::StatusCode code, const string &message)
{
  return cd::Status::error(code, message);
}

/* Everything that a node type is made from, and what check() reads of the op. */
Hash128 signature(const OpTable &table, const OpDef &op)
{
  ident::Hasher128 h(ident::tag::ProcValue);
  const auto socket = [&](const string &name, proc::TypeId type) { h.str(view(name)).i32(type); };
  const auto value = [&](const proc::Value &v) { h.boolean(v.is_none()).h128(proc::Datum(table, v).hash()); };
  h.str(view(op.name)).u32(op.version);
  h.u64(op.inputs.size());
  for (const proc::InputDef &in : op.inputs) {
    socket(in.name, in.type);
    h.boolean(in.optional);
    value(in.default_value);
  }
  h.u64(op.outputs.size());
  for (const proc::OutputDef &out : op.outputs) {
    socket(out.name, out.type);
  }
  h.u64(op.params.size());
  for (const proc::ParamDef &param : op.params) {
    socket(param.name, param.type);
    h.boolean(param.structural);
    value(param.default_value);
  }
  return h.finish();
}

bool same_code(const OpDef &a, const OpDef &b)
{
  return a.fn == b.fn && a.build == b.build && a.tier == b.tier && a.copy_rows_input == b.copy_rows_input;
}

uint64_t build_of(const OpDef &op)
{
  return op.build != 0 ? op.build : uint64_t(reinterpret_cast<uintptr_t>(op.fn));
}

const PluginOps *plugin_of(const ProcOpsExt &kit, std::string_view owner)
{
  for (const PluginOps &p : kit.plugins) {
    if (view(p.owner) == owner) {
      return &p;
    }
  }
  return nullptr;
}

/* The kit whose scope is open has the node type. No kit has none. */
bool owns(const cd::Runtime &rt, const string &node_type)
{
  const cd::Kit *kit = rt.kits().current();
  return kit && rt.kits().ownerOf<cd::NodeTypeRegistry>(view(node_type)) == kit;
}

cd::Status check_idle(const cd::Runtime &rt, const ProcOpsExt &kit, std::string_view owner)
{
  const string what = string("changing the nodes of ") + plugin_text(owner);
  if (kit.in_use > 0) {
    return error(cd::StatusCode::Busy, what + ": a procedural graph is running");
  }
  if (const cd::CommandRegistry *commands = rt.findExt<cd::CommandRegistry>()) {
    return commands->checkIdle(what.c_str());
  }
  return rt.busyIfEvaluating(what.c_str());
}

/* The ops of the product and of the other plugins, those of @p owner in their old place among them. */
cd::Status make_table(const ProcOpsExt &kit, std::string_view owner, std::span<const OpDef> ops, Change &out)
{
  out.table = kit.product();
  out.own.owner = string(std::string(owner));
  string why;
  const auto add_own = [&] {
    for (const OpDef &op : ops) {
      const string what = string("op ") + op.name + " of " + plugin_text(owner);
      if (!op.fn) {
        return error(cd::StatusCode::InvalidArgument, what + " has no function");
      }
      if (kit.product().find_op(view(op.name)) >= 0) {
        return error(cd::StatusCode::AlreadyExists, what + ": UberTopo has an op of that name");
      }
      for (const PluginOps &p : kit.plugins) {
        for (const OpDef &theirs : p.ops) {
          if (view(p.owner) != owner && theirs.name == op.name) {
            return error(cd::StatusCode::AlreadyExists,
                         what + ": " + plugin_text(view(p.owner)) + " has an op of that name");
          }
        }
      }
      OpDef own = op;
      own.build = build_of(op);
      const int index = out.table.add_op(std::move(own), why);
      if (index < 0) {
        return error(cd::StatusCode::InvalidArgument, what + ": " + why);
      }
      out.own.ops.append(*out.table.op(index));
    }
    return cd::Status();
  };
  for (const PluginOps &p : kit.plugins) {
    if (view(p.owner) == owner) {
      CDCC_TRY(add_own());
      continue;
    }
    for (const OpDef &op : p.ops) {
      if (out.table.add_op(op, why) < 0) {
        return error(cd::StatusCode::Internal,
                     string("op ") + op.name + " of " + plugin_text(view(p.owner)) + ": " + why);
      }
    }
  }
  return plugin_of(kit, owner) ? cd::Status() : add_own();
}

/* What differs from the ops of today. Doesn't ask coredcc whether it can be done. */
void compare(const cd::Runtime &rt, const ProcOpsExt &kit, std::string_view owner, Change &out)
{
  const PluginOps *old = plugin_of(kit, owner);
  const size_t old_count = old ? old->ops.size() : 0;
  out.other_ops = old_count != out.own.ops.size();
  for (size_t i = 0; i < old_count; i++) {
    const string name = node_type_name(old->ops[i].name);
    bool stays = false;
    for (const OpDef &op : out.own.ops) {
      stays = stays || op.name == old->ops[i].name;
    }
    if (!stays && owns(rt, name)) {
      out.removed.append(name);
    }
  }
  for (const OpDef &op : out.own.ops) {
    const int index = out.table.find_op(view(op.name));
    const OpDef *was = nullptr;
    for (size_t i = 0; i < old_count; i++) {
      was = old->ops[i].name == op.name ? &old->ops[i] : was;
    }
    const bool same_signature = was && signature(out.table, *was) == signature(out.table, op);
    out.other_ops = out.other_ops || !same_signature || !same_code(*was, op);
    if (!owns(rt, node_type_name(op.name))) {
      out.added.append(index);
    }
    else if (!same_signature) {
      out.replaced.append(index);
    }
  }
}

/* Everything that can be known to go wrong. */
cd::Status plan(cd::Runtime &rt, const ProcOpsExt &kit, std::string_view owner, std::span<const OpDef> ops, Change &out)
{
  CDCC_TRY(make_table(kit, owner, ops, out));
  compare(rt, kit, owner, out);
  if (!out.any()) {
    return cd::Status();
  }
  CDCC_TRY(check_idle(rt, kit, owner));
  const cd::NodeTypeRegistry &types = rt.ext<cd::NodeTypeRegistry>();
  const ProcSnapshots &snapshots = kit.ops.snapshots;
  out.used.resize(size_t(out.table.type_count()));
  for (uint8_t &u : out.used) {
    u = 0;
  }
  for (const OpDef &op : out.own.ops) {
    CDCC_TRY(check_op(rt, out.table, snapshots, op, out.used));
  }
  for (const string &name : out.removed) {
    CDCC_TRY(types.checkRemove(view(name)));
  }
  for (int i : out.replaced) {
    CDCC_TRY(types.checkReplaceType(node_type_to_check(rt, out.table, snapshots, *out.table.op(i))));
  }
  for (int i : out.added) {
    const OpDef &op = *out.table.op(i);
    const string name = node_type_name(op.name);
    if (const cd::Kit *other = rt.kits().ownerOf<cd::NodeTypeRegistry>(view(name))) {
      return error(cd::StatusCode::AlreadyExists, string("op ") + op.name + " of " + plugin_text(owner) +
                                                      ": the kit '" + other->name() +
                                                      "' has the node type " + name);
    }
    CDCC_TRY(types.checkDef(node_type_to_check(rt, out.table, snapshots, op)));
  }
  return cd::Status();
}

cd::Status register_types(cd::Runtime &rt, const ProcOpsExt &kit, const Change &change)
{
  cd::NodeTypeRegistry &types = rt.ext<cd::NodeTypeRegistry>();
  for (const string &name : change.removed) {
    CDCC_TRY(types.remove(view(name)));
  }
  if (change.added.size() > 0 || change.replaced.size() > 0) {
    const cd::KitScope scope(rt, rt.kits().find(kProcKit));
    CDCC_TRY(add_socket_types(rt, change.table, change.used));
  }
  for (int i : change.replaced) {
    CDCC_TRY(types.replace(node_type(change.table, kit.ops.snapshots, *change.table.op(i))).status());
  }
  for (int i : change.added) {
    CDCC_TRY(types.add(node_type(change.table, kit.ops.snapshots, *change.table.op(i))).status());
  }
  return cd::Status();
}

/* The table of the change is the kit's from now on. */
void use(cd::Runtime &rt, ProcOpsExt &kit, Change &change)
{
  kit.before.push_back(std::make_unique<const OpTable>(std::move(kit.ops.table)));
  kit.ops.table = std::move(change.table);
  kit.ops.revision++;
  rt.ext<Migrations>().use_plugins(kit.ops.table, kit.product().op_count());
  for (size_t i = 0; i < kit.plugins.size(); i++) {
    if (kit.plugins[i].owner == change.own.owner) {
      if (change.own.ops.size() > 0) {
        kit.plugins[i] = std::move(change.own);
      }
      else {
        kit.plugins.erase(kit.plugins.begin() + ptrdiff_t(i));
      }
      return;
    }
  }
  if (change.own.ops.size() > 0) {
    kit.plugins.push_back(std::move(change.own));
  }
}

/* After an error in the middle: no op and no node type of the plugin is left. */
void take_off(cd::Runtime &rt, ProcOpsExt &kit, std::string_view owner, const Change &failed)
{
  cd::NodeTypeRegistry &types = rt.ext<cd::NodeTypeRegistry>();
  const auto remove = [&](const Vector<OpDef> &ops) {
    for (const OpDef &op : ops) {
      const string name = node_type_name(op.name);
      if (types.find(view(name)) && owns(rt, name)) {
        (void)types.remove(view(name)); /* the first error is the one to tell */
      }
    }
  };
  remove(failed.own.ops);
  if (const PluginOps *old = plugin_of(kit, owner)) {
    remove(old->ops);
  }
  Change none;
  (void)make_table(kit, owner, {}, none); /* the others were in a table already */
  use(rt, kit, none);
}

} // namespace

cd::Status check_plugin_ops(cd::Runtime &rt, std::string_view owner, std::span<const OpDef> ops)
{
  const ProcOpsExt *kit = rt.findExt<ProcOpsExt>();
  if (!kit) {
    return ops.empty() ? cd::Status() :
                         error(cd::StatusCode::FailedPrecondition,
                               plugin_text(owner) + " has nodes of procedural graphs, which need the kit " + kProcKit +
                                   ": it isn't loaded");
  }
  Change change;
  return plan(rt, *kit, owner, ops, change);
}

cd::Status set_plugin_ops(cd::Runtime &rt, std::string_view owner, std::span<const OpDef> ops)
{
  ProcOpsExt *kit = rt.findExt<ProcOpsExt>();
  if (!kit) {
    return check_plugin_ops(rt, owner, ops);
  }
  if (!rt.kits().current() && (!ops.empty() || plugin_of(*kit, owner))) {
    return error(cd::StatusCode::FailedPrecondition,
                 string("set_plugin_ops: the scope of no kit is open, which has to own the nodes of ") +
                     plugin_text(owner));
  }
  Change change;
  CDCC_TRY(plan(rt, *kit, owner, ops, change));
  if (!change.any()) {
    return cd::Status();
  }
  if (cd::Status s = register_types(rt, *kit, change); !s.ok()) {
    take_off(rt, *kit, owner, change);
    return s;
  }
  use(rt, *kit, change);
  return cd::Status();
}

bool has_plugin_ops(const cd::Runtime &rt, std::string_view owner, std::span<const OpDef> ops)
{
  const ProcOpsExt *kit = rt.findExt<ProcOpsExt>();
  if (!kit) {
    return ops.empty();
  }
  Change change;
  if (!make_table(*kit, owner, ops, change).ok()) {
    return false;
  }
  compare(rt, *kit, owner, change);
  return !change.any();
}

} // namespace ubertopo::dcc::detail
