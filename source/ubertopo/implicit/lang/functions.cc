#include "ubertopo/implicit/lang/functions.h"

namespace ubertopo::implicit::lang {

namespace {

struct Parameters {
  std::string_view name[kMostParameters];
  bool optional[kMostParameters] = {};
  int count = 0;

  explicit Parameters(std::string_view text)
  {
    while (!text.empty()) {
      const size_t end = text.find(' ');
      std::string_view one = text.substr(0, end);
      text = end == std::string_view::npos ? std::string_view() : text.substr(end + 1);
      optional[count] = one.ends_with('?');
      if (optional[count]) {
        one.remove_suffix(1);
      }
      name[count++] = one;
    }
  }
  int find(std::string_view wanted) const
  {
    for (int i = 0; i < count; i++) {
      if (name[i] == wanted) {
        return i;
      }
    }
    return -1;
  }
  /** "p, r" */
  util::string list() const
  {
    util::string out;
    for (int i = 0; i < count; i++) {
      Piece(i ? ", " : "").append_to(out);
      Piece(name[i]).append_to(out);
    }
    return out;
  }
};

} // namespace

bool call_library(Context &context, const LibraryFunction &function, util::span<const Value> values,
                  util::span<const NamedValue> named, Value &out)
{
  const Piece name = Piece::quoted(function.name);
  if (function.parameters == "*") {
    if (!named.empty()) {
      return context.fail({name, " has no argument ", Piece::quoted(named[0].name)});
    }
    return function.call(context, {values.data(), int32_t(values.size())}, out);
  }
  const Parameters parameters(function.parameters);
  if (values.size() > size_t(parameters.count)) {
    const util::string list = parameters.list();
    return context.fail({name, " got ", int64_t(values.size()), " arguments, but has at most ", parameters.count, ": ",
                         std::string_view(list)});
  }
  Value ordered[kMostParameters];
  for (size_t i = 0; i < values.size(); i++) {
    ordered[i] = values[i];
  }
  for (const NamedValue &one : named) {
    const int i = parameters.find(one.name);
    if (i < 0) {
      const util::string list = parameters.list();
      return context.fail({name, " has no argument ", Piece::quoted(one.name), ". It has: ", std::string_view(list)});
    }
    if (!ordered[i].is(Value::Kind::unset)) {
      return context.fail({name, " got ", Piece::quoted(one.name), " twice"});
    }
    ordered[i] = one.value;
  }
  for (int i = 0; i < parameters.count; i++) {
    if (ordered[i].is(Value::Kind::unset) && !parameters.optional[i]) {
      const util::string list = parameters.list();
      return context.fail({name, " needs ", Piece::quoted(parameters.name[i]), ". Its arguments are: ",
                           std::string_view(list)});
    }
  }
  return function.call(context, {ordered, parameters.count}, out);
}

} // namespace ubertopo::implicit::lang
