#pragma once
#include "memo_fixture.hpp"
#include "native_fixture.hpp"

namespace fixture {
inline std::shared_ptr<const FrozenGrammar> record_graph(bool tokens) {
  Grammar f;
  auto& g=f.g;
  auto atom=g.declare_rule("value",{2});
  auto a=tokens ? g.token(1) : g.literal("a");
  auto b=tokens ? g.token(2) : g.literal("b");
  auto semi=tokens ? g.token(3) : g.literal(";");
  g.define(atom,g.node(30,b));
  g.enable_memoization(atom);
  auto ref=g.ref(atom);
  const auto profile=tokens?token_recovery({3},2):byte_recovery(";",2);
  auto body=g.choice({g.seq({g.and_predicate(ref),ref}),g.recover(ref,profile)});
  return f.freeze(g.repeat(g.node(40,g.seq({a,body,semi}))));
}
inline LexedToken record_lex(const SourceSlice& source,const LexerState& state) {
  auto next=state;
  const auto at=next.byte_offset++;
  const auto byte=static_cast<unsigned char>(source.source().bytes()[at]);
  auto type=ElementClass::token;
  TokenKind kind=9;
  switch (byte) {
    case 'a': kind=1; break;
    case 'b': kind=2; break;
    case ';': kind=3; break;
    case ' ': case '\r': case '\n': case '\t': type=ElementClass::trivia; break;
    default: type=ElementClass::error; break;
  }
  // Owned and deterministic lexical state; probe/rollback must preserve it.
  if (next.modes.empty()) next.modes.push_back(0);
  ++next.modes.back(); // fixture inputs are small
  return {{source.snapshot(),{at,at+1},{5,7,kind},type},std::move(next)};
}
inline std::vector<LexicalElement> eager_tokens(const SourceSlice& source) {
  LexerState state{static_cast<std::size_t>(source.range().begin),{0},{}};
  std::vector<LexicalElement> tokens;
  while (state.byte_offset<source.range().end) {
    auto t=record_lex(source,state);
    tokens.push_back(std::move(t.element));
    state=std::move(t.next_state);
  }
  return tokens;
}
inline void validate_result(const ParseResult& result) {
  CHECK(result.budget.depth==0);
  const auto& b=result.budget;
  CHECK(b.steps<=b.limits.max_steps && b.events<=b.limits.max_events &&
        b.nodes<=b.limits.max_nodes && b.peak_depth<=b.limits.max_depth &&
        b.checkpoint_bytes<=b.limits.max_checkpoint_bytes &&
        b.failure_bytes<=b.limits.max_failure_bytes && b.tree_bytes<=b.limits.max_tree_bytes &&
        b.diagnostics<=b.limits.max_diagnostics && b.insertions<=b.limits.max_insertions &&
        b.recovery_actions<=b.limits.max_recovery_actions);
  if (!result.tree) {
    CHECK(!result.outcome.complete && result.outcome.failure);
    CHECK(result.outcome.failure->offset>=result.input.range().begin &&
          result.outcome.failure->offset<=result.input.range().end);
    CHECK(result.outcome.status==Status::no_match || result.outcome.status==Status::committed_failure ||
          result.outcome.status==Status::limit_exceeded);
    failed(result,result.outcome.status,result.outcome.failure->reason);
    return;
  }
  CHECK(result.outcome.status==Status::success || result.outcome.status==Status::recovered);
  CHECK(result.outcome.complete && !result.outcome.failure);
  CHECK(result.tree->snapshot()==result.input.snapshot());
  CHECK(result.tree->reconstruct()==result.input.bytes());
  equal_range(result.tree->root_range(),result.input.range());
  equal_range(result.consumed,result.input.range());
  auto cursor=result.input.range().begin;
  const auto metrics=result.tree->metrics();
  for (std::size_t i=0;i<metrics.leaves;++i) {
    const auto leaf=result.tree->leaf(i);
    CHECK(leaf.snapshot()==result.input.snapshot());
    CHECK(leaf.range().begin==cursor && leaf.range().end>=cursor);
    CHECK(leaf.synthetic()==(leaf.range().begin==leaf.range().end));
    cursor=leaf.range().end;
  }
  CHECK(cursor==result.input.range().end);
  std::vector<RedNode> pending{RedNode(result.tree)};
  std::size_t visited=0;
  while (!pending.empty()) {
    auto node=std::move(pending.back()); pending.pop_back();
    ++visited;
    if (node.is_leaf()) continue;
    auto children=node.children();
    auto at=node.range().begin;
    for (std::size_t i=0;i<children.size();++i) {
      const auto& child=children[i];
      CHECK(child.child_index()==i && child.parent());
      equal_range(child.parent()->range(),node.range());
      CHECK(child.range().begin==at && child.range().end<=node.range().end);
      at=child.range().end;
    }
    CHECK(at==node.range().end);
    for (auto& child:children) pending.push_back(std::move(child));
  }
  CHECK(visited==metrics.nodes+metrics.leaves);
  if (result.outcome.status==Status::success) success(result);
  else {
    CHECK(!result.diagnostics.empty());
    recovered(result,result.diagnostics.size());
  }
}
} // namespace fixture
