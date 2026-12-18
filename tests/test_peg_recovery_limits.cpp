#include "recovery_fixture.hpp"
using namespace fixture;
int main() {
  Grammar f;
  auto& g=f.g;
  auto p=byte_recovery(";",2); p.max_skip_bytes=2;
  auto repair=g.recover(g.literal("z"),p);
  auto graph=f.freeze(g.seq({repair,g.literal(";")}));
  auto run=[&](std::string bytes,ParseOptions cfg=options()) {
    return parse_full(whole(std::move(bytes)),graph,Scannerless{1},cfg);
  };
  auto good=run("xx;"); recovered(good);
  CHECK(good.budget.recovery_actions==4 && good.budget.insertions==1);
  failed(run("xxx;"),Status::limit_exceeded,FailureReason::budget_recovery);
  auto cfg=options(); cfg.limits.max_recovery_actions=3;
  failed(run("xx;",cfg),Status::limit_exceeded,FailureReason::budget_recovery);
  cfg.limits.max_recovery_actions=4; recovered(run("xx;",cfg));
  cfg=options(); cfg.limits.max_insertions=0;
  failed(run("xx;",cfg),Status::limit_exceeded,FailureReason::budget_recovery);
  cfg=options(); cfg.limits.max_diagnostics=0;
  failed(run("xx;",cfg),Status::limit_exceeded,FailureReason::budget_diagnostics);
  cfg=options(); cfg.limits.max_events=good.budget.events-1;
  failed(run("xx;",cfg),Status::limit_exceeded,FailureReason::budget_events);
  cfg=options(); cfg.limits.max_steps=good.budget.steps-1;
  failed(run("xx;",cfg),Status::limit_exceeded,FailureReason::budget_steps);

  Grammar t;
  auto& b=t.g;
  auto tp=token_recovery({2},1); tp.max_skip_tokens=1; tp.max_skip_bytes=4;
  auto tg=t.freeze(b.seq({b.recover(b.token(1),tp),b.token(2)}));
  auto source=whole("ab;");
  std::vector<LexicalElement> tokens{
    {source.snapshot(),{0,1},{5,7,3},ElementClass::token},
    {source.snapshot(),{1,2},{5,7,3},ElementClass::token},
    {source.snapshot(),{2,3},{5,7,2},ElementClass::token}};
  failed(parse_full(source,tg,TokenInput{tokens},options()),Status::limit_exceeded,FailureReason::budget_recovery);
  tokens.erase(tokens.begin(),tokens.begin()+2);
  tokens.insert(tokens.begin(),LexicalElement(source.snapshot(),{0,2},{5,7,3},ElementClass::token));
  recovered(parse_full(source,tg,TokenInput{tokens},options()));

  Grammar wide;
  auto wp=tp; wp.max_skip_bytes=1;
  auto wg=wide.freeze(wide.g.seq({wide.g.recover(wide.g.token(1),wp),wide.g.token(2)}));
  failed(parse_full(source,wg,TokenInput{tokens},options()),Status::limit_exceeded,FailureReason::budget_recovery);

  // Insertion-only profile: repair precisely at a delimiter or EOF; no skip.
  Grammar insert;
  auto ip=byte_recovery(";",2); ip.max_skip_bytes=0;
  auto ig=insert.freeze(insert.g.seq({insert.g.recover(insert.g.literal("z"),ip),insert.g.literal(";")}));
  recovered(parse_full(whole(";"),ig,Scannerless{1},options()));
  failed(parse_full(whole("x;"),ig,Scannerless{1},options()),Status::limit_exceeded,FailureReason::budget_recovery);

  // Abandoned repairs cannot refund insertion or diagnosis budgets.
  Grammar a;
  auto& h=a.g;
  auto one=h.recover(h.literal("z"),byte_recovery(";",2));
  auto alt=a.freeze(h.choice({h.seq({one,h.literal("!")}),h.seq({one,h.literal(";")})}));
  cfg=options(); cfg.limits.max_insertions=1;
  failed(parse_full(whole("x;"),alt,Scannerless{1},cfg),Status::limit_exceeded,FailureReason::budget_recovery);
  cfg=options(); cfg.limits.max_diagnostics=1;
  failed(parse_full(whole("x;"),alt,Scannerless{1},cfg),Status::limit_exceeded,FailureReason::budget_diagnostics);
  // Insertion-only repair in finite repetition still terminates by count.
  Grammar finite;
  auto& v=finite.g;
  auto vg=finite.freeze(v.repeat(v.recover(v.literal("z"),byte_recovery("",2)),2,2));
  auto two=parse_full(whole(""),vg,Scannerless{1},options());
  recovered(two,2);
  CHECK(two.tree->width()==0 && two.budget.insertions==2);
}
