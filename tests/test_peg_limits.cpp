#include "peg_fixture.hpp"
using namespace fixture;

int main() {
  Grammar f;
  auto& g = f.g;
  g.define(f.root,g.choice({g.seq({g.literal("x"),g.ref(f.root)}),g.eof()}));
  g.set_entrypoint("main",f.root);
  auto graph = g.freeze();
  auto cfg = options();
  auto run = [&](const std::string& s) { return parse_full(whole(s),graph,Scannerless{1},cfg); };
  cfg.limits.max_depth = 40;
  auto deep = run(std::string(3000,'x'));
  failed(deep,Status::limit_exceeded,FailureReason::budget_depth);
  CHECK(deep.budget.peak_depth == 40);
  cfg.limits.max_depth = 12000;
  success(run(std::string(3000,'x')));
  auto base = run("xx");
  success(base);
  cfg.limits.max_steps = base.budget.steps;
  success(run("xx"));
  --cfg.limits.max_steps;
  failed(run("xx"),Status::limit_exceeded,FailureReason::budget_steps);
  cfg = options();
  cfg.limits.max_events = base.budget.events - 1;
  failed(run("xx"),Status::limit_exceeded,FailureReason::budget_events);
  cfg.limits.max_events = 1;
  failed(run("xx"),Status::limit_exceeded,FailureReason::budget_events);
  cfg = options();
  cfg.limits.max_diagnostics = 0;
  failed(run("y"),Status::limit_exceeded,FailureReason::budget_diagnostics);
  cfg.limits.max_steps = 0;
  failed(run("xx"),Status::limit_exceeded,FailureReason::budget_steps);
  // Failed branches are charged even when the next alternative succeeds.
  Grammar t;
  auto a = t.g.literal("a");
  auto first = t.g.seq({a,t.g.literal("b")});
  auto alternate = t.freeze(t.g.choice({first,a}));
  cfg = options();
  cfg.limits.max_events = 3;
  failed(parse_full(whole("a"),alternate,Scannerless{1},cfg),
         Status::limit_exceeded,FailureReason::budget_events);
  cfg.limits.max_events = 4;
  success(parse_full(whole("a"),alternate,Scannerless{1},cfg));
}
