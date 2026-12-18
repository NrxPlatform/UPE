#include "recovery_fixture.hpp"
#include "upe/syntax_dump.hpp"
#include <sstream>
using namespace fixture;
// Independent recognition for (a recover(b, sync ;, insert b) ;)*
static std::pair<bool,unsigned> oracle(std::string_view s) {
  unsigned repairs=0;
  while (!s.empty()) {
    if (s.front()!='a') return {false,0};
    s.remove_prefix(1);
    if (s.starts_with('b')) s.remove_prefix(1);
    else {
      auto delim=s.find(';');
      if (delim==std::string_view::npos) return {false,0};
      s.remove_prefix(delim);
      ++repairs;
    }
    if (!s.starts_with(';')) return {false,0};
    s.remove_prefix(1);
  }
  return {true,repairs};
}
int main() {
  Grammar f;
  auto& g=f.g;
  auto graph=f.freeze(g.repeat(g.seq({g.literal("a"),
    g.recover(g.literal("b"),byte_recovery(";",2)),g.literal(";")})));
  const char alphabet[]={'a','b',';','x'};
  unsigned cases=0, valid=0, repaired=0, failed_count=0;
  for (unsigned len=0, total=1; len<=6; ++len,total*=4) {
    for (unsigned i=0;i<total;++i) {
      std::string input(len,'a');
      for (unsigned j=0,k=i;j<len;++j,k/=4) input[j]=alphabet[k%4];
      const auto [ok,count]=oracle(input);
      auto r=parse_full(whole(input),graph,Scannerless{1},options());
      ++cases;
      if (!ok) { failed(r,Status::no_match,FailureReason::unexpected_input); ++failed_count; }
      else if (!count) { success(r); ++valid; }
      else {
        recovered(r,count); ++repaired;
        auto again=parse_full(whole(input),graph,Scannerless{1},options());
        recovered(again,count);
        std::ostringstream a,b;
        dump_tree(a,RedNode(r.tree)); dump_tree(b,RedNode(again.tree));
        CHECK(a.str()==b.str());
        for (std::size_t j=0;j<count;++j) {
          const auto& x=r.diagnostics[j]; const auto& y=again.diagnostics[j];
          CHECK(x.code==y.code && x.message==y.message);
          CHECK(x.primary.range.begin==y.primary.range.begin && x.primary.range.end==y.primary.range.end);
          CHECK(x.recovery->failure_offset==y.recovery->failure_offset && x.recovery->expected==y.recovery->expected);
        }
      }
    }
  }
  CHECK(cases==5461 && valid==3 && repaired==109 && failed_count==5349);
}
