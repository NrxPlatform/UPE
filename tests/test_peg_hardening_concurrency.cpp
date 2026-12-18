#include "hardening_fixture.hpp"
#include <barrier>
#include <thread>
#include <array>
using namespace fixture;
static NativeResult contextual(NativeParseContext& c) {
  CHECK(c.mode()==0 && !c.context_at(0));
  c.push_mode(9); c.push_context(42);
  CHECK(c.mode()==9 && c.context_at(0)==42);
  CHECK(c.consume_token(1));
  return match();
}
static NativeResult pristine(NativeParseContext& c) {
  CHECK(c.mode()==0 && !c.context_at(0));
  CHECK(c.consume_token(1));
  return match();
}
int main() {
  auto graph=record_graph(false), token_graph=record_graph(true);
  auto source=whole("@ab;a!;ab;@a!;@x@ ha; @");
  std::array<SourceSlice,4> slices{source.sub_slice({1,10}),source.sub_slice({11,14}),
    source.sub_slice({15,16}),source.sub_slice({17,22})};
  std::array<std::vector<LexicalElement>,4> tokens;
  for (std::size_t i=0;i<slices.size();++i) tokens[i]=eager_tokens(slices[i]);
  auto cfg=memo_options();
  std::vector<ParseResult> serial;
  for (std::size_t i=0;i<slices.size();++i) {
    serial.push_back(parse_full(slices[i],graph,Scannerless{1},cfg));
    serial.push_back(parse_full(slices[i],token_graph,TokenInput{tokens[i]},cfg));
    serial.push_back(parse_full(slices[i],token_graph,ContextualInput{record_lex,{0},{}},cfg));
  }
  for (const auto& r:serial) validate_result(r);
  Grammar n;
  auto& g=n.g;
  g.register_native(stateful(1,"probe",NativeInputMode::tokens),contextual);
  g.register_native(stateful(2,"pristine",NativeInputMode::tokens),pristine);
  auto ng=n.freeze(g.seq({g.and_predicate(g.native({1})),g.native({2})}));
  auto native_source=source.sub_slice({1,2});
  auto native_base=parse_full(native_source,ng,ContextualInput{record_lex,{0},{}},cfg);
  success(native_base);
  constexpr std::size_t workers=6;
  std::barrier ready(static_cast<std::ptrdiff_t>(workers));
  std::vector<std::jthread> threads;
  for (std::size_t i=0;i<workers;++i) threads.emplace_back([&,i] {
    ready.arrive_and_wait();
    for (std::size_t iteration=0;iteration<60;++iteration) {
      const auto k=(iteration+i)%slices.size();
      auto local=cfg;
      // Cancel this invocation only; no mutation of any shared options or
      // frozen graph. Other sessions still match their serial controls.
      if (iteration%11==0) {
        std::stop_source stop; stop.request_stop(); local.cancellation=stop.get_token();
        failed(parse_full(slices[k],graph,Scannerless{1},local),Status::cancelled,FailureReason::cancelled);
      }
      equivalent(serial[k*3],parse_full(slices[k],graph,Scannerless{1},cfg));
      equivalent(serial[k*3+1],parse_full(slices[k],token_graph,TokenInput{tokens[k]},cfg));
      equivalent(serial[k*3+2],parse_full(slices[k],token_graph,ContextualInput{record_lex,{0},{}},cfg));
      equivalent(native_base,parse_full(native_source,ng,ContextualInput{record_lex,{0},{}},cfg));
    }
  });
  threads.clear(); // joins all jthreads
  // Old views remain valid while a new snapshot/parse of the same identity
  // coexists, then after all original parse results and graph owners release.
  RedNode old(serial[0].tree);
  auto snapshot=SourceSnapshot::create("ab;","fixture",8);
  auto newer=parse_full(SourceSlice(snapshot,{0,3}),graph,Scannerless{1},cfg);
  success(newer);
  CHECK(old.snapshot()->revision()==7 && newer.tree->snapshot()->revision()==8);
  serial.clear(); graph.reset();
  CHECK(old.bytes()==slices[0].bytes());
  std::optional<RedNode> retained;
  std::weak_ptr<const SourceSnapshot> weak;
  {
    auto prior=whole("ab;",90);
    weak=prior.snapshot();
    auto own_graph=record_graph(false);
    auto parsed=parse_full(prior,own_graph,Scannerless{1},cfg);
    success(parsed);
    retained.emplace(parsed.tree);
  }
  CHECK(!weak.expired() && retained->snapshot()->revision()==90 && retained->bytes()=="ab;");
  retained.reset();
  CHECK(weak.expired());
  std::cout<<"parallel serial-equivalence comparisons: "<<workers*60*4<<'\n';
}
