#include "ubertopo/implicit/lang/read.h"

#include "ubertopo/implicit/lang/context.h"
#include "ubertopo/implicit/lang/run.h"
#include "ubertopo/implicit/lang/syntax.h"
#include "ubertopo/implicit/lang/tokens.h"

namespace ubertopo::implicit {

namespace {

constexpr size_t kMostText = 40000;

using namespace lang;

bool read(std::string_view text, const ReadOptions &options, ModelText &out, ReadFault &fault)
{
  if (text.size() > kMostText) {
    return set_fault(
        fault,
        {},
        {"the text has ", int64_t(text.size()), " bytes, but at most ", int64_t(kMostText), " are possible"});
  }
  Memory memory;
  util::Vector<Token> tokens;
  Syntax syntax;
  if (!tokenize(text, memory, tokens, fault) || !parse(tokens, memory, syntax, fault)) {
    return false;
  }
  Context context(memory, options.overlap, fault);
  int32_t distance = 0;
  if (!run(context, syntax, distance)) {
    return false;
  }
  Builder &builder = context.builder;
  if (builder.is_constant(distance)) {
    return context.fail({"the result of `sdf` is ", builder.value(distance), " at all points. It has to depend on p."});
  }
  const int32_t overlap = builder.constant(options.overlap);
  const int32_t root = builder.make(Op::sub, distance, overlap);
  if (!context.built()) {
    return false;
  }
  if (!builder.finish(root, out.formula, out.lines)) {
    return context.fail({"the result of `sdf` has to depend on p"});
  }
  if (const FormulaError error = check(out.formula)) { /* the functions check their arguments, so this isn't expected */
    if (error.node >= 0) {
      context.move_to({out.lines[error.node], 1});
    }
    return context.fail({error.message});
  }
  return true;
}

} // namespace

bool read_model(std::string_view text, const ReadOptions &options, ModelText &out, ReadFault &fault)
{
  out = {};
  fault = {};
  if (read(text, options, out, fault)) {
    return true;
  }
  out = {};
  return false;
}

} // namespace ubertopo::implicit
