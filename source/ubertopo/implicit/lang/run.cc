#include "ubertopo/implicit/lang/run.h"

#include "ubertopo/implicit/lang/arrays.h"
#include "ubertopo/implicit/lang/calculate.h"
#include "ubertopo/implicit/lang/functions.h"
#include "ubertopo/implicit/lang/hints.h"

/* The functions that call each other for nested code keep little on the stack: what makes the text of an error stands
 * in functions of its own, and the compiler isn't allowed to put those back. */
#if defined(_MSC_VER)
#define UT_OWN_FRAME __declspec(noinline)
#else
#define UT_OWN_FRAME __attribute__((noinline))
#endif

namespace ubertopo::implicit::lang {

namespace {

constexpr double kPi = 0x1.921fb54442d18p+1;

class Interpreter {
public:
  Interpreter(Context &context, const Syntax &syntax) : context_(context), syntax_(syntax)
  {
    const size_t count = size_t(syntax.names.count());
    library_.resize(count);
    np_.resize(count);
    for (const LibraryFunction &f : shape_functions()) {
      add(library_, f);
    }
    for (const LibraryFunction &f : python_functions()) {
      add(library_, f);
    }
    for (const LibraryFunction &f : np_functions()) {
      add(np_, f);
    }
    if (const Name pi = syntax.names.find("pi"); pi >= 0) {
      library_[pi] = np_[pi] = Value::of_number(kPi);
    }
    module_ = syntax.names.find("np");
    linalg_ = syntax.names.find("linalg");
    norm_ = syntax.names.find("norm");
    append_ = syntax.names.find("append");
    program_.locals = &syntax.locals;
    program_.values = context.memory.array<Value>(size_t(syntax.locals.count));
  }

  bool run_lines()
  {
    return context_.step(syntax_.locals.count) && block(syntax_.block, program_);
  }

  /** The `return` of the function that ended last, or line 0 if it had none. */
  Position returned_at() const
  {
    return returned_at_;
  }

  /** The program's own value of a name, or unset. */
  Value value_of(std::string_view name) const
  {
    const int32_t i = syntax_.locals.find(syntax_.names.find(name));
    return i >= 0 ? program_.values[i] : Value();
  }

  /** The scope of a call, with its arguments. */
  bool
  prepare(const Function &function, util::span<const Value> values, util::span<const NamedValue> named, Scope *&out);
  /** Runs a function in that scope. */
  bool run_function(const Function &function, Scope &scope, Value &out);

private:
  void add(util::Vector<Value> &to, const LibraryFunction &function)
  {
    if (const Name name = syntax_.names.find(function.name); name >= 0) {
      to[name] = Value::of_library(&function);
    }
  }
  std::string_view text(Name name) const
  {
    return syntax_.names.text(name);
  }

  /* ---- statements ---- */

  bool block(const Block &b, Scope &scope)
  {
    if (!context_.enter()) {
      return false;
    }
    for (int32_t i = 0; i < b.count && !returned_; i++) {
      context_.move_to(b.statements[i]->at);
      if (!context_.step() || !statement(*b.statements[i], scope)) {
        return false;
      }
    }
    context_.leave();
    return true;
  }

  bool statement(const Statement &s, Scope &scope)
  {
    switch (s.kind) {
      case Statement::Kind::nothing:
        return true;
      case Statement::Kind::expression: {
        Value unused;
        return evaluate(*s.value, scope, unused);
      }
      case Statement::Kind::define:
        return define(*s.definition, scope);
      case Statement::Kind::give_back: {
        /* Not into result_: the functions that are called in it have results as well. */
        Value value = Value::of_none();
        if (s.value && !evaluate(*s.value, scope, value)) {
          return false;
        }
        result_ = value;
        returned_ = true;
        returned_at_ = s.at;
        return true;
      }
      case Statement::Kind::assign: {
        Value value;
        if (!evaluate(*s.value, scope, value)) {
          return false;
        }
        for (int32_t i = 0; i < s.target_count; i++) {
          if (!assign(*s.targets[i], value, scope)) {
            return false;
          }
        }
        return true;
      }
      case Statement::Kind::change:
        return change(s, scope);
      case Statement::Kind::branch:
        return branch(s, scope);
      case Statement::Kind::loop:
        return loop(s, scope);
    }
    return false;
  }

  UT_OWN_FRAME bool define(const Definition &definition, Scope &scope)
  {
    Function *function = context_.memory.make<Function>();
    function->definition = &definition;
    function->scope = &scope;
    if (!context_.step(definition.parameter_count)) {
      return false;
    }
    Value *standards = context_.memory.array<Value>(size_t(definition.parameter_count));
    for (int32_t i = 0; i < definition.parameter_count; i++) {
      const Expression *standard = definition.parameters[i].standard;
      if (standard && !evaluate(*standard, scope, standards[i])) {
        return false;
      }
    }
    function->standards = standards;
    return put(definition.name, Value::of_function(function), scope);
  }

  UT_OWN_FRAME bool change(const Statement &s, Scope &scope)
  {
    const Name name = s.targets[0]->name;
    Value before, by, after;
    context_.move_to(s.targets[0]->at);
    if (!look_up(name, scope, before) || !evaluate(*s.value, scope, by)) {
      return false;
    }
    context_.move_to(s.at);
    if (s.symbol == Symbol::plus && before.is(Value::Kind::list) && by.is_sequence()) {
      return extend(*before.list, *by.list) && put(name, before, scope);
    }
    return calculate(context_, s.symbol, before, by, after) && context_.built() && put(name, after, scope);
  }

  /** Appends to the list itself, so every name that it has sees that. */
  bool extend(List &list, const List &by)
  {
    const int32_t count = by.count; /* both can be the same */
    if (!fits(int64_t(list.count) + count) || !context_.step(count)) {
      return false;
    }
    for (int32_t i = 0; i < count; i++) {
      append(context_.memory, list, Value(by.items[i]));
    }
    return true;
  }

  bool fits(int64_t count)
  {
    return count <= kMostElements ||
           context_.fail({"this list becomes too long: at most ", kMostElements, " elements are possible"});
  }

  bool branch(const Statement &s, Scope &scope)
  {
    for (int32_t i = 0; i < s.branch_count; i++) {
      bool take = true;
      if (s.branches[i].condition && !decide(*s.branches[i].condition, scope, take)) {
        return false;
      }
      if (take) {
        return block(s.branches[i].block, scope);
      }
    }
    return true;
  }

  bool loop(const Statement &s, Scope &scope)
  {
    Value over;
    int32_t count = 0;
    if (!evaluate(*s.value, scope, over)) {
      return false;
    }
    context_.move_to(s.value->at);
    if (!length(context_, over, count)) {
      return false;
    }
    /* A list can grow in the loop, so its length is asked for each time. */
    for (int32_t i = 0; i < (over.has_list() ? over.list->count : count) && !returned_; i++) {
      if (!pass(*s.targets[0], over, i, scope) || !block(s.block, scope)) {
        return false;
      }
    }
    return true;
  }

  /** Gives the names of a loop their values for pass @p i. */
  UT_OWN_FRAME bool pass(const Expression &target, const Value &over, int32_t i, Scope &scope)
  {
    Value item;
    context_.move_to(target.at);
    return context_.step() && element(context_, over, i, item) && assign(target, item, scope);
  }

  /* ---- names ---- */

  bool put(Name name, const Value &value, Scope &scope)
  {
    scope.values[scope.locals->find(name)] = value;
    return true;
  }

  UT_OWN_FRAME bool assign(const Expression &target, const Value &value, Scope &scope)
  {
    if (target.kind == Expression::Kind::name) {
      return put(target.name, value, scope);
    }
    int32_t count = 0;
    if (value.is(Value::Kind::points)) {
      return points_as_values(target);
    }
    if (value.is_scalar()) {
      return wrong_count(target.item_count, 1);
    }
    if (!context_.enter() || !length(context_, value, count)) {
      return false;
    }
    if (count != target.item_count) {
      return wrong_count(target.item_count, count);
    }
    for (int32_t i = 0; i < count; i++) {
      Value item;
      if (!context_.step() || !element(context_, value, i, item) || !assign(*target.items[i], item, scope)) {
        return false;
      }
    }
    context_.leave();
    return true;
  }
  UT_OWN_FRAME bool points_as_values(const Expression &target)
  {
    return context_.fail({"the points can't be divided into ",
                          target.item_count,
                          " values. The columns are `p[:, 0]`, `p[:, 1]` "
                          "and `p[:, 2]`."});
  }
  UT_OWN_FRAME bool wrong_count(int32_t names, int32_t values)
  {
    return context_.fail({"there ",
                          values == 1 ? "is " : "are ",
                          values,
                          values == 1 ? " value" : " values",
                          " for ",
                          names,
                          names == 1 ? " name" : " names"});
  }

  bool look_up(Name name, const Scope &scope, Value &out)
  {
    for (const Scope *s = &scope; s; s = s->outer) {
      const int32_t i = s->locals->find(name);
      if (i >= 0 && !s->values[i].is(Value::Kind::unset)) {
        out = s->values[i];
        return true;
      }
    }
    out = library_[name];
    return !out.is(Value::Kind::unset) || unknown(name, scope);
  }

  UT_OWN_FRAME bool unknown(Name name, const Scope &scope)
  {
    const std::string_view wanted = text(name);
    if (name == module_) {
      return context_.fail({"`np` has to be followed by a point and a function, as in `np.sin(x)`"});
    }
    Suggestion suggestion(wanted);
    for (const Scope *s = &scope; s; s = s->outer) {
      for (int32_t i = 0; i < s->locals->count; i++) {
        if (s->locals->names[i] == name) {
          return context_.fail({Piece::quoted(wanted), " has no value yet here"});
        }
        if (!s->values[i].is(Value::Kind::unset)) {
          suggestion.consider(text(s->locals->names[i]));
        }
      }
    }
    if (const std::string_view hint = hint_for_name(wanted); !hint.empty()) {
      return context_.fail({Piece::quoted(wanted), " isn't available. ", hint});
    }
    if (np_[name].is(Value::Kind::library)) {
      const util::string called = full_name(*np_[name].library);
      return context_.fail({Piece::quoted(wanted), " isn't available. Write `", std::string_view(called), "(...)`."});
    }
    for (const LibraryFunction &f : shape_functions()) {
      suggestion.consider(f.name);
    }
    for (const LibraryFunction &f : python_functions()) {
      suggestion.consider(f.name);
    }
    suggestion.consider("np");
    suggestion.consider("pi");
    if (suggestion.best().empty()) {
      return context_.fail({"unknown name ", Piece::quoted(wanted)});
    }
    return context_.fail(
        {"unknown name ", Piece::quoted(wanted), ". Did you mean ", Piece::quoted(suggestion.best()), "?"});
  }

  /* ---- expressions ---- */

  bool decide(const Expression &e, Scope &scope, bool &out)
  {
    Value value;
    if (!evaluate(e, scope, value)) {
      return false;
    }
    context_.move_to(e.at);
    return truth(context_, value, out);
  }

  bool evaluate(const Expression &e, Scope &scope, Value &out)
  {
    context_.move_to(e.at);
    if (!context_.step()) {
      return false;
    }
    if (e.kind == Expression::Kind::constant) {
      out = e.value;
      return true;
    }
    if (e.kind == Expression::Kind::name) {
      return look_up(e.name, scope, out);
    }
    if (!context_.enter() || !evaluate_parts(e, scope, out)) {
      return false;
    }
    context_.leave();
    return true;
  }

  bool evaluate_parts(const Expression &e, Scope &scope, Value &out)
  {
    switch (e.kind) {
      case Expression::Kind::attribute:
        return attribute(e, scope, out);
      case Expression::Kind::tuple:
      case Expression::Kind::list:
        return list(e, scope, out);
      case Expression::Kind::comprehension:
        return comprehension(e, scope, out);
      case Expression::Kind::calculation:
        return calculation(e, scope, out);
      case Expression::Kind::comparison:
        return comparison(e, scope, out);
      case Expression::Kind::all:
      case Expression::Kind::any:
        for (int32_t i = 0; i < e.item_count; i++) {
          bool is_true = false;
          if (!evaluate(*e.items[i], scope, out)) {
            return false;
          }
          if (i + 1 == e.item_count) {
            return true;
          }
          context_.move_to(e.items[i]->at);
          if (!truth(context_, out, is_true)) {
            return false;
          }
          if (is_true == (e.kind == Expression::Kind::any)) {
            return true;
          }
        }
        return true;
      case Expression::Kind::negation: {
        bool is_true = false;
        if (!decide(*e.items[0], scope, is_true)) {
          return false;
        }
        out = Value::of_truth(!is_true);
        return true;
      }
      case Expression::Kind::sign: {
        Value value;
        if (!evaluate(*e.items[0], scope, value)) {
          return false;
        }
        context_.move_to(e.at);
        return calculate_sign(context_, e.symbol, value, out) && context_.built();
      }
      case Expression::Kind::choice: {
        bool is_true = false;
        return decide(*e.items[0], scope, is_true) && evaluate(*e.items[is_true ? 1 : 2], scope, out);
      }
      case Expression::Kind::subscript:
        return subscript_of(e, scope, out);
      case Expression::Kind::call:
        return call(e, scope, out);
      case Expression::Kind::constant:
      case Expression::Kind::name:
      case Expression::Kind::slice:
      case Expression::Kind::star:
        break;
    }
    return context_.fail({"this isn't expected here"});
  }

  UT_OWN_FRAME bool list(const Expression &e, Scope &scope, Value &out)
  {
    Value made;
    if (!make_list(
            context_, e.kind == Expression::Kind::list ? Value::Kind::list : Value::Kind::tuple, e.item_count, made))
    {
      return false;
    }
    for (int32_t i = 0; i < e.item_count; i++) {
      if (!evaluate(*e.items[i], scope, made.list->items[i])) {
        return false;
      }
    }
    out = made;
    return true;
  }

  UT_OWN_FRAME bool calculation(const Expression &e, Scope &scope, Value &out)
  {
    Value all;
    if (!evaluate(*e.items[0], scope, all)) {
      return false;
    }
    for (int32_t i = 1; i < e.item_count; i++) {
      Value next, result;
      if (!evaluate(*e.items[i], scope, next)) {
        return false;
      }
      context_.move_to(e.operations[i - 1].at);
      if (!calculate(context_, e.operations[i - 1].symbol, all, next, result) || !context_.built()) {
        return false;
      }
      all = result;
    }
    out = all;
    return true;
  }

  /** a < b < c means a < b and b < c. */
  UT_OWN_FRAME bool comparison(const Expression &e, Scope &scope, Value &out)
  {
    Value left, all;
    if (!evaluate(*e.items[0], scope, left)) {
      return false;
    }
    for (int32_t i = 1; i < e.item_count; i++) {
      Value right, result;
      const Operation &operation = e.operations[i - 1];
      if (!evaluate(*e.items[i], scope, right)) {
        return false;
      }
      context_.move_to(operation.at);
      if (operation.is_none || operation.is_not_none) {
        result = Value::of_truth(left.is(Value::Kind::none) == operation.is_none);
      }
      else if (!compare(context_, operation.symbol, left, right, result) || !context_.built()) {
        return false;
      }
      if (i == 1 || all.is(Value::Kind::truth)) { /* it was true, or the loop would have ended */
        all = result;
      }
      else {
        const Value before = all;
        if (!apply(context_, Fn::logic_and, before, result, all) || !context_.built()) {
          return false;
        }
      }
      if (all.is(Value::Kind::truth) && !all.truth) {
        break;
      }
      left = right;
    }
    out = all;
    return true;
  }

  UT_OWN_FRAME bool comprehension(const Expression &e, Scope &scope, Value &out)
  {
    Value made, first;
    if (!evaluate(*e.clauses[0].over, scope, first) || !context_.step(e.locals.count) ||
        !make_list(context_, Value::Kind::list, 0, made))
    {
      return false;
    }
    Scope *own = context_.memory.make<Scope>();
    own->locals = &e.locals;
    own->values = context_.memory.array<Value>(size_t(e.locals.count));
    own->outer = &scope;
    out = made;
    return clause(e, 0, first, *own, *made.list);
  }

  /** All passes of clause @p i, and in each of them those of the clauses after it. */
  bool clause(const Expression &e, int32_t i, const Value &over, Scope &scope, List &out)
  {
    const Clause &c = e.clauses[i];
    int32_t count = 0;
    context_.move_to(c.over->at);
    if (!context_.enter() || !length(context_, over, count)) {
      return false;
    }
    for (int32_t j = 0; j < (over.has_list() ? over.list->count : count); j++) {
      bool take = true;
      if (!pass(*c.target, over, j, scope)) {
        return false;
      }
      for (int32_t k = 0; k < c.condition_count && take; k++) {
        if (!decide(*c.conditions[k], scope, take)) {
          return false;
        }
      }
      if (!take) {
        continue;
      }
      Value value;
      if (i + 1 < e.clause_count) {
        if (!evaluate(*e.clauses[i + 1].over, scope, value) || !clause(e, i + 1, value, scope, out)) {
          return false;
        }
        continue;
      }
      if (!evaluate(*e.items[0], scope, value)) {
        return false;
      }
      context_.move_to(e.at);
      if (!fits(int64_t(out.count) + 1)) {
        return false;
      }
      append(context_.memory, out, value);
    }
    context_.leave();
    return true;
  }

  UT_OWN_FRAME bool subscript_of(const Expression &e, Scope &scope, Value &out)
  {
    Value value;
    const int32_t count = e.item_count - 1;
    if (!evaluate(*e.items[0], scope, value)) {
      return false;
    }
    Index *indices = context_.memory.array<Index>(size_t(count));
    for (int32_t i = 0; i < count; i++) {
      const Expression &item = *e.items[i + 1];
      if (item.kind != Expression::Kind::slice) {
        if (!evaluate(item, scope, indices[i].value)) {
          return false;
        }
        continue;
      }
      indices[i].kind = Index::Kind::slice;
      for (int j = 0; j < 3; j++) {
        if (item.items[j] && !evaluate(*item.items[j], scope, indices[i].bound[j])) {
          return false;
        }
      }
    }
    context_.move_to(e.at);
    return subscript(context_, value, util::span<const Index>(indices, size_t(count)), out) && context_.built();
  }

  /* ---- attributes ---- */

  bool is_module(const Expression &e) const
  {
    return e.kind == Expression::Kind::name && e.name == module_;
  }

  /** `np.name`; `linalg` and what follows it is one of them. */
  bool of_module(const Expression &e, bool &is_np, Value &out)
  {
    const Expression &from = *e.items[0];
    const bool linalg = from.kind == Expression::Kind::attribute && from.name == linalg_ && is_module(*from.items[0]);
    is_np = linalg || is_module(from);
    if (!is_np) {
      return true;
    }
    out = linalg && e.name != norm_ ? Value() : np_[e.name];
    return !out.is(Value::Kind::unset) || not_in_module(e.name, linalg);
  }

  UT_OWN_FRAME bool not_in_module(Name name, bool linalg)
  {
    if (linalg) {
      return context_.fail({"`np.linalg` only has `norm`"});
    }
    const std::string_view wanted = text(name);
    if (name == linalg_) {
      return context_.fail({"`np.linalg` has to be followed by `.norm(...)`"});
    }
    util::string called;
    Piece("np.").append_to(called);
    Piece(wanted.substr(0, 60)).append_to(called);
    const Piece found = Piece::quoted(called);
    if (const std::string_view hint = hint_for_np(wanted); !hint.empty()) {
      return context_.fail({found, " isn't available. ", hint});
    }
    if (library_[name].is(Value::Kind::library)) {
      return context_.fail({found, " isn't available. Write ", Piece::quoted(wanted), " without `np.`."});
    }
    Suggestion suggestion(wanted);
    util::string all;
    for (const LibraryFunction &f : np_functions()) {
      suggestion.consider(f.name);
      Piece(f.name).append_to(all);
      Piece(" ").append_to(all);
    }
    suggestion.consider("pi");
    if (!suggestion.best().empty()) {
      return context_.fail({found, " isn't available. Did you mean `np.", suggestion.best(), "`?"});
    }
    return context_.fail({found, " isn't available. np has: ", std::string_view(all), "pi"});
  }

  bool attribute(const Expression &e, Scope &scope, Value &out)
  {
    bool is_np = false;
    if (!of_module(e, is_np, out)) {
      return false;
    }
    if (is_np) {
      return true;
    }
    Value value;
    if (!evaluate(*e.items[0], scope, value)) {
      return false;
    }
    context_.move_to(e.at);
    return no_attribute(e, value);
  }

  UT_OWN_FRAME bool no_attribute(const Expression &e, const Value &value)
  {
    const std::string_view name = text(e.name);
    const std::string_view of = e.items[0]->kind == Expression::Kind::name ? text(e.items[0]->name) : "";
    if (e.name == append_) {
      if (value.is(Value::Kind::list)) {
        return context_.fail({"`.append` has to be called, as in `values.append(x)`"});
      }
      const util::string what = describe(value);
      return context_.fail({"only lists have `.append`, not ", std::string_view(what)});
    }
    util::string hint, called;
    hint_for_attribute(value, of.substr(0, 40), name, hint);
    if (hint.size() == 0 && np_[e.name].is(Value::Kind::library)) {
      const util::string function = full_name(*np_[e.name].library);
      for (const Piece &piece : {Piece("Write `"), Piece(std::string_view(function)), Piece("(...)`.")}) {
        piece.append_to(hint);
      }
    }
    Piece(".").append_to(called);
    Piece(name.substr(0, 60)).append_to(called);
    return context_.fail({Piece::quoted(called), " isn't available", hint.size() ? ". " : "", std::string_view(hint)});
  }

  /* ---- calls ---- */

  bool call(const Expression &e, Scope &scope, Value &out)
  {
    const Expression &callee = *e.items[0];
    const bool appends = callee.kind == Expression::Kind::attribute && callee.name == append_;
    Value function; /* or the list that grows */
    List *values = nullptr;
    NamedValue *named = nullptr;
    if (!(appends ? appended_list(callee, scope, function) : evaluate(callee, scope, function)) ||
        !arguments(e, scope, values, named))
    {
      return false;
    }
    context_.move_to(e.at);
    if (appends) {
      out = Value::of_none();
      return append_to(*function.list, *values, e.keyword_count);
    }
    const util::span<const Value> given(values->items, size_t(values->count));
    const util::span<const NamedValue> given_named(named, size_t(e.keyword_count));
    if (function.is(Value::Kind::library)) {
      return call_library(context_, *function.library, given, given_named, out) && context_.built();
    }
    if (!function.is(Value::Kind::function)) {
      return not_a_function(callee, function);
    }
    Scope *own = nullptr;
    if (!prepare(*function.function, given, given_named, own) || !context_.enter_call() ||
        !run_function(*function.function, *own, out))
    {
      return false;
    }
    context_.leave_call();
    context_.move_to(e.at);
    return true;
  }

  UT_OWN_FRAME bool not_a_function(const Expression &callee, const Value &value)
  {
    const util::string what = describe(value);
    const char *hint = value.is_scalar() || value.is(Value::Kind::points) || value.is(Value::Kind::array) ?
                           ". To multiply, write `*`." :
                       value.is_sequence() ? ". Is a comma missing before the `(`?" :
                                             "";
    if (callee.kind == Expression::Kind::name) {
      return context_.fail(
          {Piece::quoted(text(callee.name)),
           " isn't a function here, but ",
           std::string_view(what),
           library_[callee.name].is(Value::Kind::library) ? ". Give that value another name than the function." :
                                                            hint});
    }
    return context_.fail({std::string_view(what), " isn't a function", hint});
  }

  UT_OWN_FRAME bool appended_list(const Expression &callee, Scope &scope, Value &out)
  {
    if (!evaluate(*callee.items[0], scope, out)) {
      return false;
    }
    context_.move_to(callee.at);
    return out.is(Value::Kind::list) || no_attribute(callee, out);
  }

  UT_OWN_FRAME bool append_to(List &list, const List &values, int32_t named)
  {
    if (values.count != 1 || named > 0) {
      return context_.fail({"`.append` takes one value"});
    }
    if (!fits(int64_t(list.count) + 1)) {
      return false;
    }
    append(context_.memory, list, values.items[0]);
    return true;
  }

  UT_OWN_FRAME bool arguments(const Expression &e, Scope &scope, List *&values, NamedValue *&named)
  {
    values = context_.memory.make<List>();
    values->capacity = e.item_count - 1;
    values->items = context_.memory.array<Value>(size_t(values->capacity));
    for (int32_t i = 1; i < e.item_count; i++) {
      const Expression &item = *e.items[i];
      const bool star = item.kind == Expression::Kind::star;
      Value value;
      int32_t count = 0;
      if (!evaluate(star ? *item.items[0] : item, scope, value)) {
        return false;
      }
      if (!star) {
        append(context_.memory, *values, value);
        continue;
      }
      context_.move_to(item.at);
      if (!length(context_, value, count) || !fits(int64_t(values->count) + count) || !context_.step(count)) {
        return false;
      }
      for (int32_t j = 0; j < count; j++) {
        Value one;
        if (!element(context_, value, j, one)) {
          return false;
        }
        append(context_.memory, *values, one);
      }
    }
    named = context_.memory.array<NamedValue>(size_t(e.keyword_count));
    for (int32_t i = 0; i < e.keyword_count; i++) {
      named[i].name = text(e.keywords[i].name);
      named[i].number = e.keywords[i].name;
      if (!evaluate(*e.keywords[i].value, scope, named[i].value)) {
        return false;
      }
    }
    return true;
  }

  /** The names of a function's arguments: "a, b". At most 10 of them. */
  util::string parameter_list(const Definition &d) const
  {
    util::string all;
    for (int32_t i = 0; i < d.parameter_count && i < 10; i++) {
      Piece(i ? ", " : "").append_to(all);
      Piece(text(d.parameters[i].name).substr(0, 40)).append_to(all);
    }
    Piece(d.parameter_count > 10 ? ", ..." : "").append_to(all);
    return all;
  }

  UT_OWN_FRAME bool too_many_arguments(const Definition &d, size_t count)
  {
    const util::string all = parameter_list(d);
    return context_.fail({Piece::quoted(d.name_text),
                          " got ",
                          int64_t(count),
                          count == 1 ? " argument" : " arguments",
                          d.parameter_count ? ", but has at most " : ", but has none",
                          d.parameter_count ? Piece(d.parameter_count) : "",
                          d.parameter_count ? ": " : "",
                          std::string_view(all)});
  }
  UT_OWN_FRAME bool wrong_argument(const Definition &d, std::string_view name, bool twice)
  {
    if (twice) {
      return context_.fail({Piece::quoted(d.name_text), " got ", Piece::quoted(name), " twice"});
    }
    const util::string all = parameter_list(d);
    return context_.fail({Piece::quoted(d.name_text),
                          " has no argument ",
                          Piece::quoted(name),
                          d.parameter_count ? ". It has: " : "",
                          std::string_view(all)});
  }
  UT_OWN_FRAME bool missing_argument(const Definition &d, Name name)
  {
    const util::string all = parameter_list(d);
    return context_.fail({Piece::quoted(d.name_text), " needs ", Piece::quoted(text(name)), ". Its arguments are: ",
                          std::string_view(all)});
  }

  /** Puts the arguments into the scope of a call. */
  UT_OWN_FRAME bool
  bind(const Function &function, util::span<const Value> values, util::span<const NamedValue> named, Scope &scope)
  {
    const Definition &d = *function.definition;
    if (values.size() > size_t(d.parameter_count)) {
      return too_many_arguments(d, values.size());
    }
    for (size_t i = 0; i < values.size(); i++) {
      put(d.parameters[i].name, values[i], scope);
    }
    for (const NamedValue &one : named) {
      const Name name = one.number;
      bool found = false;
      if (!context_.step(d.parameter_count)) {
        return false;
      }
      for (int32_t i = 0; i < d.parameter_count; i++) {
        found |= d.parameters[i].name == name;
      }
      if (!found || !scope.values[d.locals.find(name)].is(Value::Kind::unset)) {
        return wrong_argument(d, one.name, found);
      }
      put(name, one.value, scope);
    }
    for (int32_t i = 0; i < d.parameter_count; i++) {
      Value &value = scope.values[d.locals.find(d.parameters[i].name)];
      if (value.is(Value::Kind::unset)) {
        value = function.standards[i];
      }
      if (value.is(Value::Kind::unset)) {
        return missing_argument(d, d.parameters[i].name);
      }
    }
    return true;
  }

  Context &context_;
  const Syntax &syntax_;
  util::Vector<Value> library_, np_; /* by name */
  Name module_ = -1, linalg_ = -1, norm_ = -1, append_ = -1;
  Scope program_;
  /* `return` was reached, and everything up to the call ends. */
  bool returned_ = false;
  Value result_;
  Position returned_at_;
};

bool Interpreter::prepare(const Function &function, util::span<const Value> values, util::span<const NamedValue> named,
                          Scope *&out)
{
  const Definition &definition = *function.definition;
  if (!context_.step(definition.locals.count)) {
    return false;
  }
  out = context_.memory.make<Scope>();
  out->locals = &definition.locals;
  out->values = context_.memory.array<Value>(size_t(definition.locals.count));
  out->outer = function.scope;
  return bind(function, values, named, *out);
}

bool Interpreter::run_function(const Function &function, Scope &scope, Value &out)
{
  if (!block(function.definition->body, scope)) {
    return false;
  }
  out = returned_ ? result_ : Value::of_none();
  returned_at_ = returned_ ? returned_at_ : Position();
  returned_ = false;
  return true;
}

bool not_a_distance(Context &context, const Value &value)
{
  if (value.is(Value::Kind::none)) {
    return context.fail({"`sdf` returns nothing. It has to end with `return` and the distance."});
  }
  if (value.is(Value::Kind::points) && value.points->condition) {
    return context.fail(
        {"`sdf` returns a condition, but it has to return a distance, which is negative inside the solid"});
  }
  if (value.is(Value::Kind::points)) {
    return context.fail({"`sdf` returns ", value.points->columns, value.points->columns == 1 ? " column" : " columns",
                         " for each point, but it has to return one number for each point"});
  }
  const util::string what = describe(value);
  return context.fail({"`sdf` returns ",
                       std::string_view(what),
                       ", but it has to return one number for each point, which depends on p",
                       value.is_sequence() ? ". To join shapes, write `union(a, b)`, or `union(*parts)` for a list." :
                                             ""});
}

} // namespace

bool run(Context &context, const Syntax &syntax, int32_t &out)
{
  Interpreter interpreter(context, syntax);
  if (!interpreter.run_lines()) {
    return false;
  }
  const Value sdf = interpreter.value_of("sdf");
  if (!sdf.is(Value::Kind::function)) {
    context.move_to({});
    return context.fail({"the program has to define a function `sdf(p)` that returns the distance of each point"});
  }
  const Definition &definition = *sdf.function->definition;
  context.move_to(definition.at);
  if (definition.parameter_count == 0) {
    return context.fail({"`sdf` needs an argument p, the points"});
  }
  if (definition.parameter_count > 1) {
    return context.fail({"`sdf` can only have one argument, the points p. Their coordinates are `p[:, 0]`, `p[:, 1]` "
                         "and `p[:, 2]`."});
  }
  Points *points;
  if (!make_points(context, 3, false, points)) {
    return false;
  }
  for (int i = 0; i < 3; i++) {
    points->node[i] = context.builder.coordinate(i);
  }
  const Value p = Value::of_points(points);
  Scope *scope = nullptr;
  Value distance;
  if (!interpreter.prepare(*sdf.function, util::span<const Value>(&p, 1), {}, scope) ||
      !interpreter.run_function(*sdf.function, *scope, distance))
  {
    return false;
  }
  const bool is_distance =
      distance.is(Value::Kind::points) && distance.points->columns == 0 && !distance.points->condition;
  const bool constant = is_distance && context.builder.is_constant(distance.points->node[0]);
  if (!is_distance || constant) {
    const Position end = interpreter.returned_at();
    context.move_to(end.line > 0 ? end : definition.at);
    return constant ? context.fail({"the result of `sdf` is ", context.builder.value(distance.points->node[0]),
                                    " at all points. It has to depend on p."}) :
                      not_a_distance(context, distance);
  }
  out = distance.points->node[0];
  return true;
}

bool run_lines(Context &context, const Syntax &syntax, std::string_view name, Value &out)
{
  Interpreter interpreter(context, syntax);
  if (!interpreter.run_lines()) {
    return false;
  }
  out = interpreter.value_of(name);
  return true;
}

} // namespace ubertopo::implicit::lang
