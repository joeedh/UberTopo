#include "ubertopo/implicit/lang/functions.h"

#include "ubertopo/implicit/lang/hints.h"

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

bool is_list(const Value &value)
{
  return value.has_list() || value.is(Value::Kind::array);
}

} // namespace

util::string full_name(const LibraryFunction &function)
{
  util::string name;
  for (const LibraryFunction &f : np_functions()) {
    if (&f == &function) {
      Piece(f.name == "norm" ? "np.linalg." : "np.").append_to(name);
    }
  }
  Piece(function.name).append_to(name);
  return name;
}

bool call_library(Context &context, const LibraryFunction &function, util::span<const Value> values,
                  util::span<const NamedValue> named, Value &out)
{
  const auto fail = [&](std::initializer_list<Piece> pieces, std::string_view hint) {
    const util::string name = full_name(function);
    util::string text;
    for (const Piece &piece : pieces) {
      piece.append_to(text);
    }
    return context.fail({Piece::quoted(name), std::string_view(text), hint.empty() ? "" : ". ", hint});
  };
  if (function.parameters == "*") {
    if (!named.empty()) {
      return fail({" has no argument ", Piece::quoted(named[0].name)}, hint_for_argument(function.name, named[0].name));
    }
    return function.call(context, {values.data(), int32_t(values.size())}, out);
  }
  const Parameters parameters(function.parameters);
  if (values.size() > size_t(parameters.count)) {
    const util::string list = parameters.list();
    return fail({" got ", int64_t(values.size()), " arguments, but has at most ", parameters.count, ": ",
                 std::string_view(list)},
                hint_for_argument(function.name, ""));
  }
  Value ordered[kMostParameters];
  for (size_t i = 0; i < values.size(); i++) {
    ordered[i] = values[i];
  }
  for (const NamedValue &one : named) {
    const int i = parameters.find(one.name);
    if (i < 0) {
      const util::string list = parameters.list();
      return fail({" has no argument ", Piece::quoted(one.name), ". It has: ", std::string_view(list)},
                  hint_for_argument(function.name, one.name));
    }
    if (!ordered[i].is(Value::Kind::unset)) {
      return fail({" got ", Piece::quoted(one.name), " twice"}, "");
    }
    ordered[i] = one.value;
  }
  for (int i = 0; i < parameters.count; i++) {
    if (ordered[i].is(Value::Kind::unset) && !parameters.optional[i]) {
      const util::string list = parameters.list();
      const bool sizes = (function.name == "box" || function.name == "ellipsoid") && is_list(ordered[1]);
      return fail({" needs ", Piece::quoted(parameters.name[i]), ". Its arguments are: ", std::string_view(list)},
                  sizes ? "Write the sizes one by one, not as a list." : "");
    }
  }
  return function.call(context, {ordered, parameters.count}, out);
}

} // namespace ubertopo::implicit::lang
