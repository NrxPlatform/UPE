#include "peg_fixture.hpp"
using namespace fixture;

int main() {
  Grammar f;
  auto& g = f.g;
  auto tail = g.declare_rule("tail",{900});
  const std::string raw("\0\xff\r\n",4);
  g.define(tail,g.node(15,g.literal(raw)));
  auto start = g.literal("\xef\xbb\xbf");
  auto graph = f.freeze(g.seq({start,g.ref(tail),g.eof()}));
  CHECK(!g.validate().contains("GRAM-10"));
  auto source = whole("x\xef\xbb\xbf" + raw + "y");
  auto region = source.sub_slice({1,8});
  auto good = parse_full(region,graph,Scannerless{3},options());
  success(good);
  CHECK(good.input.snapshot() == source.snapshot() && good.grammar == graph);
  CHECK(good.tree->width() == 7 && good.tree->leaf_range(1).begin == 4);
  RedNode root(good.tree);
  CHECK(root.range().begin == 1 && root.range().end == 8);
  CHECK(root.child(1).kind() == 15 && root.child(1).range().begin == 4);
  auto short_input = parse_full(source.sub_slice({1,7}),graph,Scannerless{3},options());
  failed(short_input,Status::no_match,FailureReason::unexpected_input);
  CHECK(short_input.outcome.failure->offset == 4);
  auto long_input = parse_full(source.sub_slice({1,9}),graph,Scannerless{3},options());
  failed(long_input,Status::no_match,FailureReason::unexpected_input);
  CHECK(long_input.outcome.failure->offset == 8);
  Grammar empty;
  auto eof = empty.freeze(empty.g.eof());
  auto zero = parse_full(source.sub_slice({8,8}),eof,Scannerless{1},options());
  success(zero);
  CHECK(RedNode(zero.tree).range().begin == 8 && zero.tree->width() == 0);
  success(parse_full(whole(""),eof,Scannerless{1},options()));
  CHECK(root.child(1).range().end == 8);
}
