#include "peg_fixture.hpp"
using namespace fixture;
int main() {
  for (int mode=0;mode<4;++mode) {
    Grammar f;
    auto& g=f.g;
    auto b=g.declare_rule("other",{55});
    auto x=g.literal("x");
    auto recursive=g.ref(f.root);
    auto prefix=mode==0 ? g.optional(x) : mode==1 ? g.and_predicate(x) :
                mode==2 ? g.repeat(x,0,2) : g.not_predicate(x);
    g.define(b,g.seq({prefix,recursive}));
    g.define(f.root,g.ref(b));
    g.set_entrypoint("main",f.root);
    CHECK(g.validate().contains("GRAM-04"));
    bool rejected=false;
    try { (void)g.freeze(); } catch(const std::logic_error&) { rejected=true; }
    CHECK(rejected);
  }
  Grammar right;
  auto& r=right.g;
  auto a=r.literal("a");
  auto recursive=r.ref(right.root);
  auto body=right.freeze(r.optional(r.seq({a,recursive})));
  auto good=parse_full(whole(std::string(50,'a')),body,Scannerless{1},options());
  success(good);
  auto opts=options();
  opts.limits.max_depth=12;
  failed(parse_full(whole(std::string(50,'a')),body,Scannerless{1},opts),
         Status::limit_exceeded,FailureReason::budget_depth);
}
