#include "peg_fixture.hpp"
using namespace fixture;

int main() {
  Grammar f;
  auto& g = f.g;
  auto a = g.literal("a");
  auto first = g.node(10,g.seq({a,g.literal("b")}));
  auto second = g.node(20,g.seq({a,g.literal("c")}));
  auto graph = f.freeze(g.choice({first,second}));
  for (int i=0; i<4; ++i) {
    const auto r = parse_full(whole("ac"),graph,Scannerless{1},options());
    success(r);
    CHECK(r.outcome.token_cursor == 0 && r.budget.events == 8);
    RedNode root(r.tree);
    CHECK(root.kind() == 100 && root.child_count() == 1);
    CHECK(root.child(0).kind() == 20 && root.child(0).child_count() == 2);
    CHECK(r.tree->metrics().leaves == 2);
    auto bad = parse_full(whole("ax"),graph,Scannerless{1},options());
    failed(bad,Status::no_match,FailureReason::unexpected_input);
    CHECK(bad.diagnostics.size() == 1 && bad.outcome.failure->offset == 1);
    CHECK(bad.diagnostics.front().primary.source == bad.input.snapshot());
    CHECK(bad.diagnostics.front().code == "PEG-001");
  }
  // Successful shorter choice cannot be reopened to satisfy whole-input EOF.
  Grammar p;
  auto prefix = p.g.literal("a");
  auto longer = p.g.literal("ab");
  auto order = p.freeze(p.g.choice({prefix,longer}));
  auto trailing = parse_full(whole("ab"),order,Scannerless{1},options());
  failed(trailing,Status::no_match,FailureReason::unexpected_input);
  CHECK(trailing.outcome.failure->offset == 1);
  Grammar q;
  auto x = q.g.literal("a");
  auto y = q.g.literal("ab");
  auto nested = q.freeze(q.g.seq({q.g.choice({x,y}),q.g.eof()}));
  failed(parse_full(whole("ab"),nested,Scannerless{1},options()),
         Status::no_match, FailureReason::unexpected_input);
  Grammar tie;
  auto same = tie.g.literal("a");
  auto left = tie.g.node(11,same);
  auto right = tie.g.node(12,same);
  auto priority = tie.freeze(tie.g.choice({left,right}));
  auto chosen = parse_full(whole("a"),priority,Scannerless{1},options());
  success(chosen);
  CHECK(RedNode(chosen.tree).child(0).kind() == 11);
}
