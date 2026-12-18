#include "upe/grammar.hpp"
#include "check.hpp"
#include <stdexcept>
using namespace upe::grammar;
static std::shared_ptr<const FrozenGrammar> pure(bool enabled) {
  GrammarBuilder g({"memo","1","main","r1"});
  auto root=g.declare_rule("root",{1}), atom=g.declare_rule("atom",{2});
  g.define(atom,g.choice({g.seq({g.literal("a"),g.ref(atom)}),g.eof()}));
  g.define(root,g.ref(atom)); g.set_entrypoint("main",root);
  if (enabled) g.enable_memoization(atom);
  return g.freeze();
}
int main() {
  auto yes=pure(true), no=pure(false);
  CHECK(yes->memoization_eligible({2}) && !yes->memoization_eligible({1}));
  CHECK(!no->memoization_eligible({2}) && yes->fingerprint()!=no->fingerprint());
  CHECK(yes->fingerprint()==pure(true)->fingerprint());
  for (int kind=0;kind<3;++kind) {
    GrammarBuilder g({"memo","1","main","r1"});
    auto root=g.declare_rule("root",{1}), inner=g.declare_rule("inner",{2});
    auto x=g.literal("x");
    ExprId unsafe;
    if (kind==0) unsafe=g.choice({g.seq({g.cut(),x}),x});
    else if (kind==1) {
      RecoveryProfile p; p.error_node_kind=9;
      unsafe=g.recover(x,p);
    } else {
      g.register_native({{1},"pure_claim",false,true,NativeSideEffects::none,
        NativeContextPolicy::none,true,true,true});
      unsafe=g.native({1});
    }
    g.define(inner,unsafe); g.define(root,g.ref(inner)); g.set_entrypoint("main",root);
    g.enable_memoization(root);
    CHECK(g.validate().contains("GRAM-13"));
    bool rejected=false;
    try { (void)g.freeze(); } catch(const std::logic_error&) { rejected=true; }
    CHECK(rejected);
  }
  GrammarBuilder other({"memo","1","other","r1"}), g({"memo","1","main","r1"});
  bool rejected=false;
  try { g.enable_memoization(other.declare_rule("x",{1})); }
  catch (const std::invalid_argument&) { rejected=true; }
  CHECK(rejected);
  auto root=g.declare_rule("root",{1});
  g.enable_memoization(root); g.define(root,g.literal("x")); g.set_entrypoint("main",root);
  auto moved=std::move(g);
  CHECK(moved.freeze()->memoization_eligible({1}));
}
