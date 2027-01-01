#pragma once

/* What a type outside proc/ has to give, so that its values can flow between nodes: a hash, the ids
 * inside, a copy with other ids, and a form to save. proc/ knows nothing else about a body or a
 * `Ref` (docs/plans/2026-12-23-bridge-spike.md, section 3.1). */

#include "ubertopo/proc/text/text.h"

#include "litestl/util/alloc.h"
#include "litestl/util/map.h"

#include <span>

namespace ubertopo::proc {

using litestl::hash::Hasher128;

class OpTable;

/** The content of a value that ops make, such as a body. Code must never modify the content after an op returns the
 * content, because the cache, the state and other nodes share the same object. Make one with make_object(). */
class Object {
public:
  Object() = default;
  Object(const Object &) {} /* a copy has its own users */
  Object &operator=(const Object &)
  {
    return *this;
  }
  virtual ~Object() = default;

private:
  template <typename T> friend class Shared;
  mutable int users_ = 0;
};

/** Holds an Object, which goes when the last holder does. For one thread. */
template <typename T> class Shared {
public:
  Shared() = default;
  /** Takes over @p p, which alloc::New made. */
  explicit Shared(T *p) : p_(p)
  {
    add();
  }
  Shared(const Shared &b) : p_(b.p_)
  {
    add();
  }
  Shared(Shared &&b) noexcept : p_(b.p_)
  {
    b.p_ = nullptr;
  }
  Shared &operator=(Shared b) noexcept
  {
    std::swap(p_, b.p_);
    return *this;
  }
  ~Shared()
  {
    if (p_ && --p_->users_ == 0) {
      litestl::alloc::Delete(const_cast<std::remove_const_t<T> *>(p_));
    }
  }

  T *get() const
  {
    return p_;
  }
  T &operator*() const
  {
    return *p_;
  }
  T *operator->() const
  {
    return p_;
  }
  explicit operator bool() const
  {
    return p_ != nullptr;
  }

private:
  void add()
  {
    if (p_) {
      p_->users_++;
    }
  }
  T *p_ = nullptr;
};

using ObjectPtr = Shared<const Object>;

/** @p T is derived from Object, as its first base. */
template <typename T> ObjectPtr make_object(T content)
{
  return ObjectPtr(litestl::alloc::New<T>("proc object", std::move(content)));
}

/** Takes the ids inside a value. Their order doesn't matter, and a type gives them in either way or in both: one by one,
 * or as lists that it keeps in order, which saves the evaluator from copying and sorting them. */
struct IdList {
  /** Different ids that go up, as operator< compares them. The value has to keep them as long as it lives. */
  struct Ready {
    std::span<const PersistentId> sorted;
    /** The same ids in the order in which an op made them, if the value has that too. */
    std::span<const PersistentId> as_made;
  };
  Vector<PersistentId> elements;
  Vector<PersistentId> mentions;
  Vector<Ready, 1> ready_elements;
  Vector<std::span<const PersistentId>, 2> ready_mentions;

  /** An id that the value gives to one of its elements. No two elements may have the same. */
  void element(PersistentId id)
  {
    elements.append(id);
  }
  /** An id that names an element, here or in another value. The null id names nothing. */
  void mention(PersistentId id)
  {
    if (!(id == ident::kNoId)) {
      mentions.append(id);
    }
  }
};

/** The new ids of a rename. */
class IdMap {
public:
  /** Makes room for @p count ids. */
  void reserve(size_t count)
  {
    map_.reserve(count);
  }
  void set(PersistentId from, PersistentId to)
  {
    map_.add_overwrite(from, to);
  }
  /** Returns the current id for @p id (unchanged if the id is kept). */
  PersistentId operator()(PersistentId id) const
  {
    const PersistentId *to = map_.lookup_ptr(id);
    return to ? *to : id;
  }
  size_t size() const
  {
    return map_.size();
  }

private:
  litestl::util::Map<PersistentId, PersistentId> map_;
};

/** What a saved value is read with. */
struct ReadContext {
  /** Has the types of what the value holds. */
  const OpTable &table;
  /** Limits::max_depth: no id in the value comes from a deeper group. */
  int max_depth = 0;
};

/** An object that a value holds and that other values can hold too, such as a column of a table. */
struct Part {
  const Object *object = nullptr;
  /** An estimate for this object alone, without its own parts. The caller invokes the function only while the estimate
   * is still unknown. */
  int64_t (*bytes)(const Object &object) = nullptr;
};

/** For a type of kind Opaque or Ref; a list type gets its own from proc/. The functions get objects that the type's ops made. */
struct TypeFns {
  /** Everything in the value, its ids included. Equal hashes have to mean equal values. */
  void (*hash)(const Object &v, Hasher128 &h) = nullptr;
  /** Every id in it that an op gave it or that it names. An id that follows from others, such as an
   * edge's from its vertices, isn't listed: rename() derives it again. */
  void (*ids)(const Object &v, IdList &out) = nullptr;
  /** A copy with every listed id replaced by map(id). Null, with a reason, if that can't be done. */
  ObjectPtr (*rename)(const Object &v, const IdMap &map, string &why) = nullptr;
  /** A form to save, as any bytes. Reading them gives an equal value, and writing that value gives
   * the same bytes. */
  void (*write)(const Object &v, string &out) = nullptr;
  /** Null, with a reason, if the bytes are wrong. They may come from anywhere. */
  ObjectPtr (*read)(const ReadContext &from, std::string_view bytes, string &why) = nullptr;
  /** An estimate of the memory it takes, the object itself included (proc/value/bytes.h), but without what parts()
   * lists. It should be within a quarter of the truth, and quick: it is called once for each value that an op or a
   * rename gives. */
  int64_t (*bytes)(const Object &v) = nullptr;
  /** Optional: adds the parts of the value to @p out, those inside other parts too. Each part counts once, however
   * many values hold it. Has to be quick: every run calls it for each of its values, and the cache calls it when it
   * takes a value and when it gives one up. Both times it has to list the same parts. */
  void (*parts)(const Object &v, Vector<Part> &out) = nullptr;

  /** Without parts(), a value has none. */
  bool complete() const
  {
    return hash && ids && rename && write && read && bytes;
  }
  bool empty() const
  {
    return !hash && !ids && !rename && !write && !read && !bytes && !parts;
  }
};

} // namespace ubertopo::proc
