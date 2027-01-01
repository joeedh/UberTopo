#include "ubertopo/proc/run/runner.h"

#include <cmath>

namespace ubertopo::proc {

Value convert(const Value &v, TypeId to)
{
  if (v.type == to || v.is_none()) {
    return v;
  }
  Value out;
  out.type = to;
  if (to == kFloat) {
    out.f[0] = double(v.i);
  }
  else {
    const double f = v.f[0];
    out.i = !(f > -0x1p63) ? INT64_MIN : f >= 0x1p63 ? INT64_MAX : int64_t(f);
  }
  return out;
}

/* Nothing for an op of the product, so its keys are the same with and without plugins. */
static void add_build(Hasher128 &h, const OpDef &op)
{
  if (op.build != 0) {
    h.str("build").u64(op.build);
  }
}

/* ---- What an op shows when it fails ---- */

void OpCall::show_partial(litestl::util::function_ref<bool(PartialMesh &)> make)
{
  if (!failed_ || partial_available_) {
    return;
  }
  if (!wants_partial_) {
    partial_available_ = true;
    return;
  }
  auto mesh = std::make_shared<PartialMesh>();
  if (make(*mesh) && mesh->sound()) {
    mesh->hash = mesh->content_hash();
    partial_available_ = true;
    partial_ = std::move(mesh);
  }
}

/* ---- Values that ops keep ---- */

Hash128 OpCall::kept_key(std::string_view kind, const Hash128 &key) const
{
  Hasher128 h(ident::tag::ProcKept);
  h.str(view(op_->name)).u32(op_->version).str(kind).h128(key);
  add_build(h, *op_);
  return h.finish();
}

Datum OpCall::find_kept(std::string_view kind, const Hash128 &key)
{
  const Vector<Datum, 1> *known = cache_ ? cache_->find(kept_key(kind, key)) : nullptr;
  if (!known) {
    return Datum();
  }
  kept_hits_++;
  return (*known)[0];
}

void OpCall::keep(std::string_view kind, const Hash128 &key, const Datum &value)
{
  const Hash128 whole = kept_key(kind, key);
  if (!cache_ || cache_->find(whole)) {
    return;
  }
  Vector<Datum, 1> values;
  values.append(value);
  cache_->insert(*table_, whole, values);
  kept_made_++;
}

static constexpr const char *kTooManyBytes = "the values of the run take too many bytes";

NodePath Runner::path_of(int frame, int64_t node) const
{
  NodePath path;
  if (node != 0) {
    path.append(node);
  }
  for (int f = frame; frames_[f].parent >= 0; f = frames_[f].parent) {
    const Frame &at = frames_[f];
    path.append(plans_[frames_[at.parent].def].def->nodes[at.node].id);
  }
  for (size_t i = 0, j = path.size(); i + 1 < j; i++) {
    std::swap(path[i], path[int(--j)]);
  }
  return path;
}

bool Runner::prepare(int d)
{
  Plan &p = plans_[d];
  p.def = &program_.defs[d];
  Vector<Value, 1> script_values;
  const Vector<Value, 1> *values = &values_.defs[d];
  if (p.def->is_script) {
    if (!compile_script(*p.def, table_, p.script, script_values, result_.error)) {
      result_.error.def = d;
      result_.error.def_label = p.def->label;
      return false;
    }
    p.def = &p.script;
    values = &script_values;
  }
  for (const Value &v : *values) {
    p.literals.append(Datum(table_, v));
  }

  int literal = 0;
  p.write.resize(p.def->nodes.size());
  for (size_t n = 0; n < p.def->nodes.size(); n++) {
    const Node &node = p.def->nodes[n];
    p.first_vertex.append(p.first_in);
    p.first_literal.append(literal);
    for (const Input &in : node.inputs) {
      literal += in.source.kind == Source::Kind::Value;
    }
    p.key.append(Hash128());
    p.table_input.append(table_input(program_, table_, types_, *p.def, node));
    if (node.group >= 0) {
      p.first_in += int(program_.defs[node.group].outs.size());
      continue;
    }
    p.first_in++;
    const OpDef &op = *table_.op(node.op);
    for (const ParamDef &param : op.params) {
      literal += !param.structural;
    }
    Hasher128 h(ident::tag::ProcKey);
    h.str(view(op.name)).u32(op.version).i64(rule_.node_in_key ? node.id : 0);
    for (const Param &param : node.params) {
      h.h128(Datum(table_, param.value).hash());
    }
    add_build(h, op);
    p.key[n] = h.finish();
    if (op.role == OpRole::FeedbackWrite) {
      p.write[index_of(*p.def, node.inputs[0].source.id)] = int(n);
    }
  }
  p.node_literals = literal;
  for (const Input &r : p.def->results) {
    p.result_literal.append(r.source.kind == Source::Kind::Value ? literal++ : -1);
  }
  return true;
}

/* For a strict run. A script counts as a whole, as its nodes have no ids that an author knows. */
bool Runner::check_tier(int d)
{
  for (const Node &node : plans_[d].def->nodes) {
    const OpDef *op = table_.op(node.op);
    if (op && op->tier != OpTier::Exact) {
      Error &e = result_.error;
      e.code = ErrorCode::NotStrict;
      e.def = d;
      e.def_label = program_.defs[d].label;
      e.node = program_.defs[d].is_script ? 0 : node.id;
      e.message = string("op ") + op->name + " isn't exact, so a strict run can't have it";
      return false;
    }
  }
  return true;
}

int Runner::child(int frame, int node)
{
  const uint64_t key = key_of(Task{frame, node});
  if (const int *known = children_.lookup_ptr(key)) {
    return *known;
  }
  Frame f;
  f.def = plan(frame).def->nodes[node].group;
  f.parent = frame;
  f.node = node;
  f.depth = frames_[frame].depth + 1;
  frames_.append(f);
  children_.insert(key, int(frames_.size()) - 1);
  return int(frames_.size()) - 1;
}

/* The value of a source, converted to @p type, or the task that gives it. */
Runner::Fetch Runner::fetch(int frame, const Source &source, int literal, TypeId type, Datum &out,
                            Task &needed) const
{
  const Plan &p = plan(frame);
  int value = 0;
  needed.frame = frame;
  switch (source.kind) {
  case Source::Kind::None:
    out = Datum();
    return Fetch::Ready;
  case Source::Kind::Value:
    out = p.literals[literal];
    return Fetch::Ready;
  case Source::Kind::In:
    needed.vertex = p.first_in + socket_index(p.def->ins, source.id);
    break;
  case Source::Kind::Node: {
    const int n = index_of(*p.def, source.id);
    needed.vertex = p.first_vertex[n];
    const int group = p.def->nodes[n].group;
    if (group >= 0) {
      needed.vertex += socket_index(program_.defs[group].outs, source.output);
    }
    else {
      value = int(source.output);
    }
    break;
  }
  }
  const Slot *slot = slots_.lookup_ptr(key_of(needed));
  if (!slot || !slot->done) {
    return Fetch::Pending;
  }
  out = slot->values[value];
  if (!out.is_none() && out.type() != type) {
    out = Datum(table_, convert(out.value(), type));
  }
  return Fetch::Ready;
}

bool Runner::count(const Datum &v, int64_t &bytes)
{
  if (v.is_none() || !counted_.add(v.identity())) {
    return true;
  }
  bytes += v.own_bytes();
  const Object *object = v.held_object();
  /* the parts of an object that was counted, itself as a part or not, were counted with it */
  if (object && counted_.add(object)) {
    bytes += cache_.object_bytes(table_, v.type(), *object);
    list_parts(table_, v, parts_);
    for (const Part &part : parts_) {
      if (counted_.add(part.object)) {
        bytes += cache_.part_bytes(part);
      }
    }
  }
  return within_bytes();
}

/* The literals of all definitions and the inputs of the run. */
bool Runner::count_given()
{
  int64_t &bytes = result_.stats.given_bytes;
  for (const Datum &v : inputs_) {
    if (!count(v, bytes)) {
      return fail(0, 0, ErrorCode::TooLarge, kTooManyBytes);
    }
  }
  for (int d : layout_.order) {
    const Plan &p = plans_[d];
    for (size_t i = 0; i < p.literals.size(); i++) {
      if (count(p.literals[i], bytes)) {
        continue;
      }
      Error &e = result_.error;
      e.code = ErrorCode::TooLarge;
      e.def = d;
      e.def_label = program_.defs[d].label;
      e.message = kTooManyBytes;
      if (int(i) < p.node_literals && !program_.defs[d].is_script) {
        /* the last node whose literals start here or before */
        for (size_t n = 0; n < p.first_literal.size() && p.first_literal[n] <= int(i); n++) {
          e.node = p.def->nodes[n].id;
        }
      }
      return false;
    }
  }
  return true;
}

bool Runner::done(Task t, Vector<Datum, 1> values, int64_t &bytes, int frame, int64_t node)
{
  for (const Datum &v : values) {
    if (!count(v, bytes)) {
      return fail_run(frame, node, ErrorCode::TooLarge, kTooManyBytes);
    }
  }
  Slot &slot = slots_[key_of(t)];
  slot.done = true;
  slot.values = std::move(values);
  stack_.resize(stack_.size() - 1);
  return true;
}

/* All of them need the value that failed. One that isn't marked looks as if it was being worked out, and the next
 * output that needs it would get the message for a cycle. */
bool Runner::fail_stack(int failure)
{
  if (!each_output_) {
    return false;
  }
  if (failure < 0) {
    failure = int(failures_.size());
    failures_.append(result_.error);
  }
  for (const Task &t : stack_) {
    slots_[key_of(t)].failure = failure;
  }
  result_.error = failures_[failure];
  return false;
}

bool Runner::evaluate(Task first)
{
  stack_.clear();
  stack_.append(first);
  const Slot *before_it = each_output_ ? slots_.lookup_ptr(key_of(first)) : nullptr;
  if (before_it && before_it->failure >= 0) {
    return fail_stack(before_it->failure);
  }
  while (stack_.size() > 0) {
    const Task t = stack_.last();
    if (++result_.stats.steps > limits_.max_steps) {
      return fail_run(t.frame, 0, ErrorCode::TooLarge, "the run takes too many steps");
    }
    const size_t before = stack_.size();
    if (!step()) {
      return fail_stack();
    }
    if (stack_.size() <= before) {
      continue;
    }
    const Task added = stack_.last();
    if (const Slot *known = slots_.lookup_ptr(key_of(added))) {
      if (known->failure >= 0) {
        return fail_stack(known->failure);
      }
      /* check() refuses cycles; this is for a caller that didn't call it */
      fail(added.frame, 0, ErrorCode::Cycle, "a value needs itself");
      return fail_stack();
    }
    slots_.insert(key_of(added), Slot());
  }
  return true;
}

bool Runner::step()
{
  const Task t = stack_.last();
  const Plan &p = plan(t.frame);
  if (t.vertex >= p.first_in) {
    return step_input(t, t.vertex - p.first_in);
  }
  /* the last node that starts at the vertex or before it: a group without outputs has none */
  int lo = 0, hi = int(p.first_vertex.size());
  while (hi - lo > 1) {
    const int mid = lo + (hi - lo) / 2;
    (p.first_vertex[mid] <= t.vertex ? lo : hi) = mid;
  }
  return p.def->nodes[lo].group >= 0 ? step_group(t, lo, t.vertex - p.first_vertex[lo]) : step_op(t, lo);
}

bool Runner::step_input(Task t, int input)
{
  const Frame f = frames_[t.frame];
  if (f.parent < 0) {
    return done(t, inputs_[input], result_.stats.given_bytes, t.frame, 0);
  }
  const Plan &outer = plan(f.parent);
  if (f.row >= 0 && input == outer.table_input[f.node]) {
    return give_row(t, f);
  }
  const Node &node = outer.def->nodes[f.node];
  Datum v;
  Task needed;
  if (fetch(f.parent, node.inputs[input].source, literal_of(outer, table_, f.node, input),
            plan(t.frame).def->ins[input].type, v, needed) == Fetch::Pending) {
    stack_.append(needed);
    return true;
  }
  Datum inside;
  string why;
  if (!cross(v, node.id, false, inside, why)) {
    return fail(f.parent, node.id, ErrorCode::Ids, string("a value that enters the group: ") + why);
  }
  return done(t, std::move(inside), result_.stats.renamed_bytes, f.parent, node.id);
}

bool Runner::step_group(Task t, int node, int output)
{
  if (plan(t.frame).table_input[node] >= 0) {
    return step_rows(t, node, output);
  }
  const int inner = child(t.frame, node);
  const Plan &p = plan(inner);
  const int64_t id = plan(t.frame).def->nodes[node].id;
  if (frames_[inner].depth > limits_.max_depth) {
    return fail(t.frame, id, ErrorCode::TooLarge, "groups are nested too deeply");
  }
  Datum v;
  Task needed;
  if (fetch(inner, p.def->results[output].source, p.result_literal[output], p.def->outs[output].type, v,
            needed) == Fetch::Pending) {
    stack_.append(needed);
    return true;
  }
  Datum outside;
  string why;
  if (!cross(v, id, true, outside, why)) {
    return fail(t.frame, id, ErrorCode::Ids, string("a value that leaves the group: ") + why);
  }
  return done(t, std::move(outside), result_.stats.renamed_bytes, t.frame, id);
}

/* The key has all that the result depends on: the value's hash covers its content, its depth and the
 * levels of its ids, and an id's pair follows from the id. */
bool Runner::cross(const Datum &v, int64_t node, bool leaving, Datum &out, string &why)
{
  const auto run = leaving ? leave_group : enter_group;
  if (!v.has_ids()) {
    return run(table_, rule_, v, node, out, result_.stats.renames, why);
  }
  Hasher128 h(ident::tag::ProcCross);
  h.h128(v.hash()).i64(node).boolean(leaving);
  const Hash128 key = h.finish();
  if (const Vector<Datum, 1> *known = cache_.find(key)) {
    result_.stats.rename_hits++;
    out = (*known)[0];
    return true;
  }
  if (!run(table_, rule_, v, node, out, result_.stats.renames, why)) {
    return false;
  }
  Vector<Datum, 1> values;
  values.append(out);
  cache_.insert(table_, key, values);
  return true;
}

bool Runner::step_op(Task t, int n)
{
  const Plan &p = plan(t.frame);
  const Node &node = p.def->nodes[n];
  const OpDef &op = *table_.op(node.op);
  if (op.role == OpRole::Switch) {
    return step_switch(t, n);
  }
  int literal = p.first_literal[n];
  OpCall call;
  call.table_ = &table_;
  call.op_ = &op;
  for (const ParamDef &param : op.params) {
    call.params_.append(param.structural ? nullptr : &p.literals[literal++].value());
  }
  for (const Param &param : node.params) {
    call.params_[param.index] = &param.value;
  }

  if (op.role == OpRole::FeedbackRead) {
    const Datum *kept = state_.find(path_of(t.frame, node.id));
    if (kept && kept->type() == op.outputs[0].type) {
      result_.stats.state_reads++;
      Datum v = *kept;
      if (!rule_.levels_in_state && v.has_ids()) {
        IdBook book;
        book.depth = v.book().depth;
        v = Datum(table_, v.type(), v.shared_object(), std::move(book), true, rule_.levels_in_hash);
      }
      call.inputs_.append(std::move(v));
    }
  }
  for (size_t i = call.inputs_.size(); i < op.inputs.size(); i++) {
    const Source &source = node.inputs[i].source;
    Datum v;
    Task needed;
    if (fetch(t.frame, source, literal, op.inputs[i].type, v, needed) == Fetch::Pending) {
      stack_.append(needed);
      return true;
    }
    literal += source.kind == Source::Kind::Value;
    call.inputs_.append(std::move(v));
  }

  Vector<Datum, 1> out;
  if (op.role == OpRole::FeedbackRead) {
    if (int64_t(reads_.size()) >= limits_.max_state) {
      return fail_run(t.frame, node.id, ErrorCode::TooLarge, "the run keeps too much state");
    }
    reads_.append(Task{t.frame, n});
    out.append(call.inputs_[0]);
    out.append(Datum()); /* nothing reads the pair's value */
    return done(t, std::move(out), result_.stats.given_bytes, t.frame, node.id);
  }
  if (!call_op(t, n, call, out)) {
    return false;
  }
  if (copy_row_keys_ && op.copy_rows_input >= 0) {
    note_copies(t.frame, op, call, out);
  }
  return done(t, std::move(out), result_.stats.result_bytes, t.frame, node.id);
}

/* The value is that of the chosen side with its ids and levels, so it needs no entry in the cache. */
bool Runner::step_switch(Task t, int n)
{
  const Plan &p = plan(t.frame);
  const Node &node = p.def->nodes[n];
  Datum choice, value;
  Task needed;
  if (fetch(t.frame, node.inputs[0].source, literal_of(p, table_, n, 0), kBool, choice, needed) == Fetch::Pending) {
    stack_.append(needed);
    return true;
  }
  const int side = chosen_side(choice);
  const TypeId type = table_.op(node.op)->outputs[0].type;
  if (fetch(t.frame, node.inputs[side].source, literal_of(p, table_, n, side), type, value, needed) == Fetch::Pending) {
    stack_.append(needed);
    return true;
  }
  return done(t, std::move(value), result_.stats.result_bytes, t.frame, node.id);
}

/* The samples of a parameter. The hash and the size of what a source gives are compared with the
 * values: a text may have a right hash and a wrong size, which its reader can't notice. */
bool Runner::fetch_grid(int frame, int64_t node, const ParamDef &param, const Value &v, GridPtr &out)
{
  string why;
  if (v.object) {
    out = GridPtr(as_grid(v.object.get()));
    return true;
  }
  if (v.grid.empty()) {
    out = Grid::make(0, 0, {}, why);
    return true;
  }
  const GridPtr *known = grids_.lookup_ptr(v.grid.hash);
  if (known) {
    out = *known;
  }
  else if (!data_) {
    why = "the run has no source of data";
  }
  else {
    out = data_->find(v.grid.hash, why);
    if (!out && why.size() == 0) {
      why = "the source of data doesn't have it";
    }
    if (out && out->hash() != v.grid.hash) {
      why = string("the source of data gave one with the hash ") + out->hash().hex();
      out = GridPtr();
    }
    if (out) {
      grids_.insert(v.grid.hash, out);
      const Object *object = out.get();
      if (counted_.add(object)) {
        result_.stats.given_bytes += out->bytes();
      }
      if (!within_bytes()) {
        return fail_run(frame, node, ErrorCode::TooLarge, kTooManyBytes);
      }
    }
  }
  auto append_size = [](string &s, int64_t rows, int64_t columns) {
    append_int(s, rows);
    append(s, " x ");
    append_int(s, columns);
  };
  if (out && (out->rows() != v.grid.rows || out->columns() != v.grid.columns)) {
    why = "the grid with that hash has ";
    append_size(why, out->rows(), out->columns());
    append(why, " samples");
    out = GridPtr();
  }
  if (out) {
    return true;
  }
  string message = string("parameter ") + param.name + ": no data for the grid ";
  append_hash(message, v.grid.hash);
  append(message, " of ");
  append_size(message, v.grid.rows, v.grid.columns);
  append(message, " samples: ");
  append(message, view(why));
  return fail(frame, node, ErrorCode::Data, std::move(message));
}

bool Runner::call_op(Task t, int n, OpCall &call, Vector<Datum, 1> &out)
{
  const Plan &p = plan(t.frame);
  const Node &node = p.def->nodes[n];
  const OpDef &op = *table_.op(node.op);
  const int depth = frames_[t.frame].depth;
  RunStats &stats = result_.stats;

  Hasher128 h(ident::tag::ProcKey);
  h.h128(p.key[n]).i32(rule_.depth_in_key ? depth : 0);
  h.u32(0); /* for ops with a strict and a fast version, once there are any */
  Vector<PersistentId> document;
  int literal = p.first_literal[n];
  for (const ParamDef &param : op.params) {
    if (!param.structural) {
      const Datum &v = p.literals[literal++];
      h.h128(v.hash());
      for (const SnapshotRow &row : v.value().rows) {
        document.append(row.id);
      }
    }
  }
  for (const Datum &in : call.inputs_) {
    h.boolean(in.is_none()).h128(in.hash());
  }
  const Hash128 key = h.finish();
  if (const Vector<Datum, 1> *known = cache_.find(key)) {
    stats.cache_hits++;
    stats.hits_of[node.op]++;
    out = *known;
    return true;
  }

  if (!op.fn) {
    return fail(t.frame, node.id, ErrorCode::NoFunction, string("op ") + op.name + " has no function");
  }
  if (stats.op_runs >= limits_.max_op_runs) {
    return fail_run(t.frame, node.id, ErrorCode::TooLarge, "the run calls too many ops");
  }
  call.grids_.resize(op.params.size());
  literal = p.first_literal[n];
  for (size_t i = 0; i < op.params.size(); i++) {
    const ParamDef &param = op.params[i];
    if (param.structural) {
      continue;
    }
    const Datum &v = p.literals[literal++];
    if (table_.type(param.type)->kind == TypeKind::Grid &&
        !fetch_grid(t.frame, node.id, param, v.value(), call.grids_[i])) {
      return false;
    }
  }
  stats.op_runs++;
  stats.runs_of[node.op]++;
  call.node_ = node.id;
  call.id_depth_ = rule_.depth_in_id ? depth : 0;
  call.max_ids_ = limits_.max_ids;
  call.cache_ = cache_.limit() > 0 ? &cache_ : nullptr;
  call.wants_partial_ = partial_results_;
  call.given_.resize(op.outputs.size());
  op.fn(call);
  stats.kept_made += call.kept_made_;
  stats.kept_hits += call.kept_hits_;
  if (call.failed_) {
    string message = std::move(call.message_);
    if (call.blamed_ >= 0) {
      append(message, "; input ");
      append(message, view(op.inputs[call.blamed_].name));
      append(message, view(origin(t.frame, node.inputs[call.blamed_].source)));
    }
    fail(t.frame, node.id, ErrorCode::OpFailed, std::move(message));
    result_.error.partial_available = call.partial_available_;
    result_.error.partial = std::move(call.partial_);
    return false;
  }

  OutputBook book(table_, rule_, depth, call.inputs_, call.made_, document);
  for (size_t i = 0; i < op.outputs.size(); i++) {
    const OutputDef &def = op.outputs[i];
    OpCall::Given &given = call.given_[i];
    const string name = string("output ") + def.name;
    if (!table_.has_literal(def.type)) {
      if (!given.object) {
        return fail(t.frame, node.id, ErrorCode::OpFailed, name + " wasn't given");
      }
      const TypeDef &type = *table_.type(def.type);
      if (type.kind == TypeKind::List) {
        const ValueFault fault = check_value(table_, list_value(def.type, given.object), def.type);
        if (fault != ValueFault::Ok) {
          return fail(t.frame, node.id, fault == ValueFault::NotFinite ? ErrorCode::NotFinite : ErrorCode::OpFailed,
                      name + ": " + list_fault_text(fault));
        }
      }
      if (type.fns.empty()) {
        return fail(t.frame, node.id, ErrorCode::NoFunction, name + " has a type without functions");
      }
      Datum v;
      string why;
      if (!book.give(def.type, std::move(given.object), limits_.max_ids, v, why)) {
        return fail(t.frame, node.id, ErrorCode::Ids, name + ": " + why);
      }
      out.append(std::move(v));
      continue;
    }
    switch (given.set ? check_value(table_, given.value, def.type) : ValueFault::WrongType) {
    case ValueFault::Ok:
      out.append(Datum(table_, given.value));
      break;
    case ValueFault::NotFinite:
      return fail(t.frame, node.id, ErrorCode::NotFinite, name + " isn't a finite number");
    case ValueFault::WrongType:
    case ValueFault::TooLarge: /* only lists and grids */
      return fail(t.frame, node.id, ErrorCode::OpFailed, name + " wasn't given, or has another type");
    }
  }
  cache_.insert(table_, key, out);
  return true;
}

bool Runner::pull(int frame, const Source &source, int literal, TypeId type, Datum &out)
{
  Task needed;
  while (fetch(frame, source, literal, type, out, needed) == Fetch::Pending) {
    if (!evaluate(needed)) {
      return false;
    }
  }
  return true;
}

bool Runner::run()
{
  RunStats &stats = result_.stats;
  stats.runs_of.resize(size_t(table_.op_count()));
  stats.hits_of.resize(size_t(table_.op_count()));
  plans_.resize(program_.defs.size());
  for (int d : layout_.order) {
    if (!prepare(d)) {
      return false;
    }
  }
  for (int d : layout_.order) {
    if (tier_ == RunTier::Strict && !check_tier(d)) {
      return false;
    }
  }
  for (const Value &v : values_.inputs) {
    inputs_.append(Datum(table_, v));
  }
  Frame root;
  root.def = program_.root;
  frames_.append(root);
  if (!count_given()) {
    return false;
  }
  if (each_output_) {
    return run_each_output();
  }
  const Plan &p = plans_[program_.root];
  for (size_t i = 0; i < p.def->results.size(); i++) {
    Datum v;
    const int at = int(i);
    if (!pull(0, p.def->results[at].source, p.result_literal[at], p.def->outs[at].type, v)) {
      return false;
    }
    result_.outputs.append(std::move(v));
  }

  /* The write of every read that was evaluated. That may evaluate more reads. */
  for (int i = 0; i < int(reads_.size()); i++) {
    const Task read = reads_[i];
    const Plan &at = plan(read.frame);
    const int write = at.write[read.vertex];
    const Node &node = at.def->nodes[write];
    StateEntry e;
    e.path = path_of(read.frame, at.def->nodes[read.vertex].id);
    if (!pull(read.frame, node.inputs[1].source, literal_of(at, table_, write, 1),
              table_.op(node.op)->inputs[1].type, e.value)) {
      return false;
    }
    result_.state.entries.append(std::move(e));
  }
  return finish_state();
}

/* For RunOptions::each_output. Leaves RunResult::errors empty if a limit of the whole run was reached. */
bool Runner::run_each_output()
{
  const Plan &p = plans_[program_.root];
  for (int i = 0; i < int(p.def->results.size()); i++) {
    Datum v;
    const bool ok = pull(0, p.def->results[i].source, p.result_literal[i], p.def->outs[i].type, v);
    if (run_failed_) {
      result_.outputs.clear();
      result_.errors.clear();
      return false;
    }
    result_.outputs.append(ok ? std::move(v) : Datum());
    result_.errors.append(ok ? Error() : result_.error);
  }
  result_.error = Error();
  for (const Error &e : result_.errors) {
    if (e.code != ErrorCode::None) {
      result_.error = e;
      return false;
    }
  }
  return true;
}

/* Adds the state of reads that weren't evaluated, unless they are gone. */
bool Runner::finish_state()
{
  auto by_path = [](const StateEntry &a, const StateEntry &b) { return compare_paths(a.path, b.path); };
  State &now = result_.state;
  now.entries.sort(by_path);
  const int evaluated = int(now.entries.size());
  int next = 0;
  for (const StateEntry &e : state_.entries) {
    while (next < evaluated && compare_paths(now.entries[next].path, e.path) < 0) {
      next++;
    }
    if (next < evaluated && compare_paths(now.entries[next].path, e.path) == 0) {
      const Datum &v = now.entries[next].value;
      if (v.type() != e.value.type()) {
        result_.dropped.append(DroppedState{e.path, "the feedback read has another type now"});
      }
      continue;
    }
    const char *why = nullptr;
    int def = program_.root;
    for (size_t i = 0; i < e.path.size() && !why; i++) {
      const Node *n = find_node(*plans_[def].def, e.path[i]);
      const bool last = i + 1 == e.path.size();
      const OpDef *op = n ? table_.op(n->op) : nullptr;
      if (!n || (last ? !op || op->role != OpRole::FeedbackRead : n->group < 0)) {
        why = "there is no such feedback read any more";
      }
      else if (last && op->outputs[0].type != e.value.type()) {
        why = "the feedback read has another type now";
      }
      else if (!last) {
        def = n->group;
      }
    }
    if (why) {
      result_.dropped.append(DroppedState{e.path, why});
    }
    else {
      now.entries.append(e);
    }
  }
  now.entries.sort(by_path);
  if (int64_t(now.entries.size()) > limits_.max_state) {
    return fail(0, 0, ErrorCode::TooLarge, "the run keeps too much state");
  }
  return true;
}

bool run(const Program &program, const OpTable &table, const Layout &layout, const RunValues &values,
         const State &state, Cache &cache, const RunOptions &options, RunResult &result)
{
  result = RunResult();
  bool ok = false, started = false;
  {
    Runner runner(program, table, layout, values, state, cache, options, result);
    ok = runner.run();
    started = runner.started();
    if (options.copy_row_keys && (ok || options.each_output)) {
      runner.find_copy_row_keys();
    }
  }
  if (started) {
    result.stats.thrown_out = cache.trim(table);
  }
  if (options.each_output) {
    result.state = state;
    if (!ok && result.errors.size() == 0) { /* not the error of one output */
      const size_t outputs = program.defs[program.root].outs.size();
      result.outputs.resize(outputs);
      for (size_t i = 0; i < outputs; i++) {
        result.errors.append(result.error);
      }
    }
    return ok;
  }
  if (ok) {
    return true;
  }
  result.outputs.clear();
  result.dropped.clear();
  result.state = state;
  return false;
}

} // namespace ubertopo::proc
