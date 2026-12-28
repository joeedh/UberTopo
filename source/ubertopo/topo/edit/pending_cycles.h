#pragma once

/** \file
 * The faces whose radial cycles an Editor still has to sort
 * (EditorOptions::cycles_at_commit). Included by editor.h. */

#include <cstdint>
#include <span>
#include <vector>

namespace ubertopo::topo::edit_detail {

/** A list that only grows until a rollback cuts it back. The faces before
 * `settled` are done. They stay in the list, because the rollback of a nested
 * transaction can undo the sorting too, and then they are open again. */
class PendingCycles {
public:
  struct Mark {
    uint32_t size = 0, settled = 0;
  };

  std::span<const uint32_t> open() const
  {
    return {faces_.data() + settled_, faces_.size() - settled_};
  }
  bool holds(uint32_t face) const
  {
    return face < at_.size() && at_[face] > settled_;
  }
  void add(uint32_t face)
  {
    if (holds(face)) {
      return;
    }
    faces_.push_back(face);
    note(uint32_t(faces_.size()) - 1);
  }
  void settled()
  {
    settled_ = uint32_t(faces_.size());
  }
  Mark mark() const
  {
    return {uint32_t(faces_.size()), settled_};
  }
  void restore(Mark m)
  {
    if (faces_.size() == m.size && settled_ == m.settled) {
      return;
    }
    for (const uint32_t f : faces_) {
      at_[f] = 0;
    }
    faces_.resize(m.size);
    settled_ = m.settled;
    for (uint32_t i = settled_; i < m.size; i++) {
      note(i);
    }
  }

private:
  void note(uint32_t i)
  {
    if (faces_[i] >= at_.size()) {
      at_.resize(size_t(faces_[i]) + 1, 0);
    }
    at_[faces_[i]] = i + 1;
  }

  std::vector<uint32_t> faces_, at_; /* at_: by face row, its place in the list plus one */
  uint32_t settled_ = 0;
};

} // namespace ubertopo::topo::edit_detail
