#pragma once

/* What the saved forms of shapes and bodies have in common, for their tests. */

#include "shape_build.h"

namespace ubertopo::test {

/** One type's functions, called without a graph. */
struct SavedForm {
  const OpTable &table;
  const TypeFns &fns;

  explicit SavedForm(const char *type, const OpTable &t = build_table()) : table(t), fns(t.type(t.find_type(type))->fns)
  {
  }

  Hash128 hash(const Object &v) const
  {
    Hasher128 h(ident::tag::TestOnly);
    fns.hash(v, h);
    return h.finish();
  }
  std::string bytes(const Object &v) const
  {
    string out;
    fns.write(v, out);
    return std::string(out.c_str(), out.size());
  }
  ObjectPtr read(std::string_view bytes, string &why) const
  {
    return fns.read(ReadContext{table, Limits().max_depth}, bytes, why);
  }
  /** Whether @p v is refused when it is read, with @p part in the reason. */
  bool refuses(const Object &v, const char *part) const
  {
    string why;
    const bool good = !read(bytes(v), why) && std::string(why.c_str()).find(part) != std::string::npos;
    if (!good) {
      fprintf(stderr, "  got: %s\n  wanted: %s\n", why.c_str(), part);
    }
    return good;
  }

  /** It reads back as an equal value. No beginning of it can be read, and a changed byte is refused or gives another
   * value that is written in the same way. Only every step-th byte is tried. Returns how many changed ones it read. */
  int check(const Object &v, size_t step) const
  {
    string why;
    const std::string all = bytes(v);
    const ObjectPtr again = read(all, why);
    UT_CHECK(again && hash(*again) == hash(v) && bytes(*again) == all);
    for (size_t size = 0; size < all.size(); size += step) {
      why = "";
      UT_CHECK(!read(std::string_view(all).substr(0, size), why) && why.size() > 0);
    }
    UT_CHECK(!read(all + '\0', why));
    int count = 0;
    for (size_t at = 0; at < all.size(); at += step) {
      for (const int flip : {1, 128}) {
        std::string other = all;
        other[at] = char(other[at] ^ flip);
        if (const ObjectPtr changed = read(other, why)) {
          UT_CHECK(bytes(*changed) == other && !(hash(*changed) == hash(v)));
          count++;
        }
      }
    }
    return count;
  }

  /** Every id gets another one and then its own again, as in a value that leaves a group and enters it. */
  void check_rename(const Object &v) const
  {
    const IdList ids = listed_ids(fns, v);
    IdMap out, back;
    int number = 0;
    for (const PersistentId &id : ids.elements) {
      /* the new ones sort in another order */
      const PersistentId other = ident::derive(ident::tag::TestOnly, "other", number++);
      out.set(id, other);
      back.set(other, id);
    }
    for (const PersistentId &id : ids.mentions) {
      const PersistentId other = ident::derive(ident::tag::TestOnly, "mention", id);
      if (out(id) == id) {
        out.set(id, other);
        back.set(other, id);
      }
    }
    string why;
    const ObjectPtr renamed = fns.rename(v, out, why);
    UT_CHECK(renamed && !(hash(*renamed) == hash(v)));
    if (!renamed) {
      return;
    }
    const IdList now = listed_ids(fns, *renamed);
    UT_CHECK(now.elements.size() == ids.elements.size() && now.mentions.size() == ids.mentions.size());
    for (const PersistentId &id : now.elements) {
      UT_CHECK(!(back(id) == id));
    }
    const ObjectPtr again = fns.rename(*renamed, back, why);
    UT_CHECK(again && hash(*again) == hash(v) && bytes(*again) == bytes(v));
  }
};

} // namespace ubertopo::test
