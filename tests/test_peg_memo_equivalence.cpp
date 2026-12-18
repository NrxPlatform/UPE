#include "memo_fixture.hpp"
using namespace fixture;
int main() {
  Grammar f;
  auto& g=f.g;
  auto atom=g.declare_rule("atom",{23});
  g.enable_memoization(atom);
  auto rule=g.ref(atom);
  g.define(atom,g.node(40,g.seq({g.literal("a"),g.optional(g.literal("b"))})));
  // The first probe captures a successful fragment at the same position;
  // the consuming reference replays it even though probe output was erased.
  auto graph=f.freeze(g.seq({g.and_predicate(rule),rule,g.literal(";")}));
  auto cached=compare(whole("!ab;!").sub_slice({1,4}),graph,Scannerless{1});
  success(cached);
  CHECK(cached.memo.hits==1 && cached.memo.misses==1 && cached.memo.stores==1);
  CHECK(RedNode(cached.tree).child(0).kind()==40 && cached.tree->leaf(0).range().begin==1);

  // Cache ordinary failure without importing a previous predicate's scope.
  Grammar x;
  auto& h=x.g;
  auto r=h.declare_rule("rule",{23});
  h.enable_memoization(r);
  h.define(r,h.seq({h.literal("a"),h.literal("b")}));
  auto ref=h.ref(r);
  auto failure=x.freeze(h.seq({h.not_predicate(ref),h.choice({h.seq({ref,h.literal("!")}),ref})}));
  auto bad=compare(whole("ax"),failure,Scannerless{1});
  failed(bad,Status::no_match,FailureReason::unexpected_input);
  CHECK(bad.memo.hits==2 && bad.memo.stores==1 && bad.outcome.failure->offset==1);

  // Tied expectations from an earlier branch and a memoized failed rule
  // must merge in original order, without leaking the negative probe's list.
  Grammar tied;
  auto& t=tied.g;
  auto tr=t.declare_rule("token_rule",{23});
  t.define(tr,t.choice({t.token(2),t.token(3)})); t.enable_memoization(tr);
  auto tref=t.ref(tr);
  auto tg=tied.freeze(t.choice({t.token(4),t.seq({t.not_predicate(tref),tref})}));
  auto ts=whole("x");
  std::vector<LexicalElement> tt{{ts.snapshot(),{0,1},{5,7,1},ElementClass::token}};
  auto tie=compare(ts,tg,TokenInput{tt});
  failed(tie,Status::no_match,FailureReason::unexpected_input);
  CHECK(tie.memo.hits==1 && tie.diagnostics[0].message=="expected token 4 or token 2 or token 3");

  // A cached miss under a caller cut must retain the terminal causal failure,
  // not the farther speculative expectation of another alternative.
  Grammar c;
  auto& j=c.g;
  auto cr=j.declare_rule("rule",{23});
  j.define(cr,j.seq({j.literal("a"),j.literal("b")})); j.enable_memoization(cr);
  auto cref=j.ref(cr);
  auto committed=c.freeze(j.choice({j.seq({j.literal("ax"),j.literal("!")}),
    j.seq({j.not_predicate(cref),j.cut(),cref}),j.literal("ax")}));
  auto cut=compare(whole("ax"),committed,Scannerless{1});
  failed(cut,Status::committed_failure,FailureReason::committed_choice);
  CHECK(cut.memo.hits==1 && cut.outcome.failure->offset==1);

  // Recovery scopes must get the same local expectations after a cached miss.
  Grammar d;
  auto& k=d.g;
  auto dr=k.declare_rule("rule",{23});
  k.define(dr,k.seq({k.literal("a"),k.literal("b")})); k.enable_memoization(dr);
  auto rr=k.ref(dr);
  auto repaired=d.freeze(k.seq({k.not_predicate(rr),k.recover(rr,byte_recovery(";",2)),k.literal(";")}));
  auto rec=compare(whole("ax;"),repaired,Scannerless{1});
  recovered(rec);
  CHECK(rec.memo.hits==1 && rec.diagnostics[0].recovery->failure_offset==1);
}
