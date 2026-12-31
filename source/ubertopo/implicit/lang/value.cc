#include "ubertopo/implicit/lang/value.h"

#include <algorithm>

#include "ubertopo/implicit/lang/functions.h"
#include "ubertopo/implicit/lang/syntax.h"

namespace ubertopo::implicit::lang {

void append(Memory &memory, List &list, const Value &value)
{
  if (list.count == list.capacity) {
    list.capacity = std::max(4, 2 * list.capacity);
    Value *items = memory.array<Value>(size_t(list.capacity));
    std::copy_n(list.items, list.count, items);
    list.items = items;
  }
  list.items[list.count++] = value;
}

util::string describe(const Value &value)
{
  util::string out;
  const auto say = [&](std::initializer_list<Piece> pieces) {
    for (const Piece &piece : pieces) {
      piece.append_to(out);
    }
  };
  const auto elements = [&](const char *what) {
    say({what, " with ", value.list->count, value.list->count == 1 ? " element" : " elements"});
  };
  switch (value.kind) {
    case Value::Kind::unset:
      say({"nothing"});
      break;
    case Value::Kind::none:
      say({"`None`"});
      break;
    case Value::Kind::truth:
      say({value.truth ? "`True`" : "`False`"});
      break;
    case Value::Kind::whole:
      say({"the number ", value.whole});
      break;
    case Value::Kind::number:
      say({"the number ", value.number});
      break;
    case Value::Kind::text:
      say({"the text ", Piece::quoted(value.text())});
      break;
    case Value::Kind::function:
      say({"the function ", Piece::quoted(value.function->definition->name_text)});
      break;
    case Value::Kind::library:
      say({"the function ", Piece::quoted(std::string_view(full_name(*value.library)))});
      break;
    case Value::Kind::list:
      elements("a list");
      break;
    case Value::Kind::tuple:
      elements("a tuple");
      break;
    case Value::Kind::range:
      elements("a range");
      break;
    case Value::Kind::rows:
      say({"values for each point, stacked with `axis=0`"});
      break;
    case Value::Kind::array:
      if (value.array->dimensions == 1) {
        say({"an array of shape (", value.array->size[0], ",)"});
      }
      else {
        say({"an array of shape (", value.array->size[0], ", ", value.array->size[1], ")"});
      }
      break;
    case Value::Kind::points:
      if (value.points->condition) {
        say({value.points->columns ? "conditions for each point" : "a condition for each point"});
      }
      else if (value.points->columns == 0) {
        say({"one number for each point"});
      }
      else {
        say({"an array of shape (n, ", value.points->columns, ")"});
      }
      break;
  }
  return out;
}

} // namespace ubertopo::implicit::lang
