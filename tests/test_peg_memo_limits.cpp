#include "memo_fixture.hpp"
using namespace fixture;
int main() {
  Grammar f;
  auto& g=f.g;
  auto inner=g.declare_rule("inner",{24}), outer=g.declare_rule("outer",{23});
  g.enable_memoization(inner); g.enable_memoization(outer);
  g.define(inner,g.node(41,g.seq({g.literal("a"),g.optional(g.literal("z"))})));
  auto ir=g.ref(inner);
  g.define(outer,g.node(40,g.seq({g.and_predicate(ir),ir})));
  auto rr=g.ref(outer);
  auto graph=f.freeze(g.seq({g.and_predicate(rr),rr,g.and_predicate(rr),rr}));
  auto source=whole("aa");
  auto base=compare(source,graph,Scannerless{1});
  success(base);
  CHECK(base.memo.hits==4 && base.memo.stores==4 && base.memo.entries==4);
  auto cfg=memo_options(); cfg.memo.max_entries=1;
  auto small=compare(source,graph,Scannerless{1},cfg);
  success(small);
  CHECK(small.memo.entries<=1 && small.memo.capacity_skips>0);
  cfg=memo_options(); cfg.memo.max_bytes=1;
  auto tiny=compare(source,graph,Scannerless{1},cfg);
  success(tiny);
  CHECK(tiny.memo.entries==0 && tiny.memo.bytes==0 && tiny.memo.capacity_skips>0);
  cfg=memo_options(); cfg.memo.max_entries=0;
  auto off=compare(source,graph,Scannerless{1},cfg);
  CHECK(off.memo.entries==0 && off.memo.hits==0);
  // Exhaust every smaller logical step/event/depth budget. Hits must either
  // charge equivalent work or bypass to reproduce the original failure site.
  unsigned bypasses=0;
  for (std::uint64_t n=0;n<=base.budget.steps;++n) {
    cfg=memo_options(); cfg.limits.max_steps=n;
    auto r=compare(source,graph,Scannerless{1},cfg);
    bypasses+=static_cast<unsigned>(r.memo.budget_bypasses);
    if (n<base.budget.steps) failed(r,Status::limit_exceeded,FailureReason::budget_steps);
  }
  for (std::uint64_t n=0;n<=base.budget.events;++n) {
    cfg=memo_options(); cfg.limits.max_events=n;
    auto r=compare(source,graph,Scannerless{1},cfg);
    bypasses+=static_cast<unsigned>(r.memo.budget_bypasses);
    if (n<base.budget.events) failed(r,Status::limit_exceeded,FailureReason::budget_events);
  }
  for (std::uint64_t n=0;n<=base.budget.peak_depth;++n) {
    cfg=memo_options(); cfg.limits.max_depth=n;
    auto r=compare(source,graph,Scannerless{1},cfg);
    if (n<base.budget.peak_depth) failed(r,Status::limit_exceeded,FailureReason::budget_depth);
  }
  CHECK(bypasses>0);
  // The same grammar, different source/slice/options: no cross-session entries.
  auto wrong=compare(whole("xx"),graph,Scannerless{1});
  failed(wrong,Status::no_match,FailureReason::unexpected_input);
  // Recursively defined pure rule, with a hit replaying a deep fragment.
  Grammar recur;
  auto& h=recur.g;
  auto rec=h.declare_rule("run",{23}); h.enable_memoization(rec);
  auto ref=h.ref(rec);
  h.define(rec,h.choice({h.seq({h.literal("a"),ref}),h.eof()}));
  auto rg=recur.freeze(h.seq({h.and_predicate(ref),ref}));
  auto deep=compare(whole(std::string(24,'a')),rg,Scannerless{1});
  success(deep);
  CHECK(deep.memo.hits>0 && deep.memo.entries==25);
}
