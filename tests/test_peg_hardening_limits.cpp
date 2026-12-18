#include "memo_fixture.hpp"
#include "native_fixture.hpp"
#include <limits>
using namespace fixture;
static NativeResult push(NativeParseContext& c) {
  c.push_context(1);
  c.push_mode(2);
  try { c.push_indent(3); } catch (...) { return match(); }
  CHECK(c.consume_token(1));
  return match();
}
static NativeResult long_failure(NativeParseContext&) { return mismatch(std::string(4096,'x')); }
static LexedToken lex(const SourceSlice& source,const LexerState& state) {
  auto next=state;
  ++next.byte_offset;
  return {{source.snapshot(),{state.byte_offset,next.byte_offset},{5,7,1},ElementClass::token},std::move(next)};
}
static LexedToken grows(const SourceSlice& source,const LexerState& state) {
  auto t=lex(source,state);
  t.next_state.modes.resize(10);
  return t;
}
int main() {
  Grammar f;
  auto& g=f.g;
  auto atom=g.declare_rule("atom",{23});
  g.define(atom,g.node(40,g.seq({g.literal("a"),g.optional(g.literal("b"))})));
  g.enable_memoization(atom);
  auto ref=g.ref(atom);
  auto graph=f.freeze(g.seq({g.and_predicate(ref),g.choice({ref,g.literal("a")})}));
  auto source=whole("!a!").sub_slice({1,2});
  auto base=compare(source,graph,Scannerless{1});
  success(base);
  CHECK(base.memo.hits==1 && base.budget.nodes>base.tree->metrics().nodes+base.tree->metrics().leaves);
  // Zero and exact input caps use the selected slice, not the backing snapshot.
  auto cfg=memo_options(); cfg.limits.max_input_bytes=0;
  auto r=compare(source,graph,Scannerless{1},cfg);
  failed(r,Status::limit_exceeded,FailureReason::budget_input);
  CHECK(r.budget.steps==0 && r.outcome.failure->offset==1);
  cfg.limits.max_input_bytes=1; success(compare(source,graph,Scannerless{1},cfg));
  // Test both sides of every allocation-like logical budget. Check memo
  // replay under a *different* outer choice depth, including bypass.
  for (std::uint64_t cap=0;cap<=base.budget.nodes;++cap) {
    cfg=memo_options(); cfg.limits.max_nodes=cap;
    r=compare(source,graph,Scannerless{1},cfg);
    if (cap<base.budget.nodes) failed(r,Status::limit_exceeded,FailureReason::budget_nodes);
    else success(r);
  }
  for (auto cap : {std::uint64_t{0},base.budget.tree_bytes/2,base.budget.tree_bytes-1,base.budget.tree_bytes}) {
    cfg=memo_options(); cfg.limits.max_tree_bytes=cap;
    r=compare(source,graph,Scannerless{1},cfg);
    if (cap<base.budget.tree_bytes) failed(r,Status::limit_exceeded,FailureReason::budget_tree_bytes);
    else success(r);
  }
  for (auto cap : {std::uint64_t{0},base.budget.checkpoint_bytes/2,
                   base.budget.checkpoint_bytes-1,base.budget.checkpoint_bytes}) {
    cfg=memo_options(); cfg.limits.max_checkpoint_bytes=cap;
    r=compare(source,graph,Scannerless{1},cfg);
    if (cap<base.budget.checkpoint_bytes) failed(r,Status::limit_exceeded,FailureReason::budget_checkpoints);
    else success(r);
  }
  for (auto cap : {std::uint64_t{0},base.budget.failure_bytes/2,
                   base.budget.failure_bytes-1,base.budget.failure_bytes}) {
    cfg=memo_options(); cfg.limits.max_failure_bytes=cap;
    r=compare(source,graph,Scannerless{1},cfg);
    if (cap<base.budget.failure_bytes) failed(r,Status::limit_exceeded,FailureReason::budget_failure_bytes);
    else success(r);
  }
  // Native failures must not evade caps or fall back to ordered alternatives.
  Grammar n;
  n.g.register_native(descriptor(),long_failure);
  auto ng=n.freeze(n.g.choice({n.g.native({1}),n.g.literal("a")}));
  cfg=options(); cfg.limits.max_failure_bytes=1000;
  failed(parse_full(source,ng,Scannerless{1},cfg),Status::limit_exceeded,FailureReason::budget_failure_bytes);
  Grammar t;
  t.g.register_native(stateful(1,"push",NativeInputMode::tokens),push);
  auto tg=t.freeze(t.g.choice({t.g.native({1}),t.g.token(1)}));
  cfg=options(); cfg.limits.max_context_entries=2;
  failed(parse_full(source,tg,ContextualInput{lex,{},{}},cfg),Status::limit_exceeded,FailureReason::budget_context);
  cfg.limits.max_context_entries=3;
  success(parse_full(source,tg,ContextualInput{lex,{},{}},cfg));
  failed(parse_full(source,tg,ContextualInput{grows,{},{}},cfg),Status::limit_exceeded,FailureReason::budget_context);
  failed(parse_full(source,tg,ContextualInput{lex,{1,2},{3,4}},cfg),Status::limit_exceeded,FailureReason::budget_context);

  // Very wide ordered choice and a long literal: failed work is charged,
  // and a long successful literal is not an uncharged memcmp.
  Grammar wide;
  std::vector<ExprId> alternatives;
  auto miss=wide.g.literal("b");
  for (std::size_t i=0;i<10'000;++i) alternatives.push_back(miss);
  alternatives.push_back(wide.g.literal("a"));
  auto wg=wide.freeze(wide.g.choice(std::move(alternatives)));
  cfg=options(); cfg.limits.max_steps=100;
  failed(parse_full(source,wg,Scannerless{1},cfg),Status::limit_exceeded,FailureReason::budget_steps);
  cfg=options(); success(parse_full(source,wg,Scannerless{1},cfg));
  Grammar long_token;
  auto text=std::string(100'000,'x');
  auto lg=long_token.freeze(long_token.g.literal(text));
  cfg=options(); cfg.limits.max_steps=1000;
  failed(parse_full(whole(text),lg,Scannerless{1},cfg),Status::limit_exceeded,FailureReason::budget_steps);
  cfg=options(); success(parse_full(whole(text),lg,Scannerless{1},cfg));

  // Direct overflow-adjacent budget API: no wrapping and no partial replay.
  BudgetState b;
  const auto max=std::numeric_limits<std::uint64_t>::max();
  b.limits.max_steps=b.limits.max_nodes=b.limits.max_checkpoint_bytes=b.limits.max_failure_bytes=max;
  b.steps=b.nodes=b.checkpoint_bytes=b.failure_bytes=max-1;
  CHECK(!b.replay(1,0,0,1,2,1,1));
  CHECK(b.steps==max-1 && b.nodes==max-1 && b.checkpoint_bytes==max-1);
  CHECK(b.replay(1,0,0,1,1,1,1));
  CHECK(!b.charge_step() && !b.charge_node() && !b.charge_checkpoint(1) && !b.charge_failure(1));
  CHECK(b.steps==max && b.checkpoint_count==1);
}
