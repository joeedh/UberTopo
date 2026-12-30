/* One saved node: what its steps can do to it, running them, and checking what they gave. */

#include "ubertopo/dcc/proc/migrate.h"

#include "ubertopo/dcc/proc/kind.h"
#include "ubertopo/dcc/proc/read_definition.h"
#include "ubertopo/ident/id.h"

#include "coredcc/graph/node_type.h"

namespace ubertopo::dcc {

namespace cd = coredcc;
using proc::string;
using proc::TypeKind;
using proc::view;

/* ---- what a step can do ---- */

namespace {

using Type = cd::PropValue::Type;

string named(const char *what, std::string_view name)
{
  return string(what) + " " + proc::make_string(name);
}

/* Removes the elements for which @p gone is true, and gives their number. */
template <typename List, typename Gone> int remove_if(List &list, const Gone &gone)
{
  int removed = 0;
  for (int i = int(list.size()) - 1; i >= 0; i--) {
    if (gone(list[i])) {
      list.remove_at(i);
      removed++;
    }
  }
  return removed;
}

void set_value(cd::NodeValues &values, std::string_view name, const cd::PropValue &v)
{
  remove_if(values, [&](const cd::NodeValue &old) { return view(old.name) == name; });
  if (!v.isUndefined()) {
    cd::NodeValue made;
    made.name = proc::make_string(name);
    made.value = v;
    values.append(std::move(made));
  }
}

/* The value of that name which is in use, or null. */
const cd::NodeValue *used(const cd::NodeValues &values, std::string_view name)
{
  for (const cd::NodeValue &v : values) {
    if (view(v.name) == name && !v.off) {
      return &v;
    }
  }
  return nullptr;
}

template <typename List> void rename(List &list, std::string_view old_name, std::string_view name)
{
  for (auto &item : list) {
    if (view(item.name) == old_name) {
      item.name = proc::make_string(name);
    }
  }
}

constexpr const char *kReplaced = ", because another one has the name now";

} // namespace

void StepNode::set_input(std::string_view name, const StepValue &value)
{
  set_value(work_->state(id_).literals, name, value.get());
}

void StepNode::set_input_if_unset(std::string_view name, const StepValue &value)
{
  if (!used(work_->state(id_).literals, name)) {
    set_input(name, value);
  }
}

void StepNode::set_param(std::string_view name, const StepValue &value)
{
  set_value(work_->state(id_).params, name, value.get());
}

void StepNode::set_param_if_unset(std::string_view name, const StepValue &value)
{
  if (!used(work_->state(id_).params, name)) {
    set_param(name, value);
  }
}

void StepNode::link(std::string_view input, const StepNode &from, std::string_view output)
{
  auto &links = work_->change.links;
  remove_if(links, [&](const cd::LinkState &l) { return l.to == id_ && view(l.toKey) == input; });
  cd::LinkState made;
  made.id = cd::LinkId{work_->new_id(output, "to", input, from.id_.value ^ id_.value)};
  made.from = from.id_;
  made.fromKey = proc::make_string(output);
  made.to = id_;
  made.toKey = proc::make_string(input);
  links.append(std::move(made));
}

void OldNode::rename_input(std::string_view old_name, std::string_view name)
{
  if (old_name == name) {
    return;
  }
  work_->drop_input(id_, name, kReplaced);
  rename(work_->state(id_).literals, old_name, name);
  for (cd::LinkState &l : work_->change.links) {
    if (l.to == id_ && view(l.toKey) == old_name) {
      l.toKey = proc::make_string(name);
    }
  }
}

void OldNode::swap_inputs(std::string_view a, std::string_view b)
{
  const auto swapped = [&](string &name) {
    if (view(name) == a) {
      name = proc::make_string(b);
    }
    else if (view(name) == b) {
      name = proc::make_string(a);
    }
  };
  for (cd::NodeValue &v : work_->state(id_).literals) {
    swapped(v.name);
  }
  for (cd::LinkState &l : work_->change.links) {
    if (l.to == id_) {
      swapped(l.toKey);
    }
  }
}

void OldNode::rename_param(std::string_view old_name, std::string_view name)
{
  if (old_name == name) {
    return;
  }
  work_->drop_param(id_, name, kReplaced);
  rename(work_->state(id_).params, old_name, name);
  rename(work_->state(id_).refs, old_name, name);
}

void OldNode::rename_output(std::string_view old_name, std::string_view name)
{
  if (old_name == name) {
    return;
  }
  work_->drop_output(id_, name, kReplaced);
  for (cd::LinkState &l : work_->change.links) {
    if (l.from == id_ && view(l.fromKey) == old_name) {
      l.fromKey = proc::make_string(name);
    }
  }
}

void OldNode::param_to_input(std::string_view param, std::string_view input)
{
  work_->drop_input(id_, input, kReplaced);
  cd::NodeState &n = work_->state(id_);
  if (const cd::NodeValue *v = used(n.params, param)) {
    const cd::PropValue value = v->value;
    set_value(n.literals, input, value);
    set_value(n.params, param, cd::PropValue());
  }
}

cd::PropValue OldNode::input(std::string_view name, const StepValue &otherwise) const
{
  const cd::NodeValue *v = used(work_->state(id_).literals, name);
  return v ? v->value : otherwise.get();
}

cd::PropValue OldNode::param(std::string_view name, const StepValue &otherwise) const
{
  const cd::NodeValue *v = used(work_->state(id_).params, name);
  return v ? v->value : otherwise.get();
}

void OldNode::convert(std::string_view name, cd::PropValue (*function)(const cd::PropValue &))
{
  cd::NodeState &n = work_->state(id_);
  for (cd::NodeValues *values : {&n.literals, &n.params}) {
    /* Of several values that aren't of one type, coredcc uses one. Two that become one type can't both stay. */
    for (cd::NodeValue &v : *values) {
      if (view(v.name) == name) {
        v.value = function(v.value);
      }
    }
    for (int i = int(values->size()) - 1; i >= 0; i--) {
      const cd::NodeValue &v = (*values)[i];
      bool again = false;
      for (int j = 0; j < i; j++) {
        again = again || ((*values)[j].name == v.name && (*values)[j].value.type() == v.value.type());
      }
      if (view(v.name) == name && (again || v.value.isUndefined())) {
        values->remove_at(i);
      }
    }
  }
}

void OldNode::drop(std::string_view name)
{
  cd::NodeState &n = work_->state(id_);
  set_value(n.literals, name, cd::PropValue());
  set_value(n.params, name, cd::PropValue());
  remove_if(n.refs, [&](const cd::NodeState::Ref &r) { return view(r.name) == name; });
  remove_if(work_->change.links, [&](const cd::LinkState &l) { return l.to == id_ && view(l.toKey) == name; });
}

void OldNode::become(std::string_view op, uint32_t version)
{
  cd::NodeState &n = work_->state(id_);
  n.typeName = string(kProcPrefix) + proc::make_string(op);
  n.typeVersion = version;
  work_->became = true;
}

NewNode OldNode::add(std::string_view op, uint32_t version, std::string_view name)
{
  constexpr double kApart = 220; /* so that an editor doesn't draw them in one place */
  cd::NodeState n;
  n.id = cd::NodeId{work_->new_id("node", op, name, 0)};
  n.typeName = string(kProcPrefix) + proc::make_string(op);
  n.typeVersion = version;
  const cd::NodeState &beside = work_->state(id_);
  n.pos[0] = beside.pos[0] + kApart * double(detail::node_count(work_->change));
  n.pos[1] = beside.pos[1];
  const cd::NodeId id = n.id;
  work_->change.added.append(std::move(n));
  return NewNode(*work_, id);
}

void OldNode::move_links(std::string_view output, const NewNode &to, std::string_view to_output)
{
  for (cd::LinkState &l : work_->change.links) {
    if (l.from == id_ && view(l.fromKey) == output) {
      l.from = to.id_;
      l.fromKey = proc::make_string(to_output);
    }
  }
}

void OldNode::fail(std::string_view text)
{
  work_->fail(proc::make_string(text));
}

namespace detail {

/* ---- running the steps ---- */

cd::NodeState &MigratedNode::state(cd::NodeId id)
{
  for (size_t i = 1; i < node_count(change); i++) {
    if (node_at(change, i).id == id) {
      return node_at(change, i);
    }
  }
  return change.node;
}

void MigratedNode::fail(string text)
{
  if (failure.size() == 0) {
    failure = std::move(text);
  }
}

void MigratedNode::broken(const string &text)
{
  fail(string(kBroken) + text);
}

void MigratedNode::warn(cd::NodeId id, string text)
{
  warnings.push_back(Warning{id, std::move(text)});
}

/* An id that depends on nothing but the saved graph and the step, so that every load of a file gives the same graph. */
int64_t MigratedNode::new_id(std::string_view a, std::string_view b, std::string_view c, int64_t node)
{
  const ident::PersistentId seed = ident::derive(ident::tag::ProcMigrated, change.node.id.value,
                                                 std::string_view(step->op), step->version, a, b, c, node);
  return upgrade_.freeId(seed.lo, change);
}

void MigratedNode::drop_input(cd::NodeId id, std::string_view name, const char *why)
{
  cd::NodeState &n = state(id);
  remove_if(n.literals, [&](const cd::NodeValue &v) {
    if (view(v.name) != name) {
      return false;
    }
    if (!v.off) {
      warn(id, named("the value of input", name) + " (" + v.value.toString().c_str() + ") was dropped" + why);
    }
    return true;
  });
  if (remove_if(change.links, [&](const cd::LinkState &l) { return l.to == id && view(l.toKey) == name; })) {
    warn(id, named("the link to input", name) + " was dropped" + why);
  }
}

void MigratedNode::drop_param(cd::NodeId id, std::string_view name, const char *why)
{
  cd::NodeState &n = state(id);
  remove_if(n.params, [&](const cd::NodeValue &v) {
    if (view(v.name) != name) {
      return false;
    }
    warn(id, named("the value of parameter", name) + " (" + v.value.toString().c_str() + ") was dropped" + why);
    return true;
  });
  if (remove_if(n.refs, [&](const cd::NodeState::Ref &r) { return view(r.name) == name; })) {
    warn(id, named("the block of parameter", name) + " was dropped" + why);
  }
}

void MigratedNode::drop_output(cd::NodeId id, std::string_view name, const char *why)
{
  const int links =
      remove_if(change.links, [&](const cd::LinkState &l) { return l.from == id && view(l.fromKey) == name; });
  if (links > 0) {
    string text;
    proc::append_int(text, links);
    warn(id, text + (links == 1 ? " link" : " links") + named(" from output", name) +
                 (links == 1 ? " was" : " were") + " dropped" + why);
  }
}

/* An op and a version, for a message. */
static string versioned(std::string_view op, uint32_t version)
{
  string out = string("version ");
  proc::append_int(out, version);
  return out + " of " + proc::make_string(op);
}

bool MigratedNode::update(size_t node)
{
  constexpr int kMaxRounds = 1000;
  while (failure.size() == 0) {
    cd::NodeState &n = node_at(change, node);
    const std::string op_name(op_of_type(view(n.typeName)));
    const proc::OpDef *now = all_.op(op_name).def;
    if (now && now->version == n.typeVersion) {
      return true;
    }
    step = all_.step(op_name, n.typeVersion);
    if (!step && (!now || now->version < n.typeVersion)) {
      broken(string("a migration step makes a node of ") + versioned(op_name, n.typeVersion) +
           ", which this program doesn't have");
    }
    else if (++rounds_ > kMaxRounds) {
      broken(string("the migration steps don't come to an end; the last one made ") + versioned(op_name, n.typeVersion));
    }
    else if (!step) {
      n.typeVersion++; /* the new version only adds something, so there is nothing to do */
    }
    else {
      became = false;
      const cd::NodeId id = n.id;
      OldNode old(*this, id);
      step->run(old);
      if (!became) {
        state(id).typeVersion++;
      }
    }
  }
  return false;
}

bool MigratedNode::run()
{
  /* first, so that steps find the names of today, and at the end, because an input may only now have a name of today */
  if (all_.any_former()) {
    rename_formers(all_, upgrade_.def(), change, 0);
  }
  for (size_t i = 0; i < node_count(change); i++) {
    if (!update(i)) {
      return false;
    }
  }
  for (size_t i = 0; i < node_count(change); i++) {
    if (all_.any_former()) {
      rename_formers(all_, upgrade_.def(), change, i);
    }
    tidy(i);
  }
  return failure.size() == 0;
}

/* ---- checking what they gave ---- */

namespace {

constexpr const char *kGone = ", because this version of the op has none of that name";

/* The type that a literal of a socket has in a file. */
Type stored_type(TypeKind kind)
{
  switch (kind) {
  case TypeKind::Bool:
    return Type::Bool;
  case TypeKind::Int:
    return Type::Int;
  case TypeKind::Float:
    return Type::Float;
  case TypeKind::Vec2:
    return Type::Vec2;
  case TypeKind::Vec3:
    return Type::Vec3;
  case TypeKind::Vec4:
    return Type::Vec4;
  case TypeKind::String:
  case TypeKind::Enum:
    return Type::String;
  default:
    return Type::Undefined;
  }
}

template <typename Defs> auto *find_named(const Defs &defs, const string &name)
{
  for (const auto &d : defs) {
    if (d.name == name) {
      return &d;
    }
  }
  return static_cast<decltype(&defs[0])>(nullptr);
}

} // namespace

/* Whatever the op has no name for would stay in the file unseen, until a later input gets that name and its value. */
void MigratedNode::tidy(size_t node)
{
  cd::NodeState &n = node_at(change, node);
  const Migrations::Op op = all_.op(op_of_type(view(n.typeName)));
  const auto *types = upgrade_.def().runtime().findExt<cd::NodeTypeRegistry>();
  const cd::NodeType *type = types ? types->find(view(n.typeName)) : nullptr;
  if (!type) {
    broken(string("the node type ") + n.typeName + " isn't registered");
    return;
  }
  /* those of the file are of the old version, and coredcc has the present ones */
  n.inputs.clear();
  n.outputs.clear();
  tidy_links(n, op);
  tidy_values(n, op, *type);
  tidy_params(n, op, *type);
}

void MigratedNode::tidy_links(cd::NodeState &n, const Migrations::Op &op)
{
  std::vector<string> inputs, outputs;
  for (const cd::LinkState &l : change.links) {
    if (l.to == n.id && !find_named(op.def->inputs, l.toKey)) {
      inputs.push_back(l.toKey);
    }
    if (l.from == n.id && !find_named(op.def->outputs, l.fromKey)) {
      outputs.push_back(l.fromKey);
    }
  }
  for (const string &name : inputs) {
    drop_input(n.id, view(name), kGone);
  }
  for (const string &name : outputs) {
    drop_output(n.id, view(name), kGone);
  }
}

void MigratedNode::tidy_values(cd::NodeState &n, const Migrations::Op &op, const cd::NodeType &type)
{
  std::vector<string> gone;
  for (const cd::NodeValue &v : n.literals) {
    if (!find_named(op.def->inputs, v.name)) {
      gone.push_back(v.name);
    }
  }
  for (const string &name : gone) {
    drop_input(n.id, view(name), kGone);
  }
  for (const proc::InputDef &in : op.def->inputs) {
    const proc::TypeDef &t = *op.table->type(in.type);
    const Type want = stored_type(t.kind);
    bool fits = false, linked = false;
    for (const cd::NodeValue &v : n.literals) {
      fits = fits || (v.name == in.name && v.value.type() == want);
    }
    for (const cd::LinkState &l : change.links) {
      linked = linked || (l.to == n.id && l.toKey == in.name);
    }
    for (int i = int(n.literals.size()) - 1; i >= 0; i--) {
      cd::NodeValue &v = n.literals[i];
      if (v.name != in.name) {
        continue;
      }
      if (v.value.type() == Type::Int && want == Type::Float && !fits) {
        v.value = cd::PropValue::ofFloat(double(v.value.asInt())); /* a step's `2`, or an input that was an int */
        fits = true;
      }
      if (v.value.type() != want) {
        if (!fits && !v.off) {
          warn(n.id, named("the value of input", view(in.name)) + " (" + v.value.toString().c_str() +
                         ") was dropped, because the input has another type now");
        }
        n.literals.remove_at(i);
        continue;
      }
      const cd::PropertyDef *def = type.literal(type.inputIndex(view(in.name)));
      const cd::Status status = t.kind == TypeKind::Enum && def ? cd::coerce(*def, v.value).status() : cd::Status();
      if (!status.ok() && !v.off && !linked) {
        broken(named("input", view(in.name)) + ": " + status.message());
      }
    }
  }
}

void MigratedNode::tidy_params(cd::NodeState &n, const Migrations::Op &op, const cd::NodeType &type)
{
  std::vector<string> gone;
  const auto find = [&](const string &name, bool block) {
    const proc::ParamDef *p = find_named(op.def->params, name);
    if (!p || is_block(*op.table->type(p->type)) != block) {
      gone.push_back(name);
    }
  };
  for (const cd::NodeValue &v : n.params) {
    find(v.name, false);
  }
  for (const cd::NodeState::Ref &r : n.refs) {
    find(r.name, true);
  }
  for (const string &name : gone) {
    drop_param(n.id, view(name), kGone);
  }
  for (cd::NodeValue &v : n.params) {
    const int index = type.paramIndex(view(v.name));
    if (index < 0) {
      continue;
    }
    if (const cd::Status s = cd::coerce(type.params[index].def, v.value).status(); !s.ok()) {
      broken(string("parameter ") + s.message());
    }
  }
}

} // namespace detail
} // namespace ubertopo::dcc
