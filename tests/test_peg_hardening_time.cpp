#include "native_fixture.hpp"
#include <chrono>
#include <thread>
#include <limits>
using namespace fixture;
using namespace std::chrono_literals;
static NativeResult delayed(NativeParseContext& c) {
  // A trusted hook cannot be preempted, but crossing a deadline in the hook
  // cannot become a match, even when the hook catches the fatal step.
  std::this_thread::sleep_for(30ms);
  try { c.step(); } catch (...) { return match(); }
  c.consume_bytes(1,1);
  return match();
}
static LexedToken delayed_lexer(const SourceSlice& source,const LexerState& state) {
  std::this_thread::sleep_for(30ms);
  auto next=state; ++next.byte_offset;
  return {{source.snapshot(),{state.byte_offset,next.byte_offset},{5,7,1},ElementClass::token},std::move(next)};
}
int main() {
  Grammar f;
  f.g.register_native(descriptor(),delayed);
  auto graph=f.freeze(f.g.choice({f.g.recover(f.g.native({1}),byte_recovery("",2)),f.g.literal("a")}));
  auto source=whole("a");
  auto cfg=options(); cfg.limits.max_time_ms=5;
  failed(parse_full(source,graph,Scannerless{1},cfg),Status::limit_exceeded,FailureReason::budget_time);
  cfg.limits.max_time_ms=0;
  success(parse_full(source,graph,Scannerless{1},cfg));
  // Avoid arithmetic overflow for effectively unbounded time limit.
  cfg.limits.max_time_ms=std::numeric_limits<std::uint64_t>::max();
  success(parse_full(source,graph,Scannerless{1},cfg));
  Grammar t;
  auto tg=t.freeze(t.g.token(1));
  cfg.limits.max_time_ms=5;
  failed(parse_full(source,tg,ContextualInput{delayed_lexer,{},{}},cfg),
         Status::limit_exceeded,FailureReason::budget_time);
  // Cancellation wins when both could be observed, before any allocation-heavy
  // validation. Test the flat arena's finalization polling directly.
  std::stop_source stop; stop.request_stop(); cfg.cancellation=stop.get_token();
  failed(parse_full(source,graph,Scannerless{1},cfg),Status::cancelled,FailureReason::cancelled);
  CstEventBuilder builder;
  builder.start(1); builder.leaf(0); builder.finish();
  std::vector<LexicalElement> leaves{{source.snapshot(),{0,1},{5,7,1},ElementClass::token}};
  int polls=0;
  try {
    (void)builder.build_slice(source,leaves,[&] { if (++polls==5) throw 42; });
    CHECK(false);
  } catch (int v) { CHECK(v==42 && polls==5); }
  CHECK(builder.build_slice(source,leaves).reconstruct()=="a");
}
