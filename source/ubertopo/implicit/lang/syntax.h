#pragma once

/** \file
 * The syntax tree. Its nodes belong to the program's memory and don't change after parsing. */

#include <cstdint>
#include <string_view>

#include "litestl/util/vector.h"
#include "ubertopo/implicit/lang/memory.h"
#include "ubertopo/implicit/lang/message.h"
#include "ubertopo/implicit/lang/tokens.h"
#include "ubertopo/implicit/lang/value.h"

namespace ubertopo::implicit::lang {

/** Of expressions and blocks inside each other, in the text. */
inline constexpr int kMostNestedText = 100;

using Name = int32_t;

/** The names in a program, by numbers in order of appearance. */
class Names {
public:
  /** The name's number, which it gets if it has none. */
  Name add(std::string_view text);
  /** -1 if the program doesn't use the name. */
  Name find(std::string_view text) const;
  std::string_view text(Name name) const
  {
    return texts_[name];
  }
  int32_t count() const
  {
    return int32_t(texts_.size());
  }

private:
  void grow();
  size_t bucket(std::string_view text) const;

  util::Vector<std::string_view> texts_;
  util::Vector<int32_t> buckets_; /* a name's number + 1, or 0 */
};

/** The names that a function, a comprehension or the program itself gives values to, in order of their numbers. */
struct Locals {
  const Name *names = nullptr;
  int32_t count = 0;

  /** -1 if it isn't one of them. */
  int32_t find(Name name) const
  {
    int32_t first = 0, end = count;
    while (first < end) {
      const int32_t middle = first + (end - first) / 2;
      if (names[middle] < name) {
        first = middle + 1;
      }
      else {
        end = middle;
      }
    }
    return first < count && names[first] == name ? first : -1;
  }
};

struct Expression;

/** An operator between two operands, or `is` and `is not`. */
struct Operation {
  Symbol symbol = Symbol::none;
  bool is_none = false, is_not_none = false;
  Position at;
};

struct Keyword {
  Name name = 0;
  Position at;
  const Expression *value = nullptr;
};

/** `for target in over if condition if condition` */
struct Clause {
  const Expression *target = nullptr, *over = nullptr;
  const Expression *const *conditions = nullptr;
  int32_t condition_count = 0;
};

struct Expression {
  enum class Kind : uint8_t {
    constant,
    name,
    attribute,     /* items[0].name */
    tuple,
    list,
    comprehension, /* items[0] for each pass of the clauses */
    calculation,   /* items with operations of the same precedence between them, from left to right */
    comparison,    /* the same with comparisons */
    all,           /* and */
    any,           /* or */
    negation,      /* not */
    sign,          /* symbol: + - ~ */
    choice,        /* items[1] if items[0] else items[2] */
    subscript,     /* items[0][items[1], ...] */
    slice,         /* items[0]:items[1]:items[2], each may be null */
    call,          /* items[0](items[1], ..., keywords) */
    star,          /* *items[0], as an argument */
  };
  Kind kind = Kind::constant;
  Symbol symbol = Symbol::none;
  int16_t depth = 0; /* levels of parts inside parts; a constant or a name has none */
  Position at;
  Name name = -1;
  int32_t item_count = 0, keyword_count = 0, clause_count = 0;
  Value value;
  const Expression *const *items = nullptr;
  const Operation *operations = nullptr; /* one less than the items */
  const Keyword *keywords = nullptr;
  const Clause *clauses = nullptr;
  Locals locals; /* of a comprehension */
};

struct Statement;

struct Block {
  const Statement *const *statements = nullptr;
  int32_t count = 0;
};

struct Parameter {
  Name name = 0;
  const Expression *standard = nullptr; /* the default, or null */
};

struct Definition {
  Name name = 0;
  std::string_view name_text;
  Position at;
  const Parameter *parameters = nullptr;
  int32_t parameter_count = 0;
  Block body;
  Locals locals;
};

struct Branch {
  const Expression *condition = nullptr; /* null: else */
  Block block;
};

struct Statement {
  enum class Kind : uint8_t { expression, define, give_back, assign, change, branch, loop, nothing };
  Kind kind = Kind::nothing;
  Symbol symbol = Symbol::none; /* of `+=` and the like */
  Position at;
  const Expression *value = nullptr; /* also what a loop goes over; null for `return` alone */
  const Expression *const *targets = nullptr;
  int32_t target_count = 0;
  const Branch *branches = nullptr;
  int32_t branch_count = 0;
  Block block; /* of a loop */
  const Definition *definition = nullptr;
};

struct Syntax {
  Names names;
  Block block;
  Locals locals;
};

/** False if there is a fault. */
bool parse(const util::Vector<Token> &tokens, Memory &memory, Syntax &out, ReadFault &fault);

/** The names around a call, or of the whole program. */
struct Scope {
  const Locals *locals = nullptr;
  Value *values = nullptr;
  Scope *outer = nullptr;
};

/** A function that the program defines. */
struct Function {
  const Definition *definition = nullptr;
  Scope *scope = nullptr;           /* where it was defined */
  const Value *standards = nullptr; /* the defaults of all parameters, unset where there is none */
};

} // namespace ubertopo::implicit::lang
