/* The method registry (methods.h). */

#include "ubertopo/uv/param/methods.h"

#include "ubertopo/uv/param/baseline.h"
#include "ubertopo/uv/param/lscm.h"
#include "ubertopo/uv/param/tutte.h"
#include "ubertopo/uv/param/abf.h"
#include "ubertopo/uv/param/arap.h"
#include "ubertopo/uv/param/tutte_sd.h"

namespace ubertopo::uv {

namespace {
const LscmMethod kLscm;
const TutteMethod kTutte(TutteWeights::MeanValue);
const TutteMethod kTutteUniform(TutteWeights::Uniform);
const AbfMethod kAbf;

const ArapMethod kArap;
const TutteSdMethod kTutteSd;
const Method *const kParam[] = {&kLscm, &kTutte, &kTutteUniform, &kAbf, &kArap, &kTutteSd};
} // namespace

std::span<const Method *const> param_methods()
{
  return kParam;
}

const Method *find_method(std::string_view name)
{
  if (const Method *m = find_baseline(name)) {
    return m;
  }
  for (const Method *m : kParam) {
    if (name == m->name()) {
      return m;
    }
  }
  return nullptr;
}

} // namespace ubertopo::uv
