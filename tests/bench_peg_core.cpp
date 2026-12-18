#include "hardening_fixture.hpp"
#include <chrono>
#include <iomanip>
using namespace fixture;

static void bench(const char* name,const SourceSlice& source,
                  const std::shared_ptr<const FrozenGrammar>& graph,const Input& input,
                  std::size_t iterations,bool memo,Status expected) {
  auto cfg=options(); cfg.memo.enabled=memo;
  const auto control=parse_full(source,graph,input,cfg);
  CHECK(control.outcome.status==expected);
  validate_result(control);
  const auto start=std::chrono::steady_clock::now();
  for (std::size_t i=0;i<iterations;++i) {
    auto result=parse_full(source,graph,input,cfg);
    CHECK(result.outcome.status==expected);
    CHECK(result.budget.steps==control.budget.steps);
  }
  const auto seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
  const auto metrics=control.tree?control.tree->metrics():GreenMetrics{};
  std::cout<<name<<','<<memo<<','<<iterations<<','<<source.bytes().size()<<','<<std::fixed<<std::setprecision(6)
           <<seconds<<','<<(seconds>0 ? (source.bytes().size()*static_cast<double>(iterations))/seconds : 0)
           <<','<<control.budget.steps<<','<<control.budget.checkpoint_bytes<<','<<control.budget.tree_bytes
           <<','<<metrics.nodes<<','<<metrics.leaves<<','<<metrics.estimated_storage_bytes
           <<','<<control.memo.hits<<','<<control.memo.bytes<<'\n';
}
int main(int argc,char** argv) {
  const auto iterations=argc>1 ? std::stoull(argv[1]) : 20ULL;
  CHECK(argc<=2 && iterations>0 && iterations<=100000);
  auto bytes_graph=record_graph(false),tokens_graph=record_graph(true);
  std::string valid,malformed;
  for (int i=0;i<200;++i) { valid+="ab;"; malformed+="ab;a!;"; }
  const auto a=whole(valid),b=whole(malformed),c=whole(valid+"!");
  const auto tokens=eager_tokens(a);
  std::cout<<"case,memo,iterations,bytes,seconds,bytes_per_second,logical_steps,"
              "checkpoint_payload,syntax_payload,nodes,leaves,estimated_tree_bytes,memo_hits,memo_payload\n";
  for (bool memo:{false,true}) {
    bench("bytes-valid",a,bytes_graph,Scannerless{1},iterations,memo,Status::success);
    bench("bytes-recovered",b,bytes_graph,Scannerless{1},iterations,memo,Status::recovered);
    bench("bytes-rejected-tail",c,bytes_graph,Scannerless{1},iterations,memo,Status::no_match);
    bench("eager-valid",a,tokens_graph,TokenInput{tokens},iterations,memo,Status::success);
    bench("contextual-valid",a,tokens_graph,ContextualInput{record_lex,{0},{}},iterations,memo,Status::success);
  }
}
