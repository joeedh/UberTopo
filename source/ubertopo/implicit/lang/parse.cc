/* The parser: recursive descent, but chains of operators of the same precedence, `elif` and `a[0][0]` are loops. What
 * recurses counts its levels, so the text can't use up the stack. */

#include <algorithm>

#include "ubertopo/implicit/lang/syntax.h"

namespace ubertopo::implicit::lang {

namespace {

struct Hint {
  std::string_view word, text;
};
/* Python that isn't in the language. */
constexpr Hint kRefused[] = {
    {"while", "Use `for i in range(n)`."},
    {"break", "Use `if` for the passes that should do something."},
    {"continue", "Use `if` for the passes that should do something."},
    {"lambda", "Write a function with `def` in a line of its own."},
    {"class", "Use functions, lists and tuples."},
    {"try", "A mistake always stops the program."},
    {"raise", "A mistake always stops the program."},
    {"assert", "Leave it out."},
    {"with", "Leave it out."},
    {"global", "A function can read the names around it, but has to return what it changes."},
    {"nonlocal", "A function can read the names around it, but has to return what it changes."},
    {"yield", "Make a list and return it."},
    {"del", "Leave it out."},
    {"async", "Leave it out."},
    {"await", "Leave it out."},
};

/* From loose to tight. The operand of a sign or of ** isn't in this order. */
enum Level { kAny, kAll, kNot, kComparison, kBar, kAmpersand, kSum, kProduct, kNoOperator };

Level level_of(const Token &token)
{
  if (token.kind == Token::Kind::keyword) {
    return token.text == "or"  ? kAny :
           token.text == "and" ? kAll :
           token.text == "in" || token.text == "is" || token.text == "not" ? kComparison :
                                                                             kNoOperator;
  }
  switch (token.kind == Token::Kind::symbol ? token.symbol : Symbol::none) {
    case Symbol::less:
    case Symbol::greater:
    case Symbol::less_equal:
    case Symbol::greater_equal:
    case Symbol::equal:
    case Symbol::not_equal:
      return kComparison;
    case Symbol::bar:
      return kBar;
    case Symbol::ampersand:
      return kAmpersand;
    case Symbol::plus:
    case Symbol::minus:
      return kSum;
    case Symbol::star:
    case Symbol::slash:
    case Symbol::slash_slash:
    case Symbol::percent:
    case Symbol::at:
      return kProduct;
    default:
      return kNoOperator;
  }
}

class Parser {
public:
  Parser(const util::Vector<Token> &tokens, Memory &memory, Syntax &out, ReadFault &fault)
      : tokens_(tokens), memory_(memory), out_(out), fault_(fault)
  {
  }

  bool run()
  {
    const size_t first = statements_.size();
    while (now().kind != Token::Kind::end) {
      if (now().kind == Token::Kind::indent) {
        return fail(now().at, {"this line is indented, but no line above it begins a block"});
      }
      if (!statement()) {
        return false;
      }
    }
    out_.block.statements = pop(statements_, first);
    out_.block.count = popped_;
    out_.locals = pop_locals(0);
    return true;
  }

private:
  /** Counts a level of nesting while it lives. */
  class Nested {
  public:
    explicit Nested(int &nested) : nested_(nested)
    {
      nested_++;
    }
    Nested(const Nested &) = delete;
    ~Nested()
    {
      nested_--;
    }

  private:
    int &nested_;
  };

  /* ---- tokens ---- */

  const Token &now() const
  {
    return tokens_[int(i_)];
  }
  const Token &following() const
  {
    return tokens_[int(std::min(i_ + 1, tokens_.size() - 1))];
  }
  void next()
  {
    if (now().kind != Token::Kind::end) {
      i_++;
    }
  }
  bool accept(Symbol symbol)
  {
    const bool found = now().is(symbol);
    if (found) {
      next();
    }
    return found;
  }
  bool accept(std::string_view keyword)
  {
    const bool found = now().is(keyword);
    if (found) {
      next();
    }
    return found;
  }

  /* ---- faults ---- */

  bool fail(Position at, std::initializer_list<Piece> pieces)
  {
    return set_fault(fault_, at, pieces);
  }
  bool too_deep(Position at)
  {
    return fail(at, {"this is nested too deep: at most ", kMostNestedText, " levels"});
  }
  bool refused(const Token &token)
  {
    for (const Hint &hint : kRefused) {
      if (token.is(hint.word)) {
        return fail(token.at, {Piece::quoted(token.text), " isn't available. ", hint.text});
      }
    }
    return false;
  }
  /** The present token isn't what the grammar needs. @p expected: "`:`", or empty. */
  bool unexpected(std::string_view expected)
  {
    const Token &token = now();
    const Token *open = open_bracket();
    if (token.kind == Token::Kind::keyword) {
      refused(token);
    }
    if (token.is(Symbol::left_brace) && expected != "`:`") {
      return fail(token.at, {"dicts and sets aren't available. Use a list of tuples."});
    }
    if (token.is(Symbol::dots)) {
      return fail(token.at, {"`...` isn't available. The columns of p are `p[:, 0]`, `p[:, 1]` and `p[:, 2]`."});
    }
    if (token.is(Symbol::walrus)) {
      return fail(token.at, {"`:=` isn't available. Assign the name in a line of its own."});
    }
    if (token.is(Symbol::caret) || token.is(Symbol::shift_left) || token.is(Symbol::shift_right)) {
      return fail(token.at, {Piece::quoted(token.text), " isn't available. A power is written `a**b`."});
    }
    if (i_ > 0 && other_language(tokens_[int(i_ - 1)])) {
      return false;
    }
    const char *what = token.kind == Token::Kind::newline || token.kind == Token::Kind::dedent ? "the end of the line" :
                       token.kind == Token::Kind::end                                         ? "the end of the text" :
                       token.kind == Token::Kind::indent ? "a line that is indented further" :
                       token.kind == Token::Kind::text   ? "a text" :
                                                           nullptr;
    const Piece found = what ? Piece(what) : Piece::quoted(token.text);
    if (!open && (token.is(Symbol::right_parenthesis) || token.is(Symbol::right_bracket))) {
      return fail(token.at, {"there is no opening bracket for this ", found});
    }
    if (open && !expected.empty() && open->at.line != token.at.line) {
      return fail(token.at, {"expected ", expected, ", but found ", found, ". The ", Piece::quoted(open->text),
                             " in line ", open->at.line, " isn't closed yet."});
    }
    if (expected.empty()) {
      return fail(token.at, {found, " isn't expected here"});
    }
    if (token.is(Symbol::assign)) {
      return fail(token.at, {"expected ", expected, ", but found `=`. To compare, write `==`."});
    }
    return fail(token.at, {"expected ", expected, ", but found ", found});
  }
  /** Refuses what other languages have at this place. @p before: the token before the present one. */
  bool other_language(const Token &before)
  {
    const Token &token = now();
    if (token.is(Symbol::slash_slash)) {
      return !fail(token.at, {"a value can't begin with `//`. A comment begins with `#`."});
    }
    if ((token.is(Symbol::ampersand) && before.is(Symbol::ampersand)) ||
        (token.is(Symbol::bar) && before.is(Symbol::bar)))
    {
      return !fail(before.at, {token.is(Symbol::bar) ? "`||` isn't available. Write `or`, and `|`" :
                                                       "`&&` isn't available. Write `and`, and `&`",
                               " for conditions on p, as in `(x > 0) ", token.text, " (y > 0)`."});
    }
    if (token.kind == Token::Kind::name && before.kind == Token::Kind::name && token.at.line == before.at.line) {
      return !fail(token.at, {Piece::quoted(token.text), " can't stand after ", Piece::quoted(before.text),
                              ". The text has to be only the program, and comments begin with `#`."});
    }
    return false;
  }
  /** The innermost bracket before the present token that isn't closed, or null. */
  const Token *open_bracket() const
  {
    int closed = 0;
    for (size_t i = i_; i > 0; i--) {
      const Token &token = tokens_[int(i - 1)];
      if (token.is(Symbol::right_parenthesis) || token.is(Symbol::right_bracket)) {
        closed++;
      }
      else if ((token.is(Symbol::left_parenthesis) || token.is(Symbol::left_bracket)) && --closed < 0) {
        return &token;
      }
    }
    return nullptr;
  }
  bool expect(Symbol symbol, std::string_view name)
  {
    return accept(symbol) || unexpected(name);
  }
  /** The end of a bracket that was opened at @p open. */
  bool close(Symbol symbol, const Token &open)
  {
    if (accept(symbol)) {
      return true;
    }
    const std::string_view closing = symbol == Symbol::right_parenthesis ? "`,` or `)`" : "`,` or `]`";
    if (now().at.line == open.at.line) {
      return unexpected(closing);
    }
    refused(now());
    return fail(now().at, {"expected ", closing, ", because the ", Piece::quoted(open.text), " in line ", open.at.line,
                           " isn't closed yet"});
  }

  /* ---- what is collected before its number is known ---- */

  template <typename T> const T *pop(util::Vector<T> &stack, size_t first)
  {
    const size_t count = stack.size() - first;
    T *items = memory_.array<T>(count);
    std::copy_n(stack.data() + first, count, items);
    stack.resize(first);
    popped_ = int32_t(count);
    return items;
  }
  /** The names since @p first, each once. */
  Locals pop_locals(size_t first)
  {
    Name *begin = locals_.data() + first, *end = locals_.data() + locals_.size();
    std::sort(begin, end);
    locals_.resize(first + size_t(std::unique(begin, end) - begin));
    Locals result;
    result.names = pop(locals_, first);
    result.count = popped_;
    return result;
  }

  /* ---- expressions ---- */

  Expression *make(Expression::Kind kind, Position at)
  {
    Expression *e = memory_.make<Expression>();
    e->kind = kind;
    e->at = at;
    return e;
  }
  /** Ends the making of @p e, whose parts are all there. @p levels: how many it adds itself. */
  bool finish(Expression *e, const Expression *&out, int levels = 1)
  {
    int deepest = 0;
    const auto look = [&](const Expression *part) {
      if (part && part->depth > deepest) {
        deepest = part->depth;
      }
    };
    for (int i = 0; i < e->item_count; i++) {
      look(e->items[i]);
    }
    for (int i = 0; i < e->keyword_count; i++) {
      look(e->keywords[i].value);
    }
    for (int i = 0; i < e->clause_count; i++) {
      look(e->clauses[i].target);
      look(e->clauses[i].over);
      for (int j = 0; j < e->clauses[i].condition_count; j++) {
        look(e->clauses[i].conditions[j]);
      }
    }
    if (nested_ + deepest + levels > kMostNestedText) {
      return too_deep(e->at);
    }
    e->depth = int16_t(deepest + levels);
    out = e;
    return true;
  }
  /** Takes the items since @p first. */
  void take_items(Expression *e, size_t first)
  {
    e->items = pop(items_, first);
    e->item_count = popped_;
  }

  /** `a if c else b`, or anything without a comma. */
  bool expression(const Expression *&out)
  {
    Nested nested(nested_);
    if (nested_ > kMostNestedText) {
      return too_deep(now().at);
    }
    const Position at = now().at;
    const size_t first = items_.size();
    if (!chain(kAny, out)) {
      return false;
    }
    if (!accept("if")) {
      return true;
    }
    const Expression *yes = out, *condition = nullptr, *no = nullptr;
    if (!chain(kAny, condition)) {
      return false;
    }
    if (!accept("else")) {
      return unexpected("`else`");
    }
    if (!expression(no)) {
      return false;
    }
    items_.append(condition);
    items_.append(yes);
    items_.append(no);
    Expression *e = make(Expression::Kind::choice, at);
    take_items(e, first);
    return finish(e, out);
  }

  /** chain() for a part of another chain. */
  bool operand(int loosest, const Expression *&out)
  {
    Nested nested(nested_);
    return nested_ > kMostNestedText ? too_deep(now().at) : chain(loosest, out);
  }

  /** Operators of @p loosest or a tighter level. */
  bool chain(int loosest, const Expression *&out)
  {
    const Position at = now().at;
    if (loosest <= kNot && now().is("not")) {
      next();
      const size_t first = items_.size();
      if (!operand(kNot, out)) {
        return false;
      }
      items_.append(out);
      Expression *e = make(Expression::Kind::negation, at);
      take_items(e, first);
      if (!finish(e, out)) {
        return false;
      }
    }
    else if (!sign(out)) {
      return false;
    }
    while (true) {
      const Level now_level = level_of(now());
      if (now_level == kNoOperator || now_level < loosest) {
        return true;
      }
      const size_t first = items_.size(), first_operation = operations_.size();
      items_.append(out);
      while (level_of(now()) == now_level) {
        const Expression *right = nullptr;
        if (!operation(now_level) || !operand(now_level + 1, right)) {
          return false;
        }
        const Operation &made = operations_.last();
        if ((made.is_none || made.is_not_none) &&
            !(right->kind == Expression::Kind::constant && right->value.is(Value::Kind::none)))
        {
          return fail(made.at, {"`is` can only be used with `None`. To compare values, write `==`."});
        }
        items_.append(right);
      }
      Expression *e = make(now_level == kAny        ? Expression::Kind::any :
                           now_level == kAll        ? Expression::Kind::all :
                           now_level == kComparison ? Expression::Kind::comparison :
                                                      Expression::Kind::calculation,
                           at);
      e->operations = pop(operations_, first_operation);
      take_items(e, first);
      if (!finish(e, out)) {
        return false;
      }
    }
  }

  /** The operator itself. */
  bool operation(Level level)
  {
    Operation operation;
    operation.at = now().at;
    operation.symbol = now().symbol;
    if (level == kComparison && now().kind == Token::Kind::keyword) {
      if (!now().is("is")) {
        return fail(now().at, {"`in` is only available in `for`. Write `x == a or x == b`."});
      }
      next();
      operation.is_not_none = accept("not");
      operation.is_none = !operation.is_not_none;
      operations_.append(operation);
      return true;
    }
    next();
    operations_.append(operation);
    return true;
  }

  /** `-a`, `+a`, `~a`, or a power. A power binds tighter than the sign before it, but not than one in its exponent. */
  bool sign(const Expression *&out)
  {
    const Token &token = now();
    if (token.is(Symbol::minus) || token.is(Symbol::plus) || token.is(Symbol::tilde)) {
      Nested nested(nested_);
      if (nested_ > kMostNestedText) {
        return too_deep(token.at);
      }
      next();
      const size_t first = items_.size();
      if (!sign(out)) {
        return false;
      }
      items_.append(out);
      Expression *e = make(Expression::Kind::sign, token.at);
      e->symbol = token.symbol;
      take_items(e, first);
      return finish(e, out);
    }
    if (!postfix(out)) {
      return false;
    }
    if (!now().is(Symbol::star_star)) {
      return true;
    }
    Nested nested(nested_);
    if (nested_ > kMostNestedText) {
      return too_deep(now().at);
    }
    const Position at = out->at;
    const size_t first = items_.size(), first_operation = operations_.size();
    items_.append(out);
    const Expression *exponent = nullptr;
    if (!operation(kProduct) || !sign(exponent)) {
      return false;
    }
    items_.append(exponent);
    Expression *e = make(Expression::Kind::calculation, at);
    e->operations = pop(operations_, first_operation);
    take_items(e, first);
    return finish(e, out);
  }

  /** Calls, indices and attributes after a value. */
  bool postfix(const Expression *&out)
  {
    if (!atom(out)) {
      return false;
    }
    while (true) {
      if (now().is(Symbol::left_parenthesis)) {
        if (!call(out)) {
          return false;
        }
      }
      else if (now().is(Symbol::left_bracket)) {
        if (!subscript(out)) {
          return false;
        }
      }
      else if (now().is(Symbol::dot)) {
        next();
        if (now().kind != Token::Kind::name) {
          return unexpected("a name");
        }
        const size_t first = items_.size();
        items_.append(out);
        Expression *e = make(Expression::Kind::attribute, out->at);
        e->name = out_.names.add(now().text);
        next();
        take_items(e, first);
        if (!finish(e, out)) {
          return false;
        }
      }
      else {
        return true;
      }
    }
  }

  bool call(const Expression *&out)
  {
    const Token &open = now();
    next();
    const size_t first = items_.size(), first_keyword = keywords_.size();
    items_.append(out);
    while (!now().is(Symbol::right_parenthesis)) {
      if (!argument(first, first_keyword)) {
        return false;
      }
      if (!accept(Symbol::comma)) {
        break;
      }
    }
    if (!close(Symbol::right_parenthesis, open)) {
      return false;
    }
    Expression *e = make(Expression::Kind::call, out->at);
    e->keywords = pop(keywords_, first_keyword);
    e->keyword_count = popped_;
    take_items(e, first);
    return finish(e, out);
  }

  bool argument(size_t first, size_t first_keyword)
  {
    const Position at = now().at;
    const Expression *value = nullptr;
    if (now().is(Symbol::star_star)) {
      return fail(at, {"`**` before an argument isn't available. Write the arguments one by one."});
    }
    if (accept(Symbol::star)) {
      if (!expression(value)) {
        return false;
      }
      const size_t first_item = items_.size();
      items_.append(value);
      Expression *star = make(Expression::Kind::star, at);
      take_items(star, first_item);
      if (!finish(star, value)) {
        return false;
      }
    }
    else if (now().kind == Token::Kind::name && following().is(Symbol::assign)) {
      Keyword keyword;
      keyword.at = at;
      keyword.name = out_.names.add(now().text);
      next();
      next();
      if (!expression(keyword.value)) {
        return false;
      }
      keywords_.append(keyword);
      return true;
    }
    else {
      if (!expression(value)) {
        return false;
      }
      if (now().is("for")) {
        if (!comprehension(at, value)) {
          return false;
        }
        if (items_.size() != first + 1 || keywords_.size() != first_keyword || now().is(Symbol::comma)) {
          return fail(at, {"next to other arguments, this needs brackets: `[... for ... in ...]`"});
        }
      }
    }
    if (keywords_.size() != first_keyword) {
      return fail(at, {"an argument without a name can't come after one with a name"});
    }
    items_.append(value);
    return true;
  }

  bool subscript(const Expression *&out)
  {
    const Token &open = now();
    next();
    const size_t first = items_.size();
    items_.append(out);
    if (now().is(Symbol::right_bracket)) {
      return fail(now().at, {"there is no index between the brackets"});
    }
    while (!now().is(Symbol::right_bracket)) {
      const Expression *index = nullptr;
      if (!index_or_slice(index)) {
        return false;
      }
      items_.append(index);
      if (!accept(Symbol::comma)) {
        break;
      }
    }
    if (!close(Symbol::right_bracket, open)) {
      return false;
    }
    Expression *e = make(Expression::Kind::subscript, out->at);
    take_items(e, first);
    return finish(e, out);
  }

  bool index_or_slice(const Expression *&out)
  {
    const Position at = now().at;
    if (!now().is(Symbol::colon) && !expression(out)) {
      return false;
    }
    if (!now().is(Symbol::colon)) {
      return true;
    }
    const size_t first = items_.size();
    items_.append(out);
    for (int part = 1; part < 3; part++) {
      const Expression *bound = nullptr;
      if (accept(Symbol::colon) && !now().is(Symbol::colon) && !now().is(Symbol::comma) &&
          !now().is(Symbol::right_bracket) && !expression(bound))
      {
        return false;
      }
      items_.append(bound);
    }
    Expression *e = make(Expression::Kind::slice, at);
    take_items(e, first);
    return finish(e, out);
  }

  bool atom(const Expression *&out)
  {
    const Token &token = now();
    if (token.kind == Token::Kind::name) {
      Expression *e = make(Expression::Kind::name, token.at);
      e->name = out_.names.add(token.text);
      next();
      out = e;
      return true;
    }
    if (token.is(Symbol::left_parenthesis) || token.is(Symbol::left_bracket)) {
      return bracket(out);
    }
    Value value;
    if (token.kind == Token::Kind::whole) {
      value = Value::of_whole(int64_t(token.number));
    }
    else if (token.kind == Token::Kind::decimal) {
      value = Value::of_number(token.number);
    }
    else if (token.kind == Token::Kind::text) {
      value = Value::of_text(texts());
    }
    else if (token.is("True") || token.is("False")) {
      value = Value::of_truth(token.is("True"));
    }
    else if (token.is("None")) {
      value = Value::of_none();
    }
    else if (token.is(Symbol::star)) {
      return fail(token.at,
                  {"`*` before a value is only available for the arguments of a call. Lists are joined with `+`."});
    }
    else {
      return unexpected("a value");
    }
    next();
    Expression *e = make(Expression::Kind::constant, token.at);
    e->value = value;
    out = e;
    return true;
  }

  /** Texts that follow each other are one text. Stays at the last of them. */
  std::string_view texts()
  {
    const size_t first = i_;
    size_t size = now().text.size();
    while (following().kind == Token::Kind::text) {
      next();
      size += now().text.size();
    }
    if (i_ == first) {
      return now().text;
    }
    char *joined = memory_.array<char>(size);
    char *at = joined;
    for (size_t i = first; i <= i_; i++) {
      const std::string_view part = tokens_[int(i)].text;
      at = std::copy(part.begin(), part.end(), at);
    }
    return {joined, size};
  }

  /** A list, a tuple, a comprehension, or only a value in parentheses. */
  bool bracket(const Expression *&out)
  {
    const Token &open = now();
    const bool square = open.is(Symbol::left_bracket);
    const Symbol closing = square ? Symbol::right_bracket : Symbol::right_parenthesis;
    next();
    const size_t first = items_.size();
    bool comma = false;
    while (!now().is(closing)) {
      const Expression *item = nullptr;
      if (!expression(item)) {
        return false;
      }
      if (!comma && now().is("for")) {
        out = item;
        return comprehension(open.at, out) && close(closing, open);
      }
      items_.append(item);
      if (!accept(Symbol::comma)) {
        break;
      }
      comma = true;
    }
    if (!close(closing, open)) {
      return false;
    }
    if (!square && !comma && items_.size() == first + 1) {
      out = items_.pop_back();
      return true;
    }
    Expression *e = make(square ? Expression::Kind::list : Expression::Kind::tuple, open.at);
    take_items(e, first);
    return finish(e, out);
  }

  /** Behind its element, which is @p out. */
  bool comprehension(Position at, const Expression *&out)
  {
    Nested nested(nested_);
    const size_t first = items_.size(), first_clause = clauses_.size(), first_local = locals_.size();
    items_.append(out);
    while (accept("for")) {
      Clause clause;
      if (!targets(clause.target)) {
        return false;
      }
      if (!accept("in")) {
        return unexpected("`in`");
      }
      if (!operand(kAny, clause.over)) {
        return false;
      }
      const size_t first_condition = items_.size();
      while (accept("if")) {
        const Expression *condition = nullptr;
        if (!operand(kAny, condition)) {
          return false;
        }
        items_.append(condition);
      }
      clause.conditions = pop(items_, first_condition);
      clause.condition_count = popped_;
      clauses_.append(clause);
    }
    Expression *e = make(Expression::Kind::comprehension, at);
    e->locals = pop_locals(first_local);
    e->clauses = pop(clauses_, first_clause);
    e->clause_count = popped_;
    take_items(e, first);
    return finish(e, out, 1 + e->clause_count);
  }

  /** Values with commas between them are a tuple. */
  bool expressions(const Expression *&out)
  {
    const Position at = now().at;
    if (!expression(out)) {
      return false;
    }
    if (!now().is(Symbol::comma)) {
      return true;
    }
    const size_t first = items_.size();
    items_.append(out);
    while (accept(Symbol::comma)) {
      if (now().kind == Token::Kind::newline || now().kind == Token::Kind::end || now().is(Symbol::assign) ||
          now().is(Symbol::semicolon) || now().is(Symbol::colon))
      {
        break;
      }
      if (!expression(out)) {
        return false;
      }
      items_.append(out);
    }
    Expression *e = make(Expression::Kind::tuple, at);
    take_items(e, first);
    return finish(e, out);
  }

  /* ---- targets ---- */

  bool cant_change_part(Position at)
  {
    return fail(at, {"a part of a list or an array can't be changed. Make a new one: `np.stack([x, y, z], axis=1)` for "
                     "points, `np.where(condition, a, b)` to change only some points, or `[... for ... in ...]` for a "
                     "list."});
  }
  /** Checks that @p e can be assigned, and notes its names. */
  bool target(const Expression &e)
  {
    if (e.kind == Expression::Kind::name) {
      locals_.append(e.name);
      return true;
    }
    if (e.kind == Expression::Kind::tuple || e.kind == Expression::Kind::list) {
      for (int i = 0; i < e.item_count; i++) {
        if (!target(*e.items[i])) {
          return false;
        }
      }
      return true;
    }
    if (e.kind == Expression::Kind::subscript) {
      return cant_change_part(e.at);
    }
    return fail(e.at, {"only names can be assigned"});
  }
  /** Those of a loop. */
  bool targets(const Expression *&out)
  {
    const Position at = now().at;
    if (!postfix(out)) {
      return false;
    }
    if (now().is(Symbol::comma)) {
      const size_t first = items_.size();
      items_.append(out);
      while (accept(Symbol::comma)) {
        if (now().is("in")) {
          break;
        }
        if (!postfix(out)) {
          return false;
        }
        items_.append(out);
      }
      Expression *e = make(Expression::Kind::tuple, at);
      take_items(e, first);
      if (!finish(e, out)) {
        return false;
      }
    }
    return target(*out);
  }

  /* ---- statements ---- */

  Statement *add_statement(Statement::Kind kind, Position at)
  {
    Statement *s = memory_.make<Statement>();
    s->kind = kind;
    s->at = at;
    statements_.append(s);
    return s;
  }

  /** A compound statement, or a line of simple ones. */
  bool statement()
  {
    const Token &token = now();
    if (token.is("def")) {
      return define();
    }
    if (token.is("if")) {
      return branch();
    }
    if (token.is("for")) {
      return loop();
    }
    if (token.is("elif") || token.is("else")) {
      return fail(token.at, {Piece::quoted(token.text), " has no `if` before it with the same indentation"});
    }
    if (token.is(Symbol::at)) {
      return fail(token.at, {"decorators aren't available"});
    }
    return simple_statements();
  }

  bool simple_statements()
  {
    while (true) {
      if (!simple_statement()) {
        return false;
      }
      const bool more = accept(Symbol::semicolon);
      if (now().kind == Token::Kind::newline) {
        next();
        return true;
      }
      if (!more) {
        return unexpected("");
      }
    }
  }

  bool simple_statement()
  {
    const Token &token = now();
    if (accept("pass")) {
      add_statement(Statement::Kind::nothing, token.at);
      return true;
    }
    if (accept("return")) {
      if (!in_function_) {
        return fail(token.at,
                    {"`return` is outside a function. Its line has to be indented as the others of the function."});
      }
      Statement *s = add_statement(Statement::Kind::give_back, token.at);
      return now().kind == Token::Kind::newline || now().is(Symbol::semicolon) || expressions(s->value);
    }
    if (token.is("import") || token.is("from")) {
      return import();
    }
    const Expression *value = nullptr;
    if (!expressions(value)) {
      return false;
    }
    if (now().is(Symbol::change)) {
      return change(*value);
    }
    if (accept(Symbol::colon)) { /* `name: type` or `name: type = value` */
      const Expression *type = nullptr;
      if (value->kind != Expression::Kind::name) {
        return fail(value->at, {"`:` isn't expected in this line"});
      }
      if (!expression(type)) {
        return false;
      }
      if (!now().is(Symbol::assign)) {
        add_statement(Statement::Kind::nothing, token.at);
        return true;
      }
    }
    if (!now().is(Symbol::assign)) {
      add_statement(Statement::Kind::expression, token.at)->value = value;
      return true;
    }
    const size_t first = items_.size();
    while (accept(Symbol::assign)) {
      if (!target(*value)) {
        return false;
      }
      items_.append(value);
      if (!expressions(value)) {
        return false;
      }
    }
    Statement *s = add_statement(Statement::Kind::assign, token.at);
    s->value = value;
    s->targets = pop(items_, first);
    s->target_count = popped_;
    return true;
  }

  /** `name += value` */
  bool change(const Expression &name)
  {
    const Token &token = now();
    if (name.kind == Expression::Kind::subscript) {
      return cant_change_part(name.at);
    }
    if (name.kind != Expression::Kind::name) {
      return fail(token.at, {"only a name can be changed with ", Piece::quoted(token.text)});
    }
    if (token.changes == Symbol::caret || token.changes == Symbol::shift_left || token.changes == Symbol::shift_right) {
      return fail(token.at, {Piece::quoted(token.text), " isn't available"});
    }
    next();
    const Expression *value = nullptr;
    if (!expressions(value)) {
      return false;
    }
    Statement *s = add_statement(Statement::Kind::change, token.at);
    s->symbol = token.changes;
    s->value = value;
    items_.append(&name);
    s->targets = pop(items_, items_.size() - 1);
    s->target_count = 1;
    locals_.append(name.name);
    return true;
  }

  /** `import numpy as np` does nothing. All others are faults. */
  bool import()
  {
    const Token &statement = now();
    next();
    const Token &module = now();
    if (statement.is("import") && module.text == "numpy") {
      next();
      if (accept("as")) {
        if (now().text != "np") {
          return fail(now().at, {"numpy is always called `np` here"});
        }
        next();
      }
      if (now().kind == Token::Kind::newline || now().is(Symbol::semicolon)) {
        add_statement(Statement::Kind::nothing, statement.at);
        return true;
      }
    }
    if (module.text == "math") {
      return fail(statement.at,
                  {"`math` can't be imported. `np` has `sin`, `cos`, `sqrt`, `pi` and more, and is already there."});
    }
    return fail(statement.at, {"nothing can be imported. The shapes and `np` are already there."});
  }

  /** What follows after a colon: a block with more indentation, or statements in the same line. */
  bool block(const Token &owner, Block &out)
  {
    Nested nested(nested_);
    if (nested_ > kMostNestedText) {
      return too_deep(owner.at);
    }
    if (now().is("if") && owner.is("else")) {
      return fail(now().at, {"write `elif` instead of `else if`"});
    }
    if (!accept(Symbol::colon)) {
      return unexpected("`:`");
    }
    const size_t first = statements_.size();
    if (now().kind != Token::Kind::newline) {
      if (now().is("def") || now().is("if") || now().is("for")) {
        return fail(now().at, {Piece::quoted(now().text), " has to begin a line of its own"});
      }
      if (!simple_statements()) {
        return false;
      }
    }
    else {
      next();
      if (now().kind != Token::Kind::indent) {
        return fail(now().at, {"an indented line has to follow after ", Piece::quoted(owner.text), " in line ",
                               owner.at.line});
      }
      next();
      while (now().kind != Token::Kind::dedent && now().kind != Token::Kind::end) {
        if (now().kind == Token::Kind::indent) {
          return fail(now().at, {"this line is indented further than the line before it"});
        }
        if (!statement()) {
          return false;
        }
      }
      if (now().kind == Token::Kind::dedent) {
        next();
      }
    }
    out.statements = pop(statements_, first);
    out.count = popped_;
    return true;
  }

  bool branch()
  {
    const Token &token = now();
    const size_t first = branches_.size();
    while (now().is("if") || now().is("elif") || now().is("else")) {
      const Token &word = now();
      if (word.is("if") && branches_.size() != first) {
        break; /* the next statement */
      }
      next();
      Branch made;
      if (!word.is("else") && !expression(made.condition)) {
        return false;
      }
      if (!block(word, made.block)) {
        return false;
      }
      branches_.append(made);
      if (word.is("else")) {
        break;
      }
    }
    Statement *s = add_statement(Statement::Kind::branch, token.at);
    s->branches = pop(branches_, first);
    s->branch_count = popped_;
    return true;
  }

  bool loop()
  {
    const Token &token = now();
    next();
    const Expression *target = nullptr, *over = nullptr;
    if (!targets(target)) {
      return false;
    }
    if (!accept("in")) {
      return unexpected("`in`");
    }
    Block body;
    if (!expressions(over) || !block(token, body)) {
      return false;
    }
    if (now().is("else")) {
      return fail(now().at, {"`else` after a loop isn't available"});
    }
    Statement *s = add_statement(Statement::Kind::loop, token.at);
    s->value = over;
    s->block = body;
    items_.append(target);
    s->targets = pop(items_, items_.size() - 1);
    s->target_count = 1;
    return true;
  }

  bool define()
  {
    const Token &token = now();
    next();
    if (now().kind != Token::Kind::name) {
      return unexpected("the function's name");
    }
    Definition *d = memory_.make<Definition>();
    d->at = token.at;
    d->name_text = now().text;
    d->name = out_.names.add(now().text);
    locals_.append(d->name);
    next();
    const Token &open = now();
    if (!expect(Symbol::left_parenthesis, "`(`")) {
      return false;
    }
    const size_t first_local = locals_.size(), first_parameter = parameters_.size();
    while (!now().is(Symbol::right_parenthesis)) {
      if (!parameter(first_parameter)) {
        return false;
      }
      if (!accept(Symbol::comma)) {
        break;
      }
    }
    if (!close(Symbol::right_parenthesis, open)) {
      return false;
    }
    d->parameters = pop(parameters_, first_parameter);
    d->parameter_count = popped_;
    const Expression *type = nullptr;
    if (accept(Symbol::arrow) && !expression(type)) {
      return false;
    }
    const bool was_in_function = in_function_;
    in_function_ = true;
    if (!block(token, d->body)) {
      return false;
    }
    in_function_ = was_in_function;
    d->locals = pop_locals(first_local);
    add_statement(Statement::Kind::define, token.at)->definition = d;
    return true;
  }

  bool parameter(size_t first)
  {
    const Token &token = now();
    if (token.is(Symbol::star) || token.is(Symbol::star_star) || token.is(Symbol::slash)) {
      return fail(token.at,
                  {Piece::quoted(token.text),
                   " isn't available here. A function has plain arguments, which can have defaults."});
    }
    if (token.kind != Token::Kind::name) {
      return unexpected("an argument's name");
    }
    next();
    Parameter made;
    made.name = out_.names.add(token.text);
    for (size_t i = first; i < parameters_.size(); i++) {
      if (parameters_[int(i)].name == made.name) {
        return fail(token.at, {"there are two arguments with the name ", Piece::quoted(token.text)});
      }
    }
    const Expression *type = nullptr;
    if (accept(Symbol::colon) && !expression(type)) {
      return false;
    }
    if (accept(Symbol::assign)) {
      if (!expression(made.standard)) {
        return false;
      }
    }
    else if (parameters_.size() > first && parameters_.last().standard) {
      return fail(token.at, {Piece::quoted(token.text), " needs a default, because the argument before it has one"});
    }
    parameters_.append(made);
    locals_.append(made.name);
    return true;
  }

  const util::Vector<Token> &tokens_;
  Memory &memory_;
  Syntax &out_;
  ReadFault &fault_;
  size_t i_ = 0;
  int nested_ = 0;
  bool in_function_ = false;
  int32_t popped_ = 0; /* how many pop() gave */

  util::Vector<const Expression *> items_;
  util::Vector<Operation> operations_;
  util::Vector<Keyword> keywords_;
  util::Vector<Clause> clauses_;
  util::Vector<const Statement *> statements_;
  util::Vector<Branch> branches_;
  util::Vector<Parameter> parameters_;
  util::Vector<Name> locals_;
};

} // namespace

bool parse(const util::Vector<Token> &tokens, Memory &memory, Syntax &out, ReadFault &fault)
{
  return Parser(tokens, memory, out, fault).run();
}

} // namespace ubertopo::implicit::lang
