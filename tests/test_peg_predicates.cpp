#include "peg_fixture.hpp"
using namespace fixture;

int main() {
  Grammar f;
  auto& g=f.g;
  auto a=g.literal("a");
  auto b=g.literal("b");
  auto probe=g.node(40,g.seq({a,b}));
  auto graph=f.freeze(g.seq({g.and_predicate(probe),g.not_predicate(g.literal("z")),a,b}));
  auto good=parse_full(whole("ab"),graph,Scannerless{1},options());
  success(good);
  CHECK(RedNode(good.tree).child_count()==2 && good.tree->metrics().leaves==2);
  CHECK(good.budget.events==8); // discarded node+2 leaves+finish are charged
  auto wrong=parse_full(whole("ax"),graph,Scannerless{1},options());
  failed(wrong,Status::no_match,FailureReason::unexpected_input);
  CHECK(wrong.outcome.failure->offset==0 && wrong.diagnostics.front().message=="expected positive lookahead");
  Grammar n;
  auto& bld=n.g;
  auto big=bld.seq({bld.literal("ab"),bld.literal("c")});
  auto neg=n.freeze(bld.seq({bld.not_predicate(big),bld.literal("z")}));
  auto fail=parse_full(whole("abx"),neg,Scannerless{1},options());
  failed(fail,Status::no_match,FailureReason::unexpected_input);
  CHECK(fail.outcome.failure->offset==0 && fail.diagnostics.front().message=="expected literal");
  // The expectations of an earlier alternative survive a later successful probe.
  Grammar p;
  auto& h=p.g;
  auto earlier=h.seq({h.literal("ab"),h.literal("c")});
  auto later=h.seq({h.not_predicate(h.literal("z")),h.literal("q")});
  auto preserved=p.freeze(h.choice({earlier,later}));
  auto report=parse_full(whole("abx"),preserved,Scannerless{1},options());
  failed(report,Status::no_match,FailureReason::unexpected_input);
  CHECK(report.outcome.failure->offset==2);
  Grammar nested;
  auto& t=nested.g;
  auto atom=t.node(70,t.literal("x"));
  auto double_neg=nested.freeze(t.seq({t.not_predicate(t.not_predicate(atom)),atom}));
  auto yes=parse_full(whole("x"),double_neg,Scannerless{1},options());
  success(yes);
  CHECK(RedNode(yes.tree).child_count()==1);
  auto no=parse_full(whole("y"),double_neg,Scannerless{1},options());
  failed(no,Status::no_match,FailureReason::unexpected_input);
  CHECK(no.diagnostics.front().message=="expected negative lookahead");
  // Resource outcomes cannot be inverted or swallowed in either predicate.
  for (bool positive : {false,true}) {
    Grammar lim;
    auto& l=lim.g;
    auto node=l.node(11,l.literal("x"));
    auto pred=positive ? l.and_predicate(node) : l.not_predicate(node);
    auto root=lim.freeze(l.choice({pred,l.literal("x")}));
    auto cfg=options();
    cfg.limits.max_events=1;
    failed(parse_full(whole("x"),root,Scannerless{1},cfg),
           Status::limit_exceeded,FailureReason::budget_events);
  }
}
