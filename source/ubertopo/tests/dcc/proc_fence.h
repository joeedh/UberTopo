#pragma once

/* The spike's fence (docs/plans/2026-12-23-bridge-spike.md, section 2) made in a document, node by node
 * and without reading any file: what tests/data/proc/fence.graph.txt has to say, with its ids. */

#include "proc_author.h"
#include "proc_spike_dcc.h"

namespace {

inline Recipe fence_recipe()
{
  Recipe r("fence");

  RecipeDef &width = r.def("post_width");
  width.in(1, "height", "float");
  width.out(2, "width", "float");
  width.script = "width = height * 0.1 + 0.05;";

  RecipeDef &post = r.def("post");
  post.in(1, "height", "float");
  post.out(2, "body", "body");
  post.out(3, "top", "ref.face");
  post.group(10, "post_width", {{key(1), from_in(1)}});
  post.node(11, "body.box", {{"size_x", at(10, 2)}, {"size_y", at(10, 2)}, {"size_z", from_in(1)}});
  post.node(12, "body.extrude", {{"body", at(11, "body")}, {"face", at(11, "top")}, {"distance", lit(0.1)}});
  post.result(2, at(12, "body"));
  post.result(3, at(12, "top"));

  RecipeDef &cap = r.def("cap");
  cap.in(1, "body", "body");
  cap.in(2, "top", "ref.face");
  cap.out(3, "body", "body");
  cap.node(10, "body.extrude", {{"body", from_in(1)}, {"face", from_in(2)}, {"distance", lit(0.05)}});
  cap.result(3, at(10, "body"));

  RecipeDef &capped = r.def("capped_post");
  capped.in(1, "height", "float");
  capped.out(2, "body", "body");
  capped.out(3, "top", "ref.face");
  capped.group(10, "post", {{key(1), from_in(1)}});
  capped.group(11, "cap", {{key(1), at(10, 2)}, {key(2), at(10, 3)}});
  capped.result(2, at(11, 3));
  capped.result(3, at(10, 3));

  RecipeDef &follow = r.def("follow");
  follow.in(1, "points", "points");
  follow.out(2, "points", "points");
  follow.node(10, "feedback.read.points", {{"initial", from_in(1)}});
  follow.node(11, "points.follow", {{"last", at(10, "value")}, {"target", from_in(1)}});
  follow.node(12, "feedback.write.points", {{"pair", at(10, "pair")}, {"value", at(11, "points")}});
  follow.result(2, at(11, "points"));

  RecipeDef &root = r.def("fence");
  root.in(1, "height", "float", lit(1.2));
  root.in(2, "spacing", "float", lit(2.5));
  root.out(3, "body", "body");
  root.node(10, "doc.curve");
  root.node(11, "curve.stations", {{"path", at(10, "path")}, {"spacing", from_in(2)}});
  const double offsets[3] = {2, 0, -2};
  for (int row = 0; row < 3; row++) {
    root.node(12 + row, "points.offset", {{"points", at(11, "points")}, {"distance", lit(offsets[row])}});
  }
  root.group(21, "follow", {{key(1), at(12, "points")}});
  root.group(22, "follow", {{key(1), at(13, "points")}});
  root.group(31, "capped_post", {{key(1), from_in(1)}});
  root.group(32, "capped_post", {{key(1), from_in(1)}});
  root.group(33, "post", {{key(1), lit(0.8)}});
  root.group(34, "cap", {{key(1), at(33, 2)}, {key(2), at(33, 3)}});
  root.node(35, "body.extrude", {{"body", at(34, 3)}, {"face", at(33, 3)}, {"distance", lit(0.2)}});
  root.node(41, "body.place", {{"body", at(31, 2)}, {"points", at(21, 2)}});
  root.node(42, "body.place", {{"body", at(32, 2)}, {"points", at(22, 2)}});
  root.node(43, "body.place", {{"body", at(35, "body")}, {"points", at(14, "points")}});
  root.node(51, "body.merge", {{"a", at(41, "body")}, {"b", at(42, "body")}});
  root.node(52, "body.merge", {{"a", at(51, "body")}, {"b", at(43, "body")}});
  root.result(3, at(52, "body"));
  return r;
}

/* The fence and its path in a document. */
struct FenceDoc : SpikeDoc {
  Recipe recipe = fence_recipe();
  Author author{*this, recipe};
  Graph root;
  cd::BlockId path;

  explicit FenceDoc(uint64_t seed = 0) : FenceDoc(Table{spike_ops_table()}, seed) {}
  explicit FenceDoc(Table table, uint64_t seed = 0) : SpikeDoc(std::move(table)), root(author.build(seed))
  {
    path = add_path("path", fence_path());
    UT_CHECK(ok(root.def->setParam(cd::NodeId{10}, "block", path_pointer(path))));
  }
  /* The edits of the path before frame 1, 2 or 3. */
  void before_frame(int frame)
  {
    if (frame == 2) {
      UT_CHECK(move_point(path, 3, {24, 5, 0}));
    }
    if (frame == 3) {
      UT_CHECK(move_point(path, 2, {12, 2, 0.5}) && move_point(path, 3, {24, 6, 0}));
    }
  }
};

} // namespace
