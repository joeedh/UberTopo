#pragma once

/* One complex made of sheets and boxes (support/crossing_sheets.h) as a block, and commands run on it by their ids: for
 * the tests of the commands on faces that cross. */

#include "dcc_rig.h"

#include "../support/crossing_sheets.h"

#include "ubertopo/dcc/complex_views.h"

#include <string>
#include <utility>
#include <vector>

namespace {

using ident::PersistentId;
using test::I3;

[[maybe_unused]] cd::PropValue keys_of(const std::vector<PersistentId> &ids)
{
  litestl::util::Vector<cd::PropValue> items;
  for (const PersistentId &id : ids) {
    items.append(cd::PropValue::ofString(dcc::id_key(id)));
  }
  return cd::PropValue::ofList(std::move(items));
}

struct World {
  Rig r;
  cd::BlockHandle h;

  explicit World(Complex<C> k)
  {
    cd::Result<cd::BlockHandle> b = dcc::create_complex_block<C>(r.lib, "K", std::move(k));
    UT_CHECK(b.ok());
    h = *b;
    r.lib.setFlag(h, cd::BlockFlags::Root, true);
  }
  const Complex<C> &k()
  {
    return r.data(h).complex();
  }
  cd::PropertyBag inputs(const char *id, const std::vector<PersistentId> &keys = {})
  {
    cd::PropertyBag in = r.rt.ext<cd::CommandRegistry>().find(id)->newInputs();
    UT_CHECK(in.set("block", block_ptr(r.lib, h)).ok());
    if (!keys.empty()) {
      UT_CHECK(in.set("keys", keys_of(keys)).ok());
    }
    return in;
  }
  cd::Result<cd::PropertyBag> run(const char *id, cd::PropertyBag in)
  {
    return r.ex.run(r.ctx, *r.rt.ext<cd::CommandRegistry>().find(id), std::move(in));
  }
};

} // namespace
