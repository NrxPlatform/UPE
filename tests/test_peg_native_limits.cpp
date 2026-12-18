#include "native_fixture.hpp"
using namespace fixture;
static NativeResult work(NativeParseContext& c) {
  try { for (int i=0;i<100;++i) c.step(); }
  catch (...) { return match(); } // failure must stay sticky
  c.consume_bytes(1,1);
  return match();
}
static NativeResult emit(NativeParseContext& c) {
  try { c.start_node(77); c.consume_bytes(1,1); c.finish_node(); }
  catch (...) { return match(); }
  return match();
}
// Test-only cancellation injection. Production hooks must not perform
// external effects; this fixture requests the host stop at a precise point.
static std::stop_source stop;
static NativeResult cancelled_inside(NativeParseContext& c) {
  c.start_node(10);
  c.consume_bytes(1,1);
  stop.request_stop();
  try { c.step(); } catch (...) {}
  return match();
}
static NativeResult cancelled_on_return(NativeParseContext& c) {
  c.consume_bytes(1,1);
  stop.request_stop();
  return match();
}
static NativeResult never_called(NativeParseContext&) { CHECK(false); return mismatch(); }
int main() {
  Grammar f;
  f.g.register_native(descriptor(),work);
  auto graph=f.freeze(f.g.choice({f.g.native({1}),f.g.literal("x")}));
  auto cfg=options(); cfg.limits.max_steps=25;
  failed(parse_full(whole("x"),graph,Scannerless{1},cfg),
    Status::limit_exceeded,FailureReason::budget_steps);
  success(parse_full(whole("x"),graph,Scannerless{1},options()));
  Grammar e;
  e.g.register_native(descriptor(),emit);
  auto eg=e.freeze(e.g.native({1}));
  cfg=options(); cfg.limits.max_events=2;
  failed(parse_full(whole("x"),eg,Scannerless{1},cfg),
    Status::limit_exceeded,FailureReason::budget_events);
  for (auto cb : {cancelled_inside,cancelled_on_return}) {
    stop=std::stop_source{};
    Grammar x;
    x.g.register_native(descriptor(),cb);
    auto xg=x.freeze(x.g.choice({x.g.recover(x.g.native({1}),byte_recovery("",2)),x.g.literal("x")}));
    cfg=options(); cfg.cancellation=stop.get_token();
    auto r=parse_full(whole("x"),xg,Scannerless{1},cfg);
    failed(r,Status::cancelled,FailureReason::cancelled);
    CHECK(r.budget.diagnostics==0 && r.budget.recovery_actions==0);
  }
  stop=std::stop_source{}; stop.request_stop();
  Grammar x;
  x.g.register_native(descriptor(),never_called);
  auto xg=x.freeze(x.g.native({1}));
  cfg=options(); cfg.cancellation=stop.get_token();
  auto cancelled=parse_full(whole("x"),xg,Scannerless{1},cfg);
  failed(cancelled,Status::cancelled,FailureReason::cancelled);
  CHECK(cancelled.budget.steps==0);
}
