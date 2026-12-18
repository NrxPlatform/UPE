#include "recovery_fixture.hpp"
using namespace fixture;
int main() {
  // A repair followed by an ordinary mismatch must disappear if choice falls back.
  Grammar f;
  auto& g=f.g;
  auto repaired=g.recover(g.literal("z"),byte_recovery(";",2));
  auto graph=f.freeze(g.choice({g.seq({repaired,g.literal("!")}),g.literal("x;")}));
  auto clean=parse_full(whole("x;"),graph,Scannerless{1},options());
  success(clean);
  CHECK(RedNode(clean.tree).child_count()==1 && clean.budget.diagnostics==1 && clean.budget.insertions==1);

  // A cut in the operand targeting the caller choice remains committed after repair.
  Grammar cut;
  auto& c=cut.g;
  auto caught=c.recover(c.seq({c.literal("x"),c.cut(),c.literal("z")}),byte_recovery(";",2));
  auto outer=cut.freeze(c.choice({c.seq({caught,c.literal("!")}),c.literal("x;")}));
  auto fatal=parse_full(whole("x;"),outer,Scannerless{1},options());
  failed(fatal,Status::committed_failure,FailureReason::committed_choice);
  CHECK(fatal.diagnostics.size()==1 && fatal.diagnostics[0].code=="PEG-002");
  CHECK(fatal.outcome.failure->offset==1);
  // If the committed failure is repaired and the suffix matches, return a
  // recovered tree (not committed_failure) with causal mismatch provenance.
  Grammar yes;
  auto& y=yes.g;
  auto body=y.recover(y.seq({y.literal("x"),y.cut(),y.literal("z")}),byte_recovery(";",2));
  auto good=yes.freeze(y.choice({y.seq({body,y.literal(";")}),y.literal("x;")}));
  auto r=parse_full(whole("x;"),good,Scannerless{1},options());
  recovered(r);
  CHECK(r.diagnostics[0].recovery->committed_failure && r.diagnostics[0].recovery->failure_offset==1);
  // An inner cut handled by a boundary does not commit an outer choice.
  Grammar local;
  auto& l=local.g;
  auto nested=l.choice({l.seq({l.literal("x"),l.cut(),l.literal("z")}),l.literal("x;")});
  auto local_repair=l.recover(nested,byte_recovery(";",2));
  auto local_graph=local.freeze(l.choice({l.seq({local_repair,l.literal("!")}),l.literal("x;")}));
  success(parse_full(whole("x;"),local_graph,Scannerless{1},options()));

  // The outermost reached cut survives even when the immediate failure
  // originated in a deeper independently committed choice.
  Grammar layered;
  auto& k=layered.g;
  auto deep=k.choice({k.seq({k.cut(),k.literal("z")}),k.literal("x")});
  auto layered_body=k.recover(k.seq({k.cut(),deep}),byte_recovery(";",2));
  auto layered_graph=layered.freeze(k.choice({k.seq({layered_body,k.literal("!")}),k.literal("x;")}));
  failed(parse_full(whole("x;"),layered_graph,Scannerless{1},options()),
    Status::committed_failure,FailureReason::committed_choice);

  // Predicates recognize strict input; they do not execute repair actions.
  for (bool positive : {true,false}) {
    Grammar look;
    auto& h=look.g;
    auto operand=h.recover(h.literal("z"),byte_recovery(";",2));
    auto predicate=positive ? h.and_predicate(operand) : h.not_predicate(operand);
    auto lg=look.freeze(h.seq({predicate,h.literal("x;")}));
    auto lr=parse_full(whole("x;"),lg,Scannerless{1},options());
    if (positive) failed(lr,Status::no_match,FailureReason::unexpected_input);
    else success(lr);
    CHECK(lr.budget.recovery_actions==0 && lr.budget.insertions==0);
  }

  // A discarded, farther ordinary expectation must not become the causal
  // expectation for a later recovery boundary.
  Grammar scope;
  auto& s=scope.g;
  auto farther=s.seq({s.literal("x;"),s.literal("q")});
  auto local_body=s.recover(s.literal("z"),byte_recovery(";",2));
  auto scoped=scope.freeze(s.choice({farther,s.seq({local_body,s.literal(";")})}));
  auto rr=parse_full(whole("x;"),scoped,Scannerless{1},options());
  recovered(rr);
  CHECK(rr.diagnostics[0].recovery->failure_offset==0);
  // The document transaction discards a repair when implicit whole-input
  // checking fails; report only the terminal mismatch.
  Grammar document;
  auto& d=document.g;
  auto db=document.freeze(d.recover(d.literal("z"),byte_recovery(";",2)));
  auto leftover=parse_full(whole("x;"),db,Scannerless{1},options());
  failed(leftover,Status::no_match,FailureReason::unexpected_input);
  CHECK(leftover.diagnostics.size()==1 && leftover.diagnostics[0].code=="PEG-001");
  CHECK(leftover.budget.diagnostics==2);
}
