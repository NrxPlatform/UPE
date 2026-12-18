#include "memo_fixture.hpp"
using namespace fixture;
int main() {
  Grammar f;
  auto& g=f.g;
  auto atom=g.declare_rule("atom",{2}); g.enable_memoization(atom);
  auto r=g.ref(atom);
  g.define(atom,g.node(30,g.seq({g.literal("a"),g.optional(g.literal("b"))})));
  auto repaired=g.recover(r,byte_recovery(";",2));
  // First use of r in a predicate can succeed or fail. Either outcome is
  // reusable at this position within an alternative or a recovery operand.
  auto record=g.seq({g.literal("a"),g.choice({g.seq({g.and_predicate(r),r}),repaired}),g.literal(";")});
  auto graph=f.freeze(g.repeat(record));
  const char alphabet[]={'a','b',';'};
  unsigned cases=0, hits=0, recovered_count=0, valid_count=0, rejected_count=0;
  for (bool recover : {true,false}) {
    for (unsigned len=0,total=1;len<=6;++len,total*=3) {
      for (unsigned i=0;i<total;++i) {
        std::string s(len,'a');
        for (unsigned j=0,k=i;j<len;++j,k/=3) s[j]=alphabet[k%3];
        auto cfg=memo_options(); cfg.recover_errors=recover;
        auto result=compare(whole(s),graph,Scannerless{1},cfg);
        ++cases; hits+=static_cast<unsigned>(result.memo.hits);
        if (result.outcome.status==Status::success) ++valid_count;
        else if (result.outcome.status==Status::recovered) ++recovered_count;
        else {
          CHECK(result.outcome.status==Status::no_match);
          ++rejected_count;
        }
      }
    }
  }
  CHECK(cases==2186 && hits>0 && recovered_count>0 && valid_count>0 && rejected_count>0);
}
