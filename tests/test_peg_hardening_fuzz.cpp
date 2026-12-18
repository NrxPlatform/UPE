#include "hardening_fixture.hpp"
#include <random>
#include <bit>
#include <sstream>
#include <iomanip>
#include <chrono>
using namespace fixture;

// Independent scannerless oracle for repeated a b ; with explicit recovery
// of b up to (but not including) ';'. No use of UPE or tokenization.
static std::pair<bool,std::size_t> oracle(std::string_view input,bool repair) {
  std::size_t repairs=0;
  while (!input.empty()) {
    if (input.front()!='a') return {false,0};
    input.remove_prefix(1);
    if (input.starts_with('b')) input.remove_prefix(1);
    else {
      if (!repair) return {false,0};
      const auto delimiter=input.find(';');
      if (delimiter==std::string_view::npos) return {false,0};
      input.remove_prefix(delimiter);
      ++repairs;
    }
    if (!input.starts_with(';')) return {false,0};
    input.remove_prefix(1);
  }
  return {true,repairs};
}
static std::string describe(std::string_view bytes,std::uint64_t seed,std::size_t index) {
  std::ostringstream out;
  out<<"fuzz seed="<<seed<<" case="<<index<<" input(hex)=";
  for (unsigned char byte:bytes) out<<std::hex<<std::setw(2)<<std::setfill('0')<<unsigned(byte);
  return out.str();
}
int main(int argc,char** argv) {
  // Seed and iteration count can be supplied for longer reproducible campaigns.
  const auto iterations=argc>1 ? std::stoull(argv[1]) : 2000ULL;
  const auto seed=argc>2 ? std::stoull(argv[2],nullptr,0) : 0x5550453235ULL;
  CHECK(argc<=3 && iterations>0 && iterations<=1'000'000);
  auto start=std::chrono::steady_clock::now();
  std::mt19937_64 rng(seed);
  const auto pick=[&](std::uint64_t n){return rng()%n;};
  auto bytes_graph=record_graph(false), tokens_graph=record_graph(true);
  std::size_t valid=0, repaired=0, rejected=0, limited=0, cached_hits=0, contextual=0;
  const std::string corpus[]{
    "", "ab;", "a;", "a!;ab;", "a", "a\r\nb;", "a\t;", std::string("a\0;",3),
    std::string("a\xef\xbb\xbf\xff\x80;",7), std::string("a\xf0\x9f\x98\x80;",6),
    std::string(96,'a'), "a;b;a;ab;", "\r\n ab; \t"
  };
  for (std::size_t i=0;i<iterations;++i) {
    std::string bytes;
    if (i<std::size(corpus)) bytes=corpus[i];
    else if (i%3==0) {
      const auto length=pick(96);
      for (std::size_t j=0;j<length;++j) bytes.push_back(std::bit_cast<char>(static_cast<unsigned char>(pick(256))));
    } else {
      const auto records=pick(16);
      for (std::size_t j=0;j<records;++j) bytes+="ab;";
      if (i%3==2) {
        const auto mutations=1+pick(8);
        for (std::size_t j=0;j<mutations;++j) {
          const auto pos=pick(bytes.size()+1);
          const auto byte=std::bit_cast<char>(static_cast<unsigned char>(pick(256)));
          if (pos==bytes.size() || pick(3)==0) bytes.insert(bytes.begin()+static_cast<std::ptrdiff_t>(pos),byte);
          else if (pick(2)==0) bytes.erase(pos,1);
          else bytes[pos]=byte;
        }
      }
    }
    auto context=describe(bytes,seed,i);
    check_context=context.c_str();
    auto source=whole(std::string("!\0",2)+bytes+"!").sub_slice({2,2+bytes.size()});
    auto cfg=memo_options(); cfg.recover_errors=(i%4!=0);
    const bool tight=i%5==4;
    if (tight) {
      cfg.limits.max_steps=pick(200);
      cfg.limits.max_events=pick(100);
      cfg.limits.max_tree_bytes=cfg.limits.max_events*96;
      cfg.limits.max_nodes=pick(100);
      cfg.limits.max_depth=pick(20);
      cfg.limits.max_checkpoint_bytes=pick(8192);
      cfg.limits.max_failure_bytes=pick(2048);
      cfg.limits.max_diagnostics=pick(5);
      cfg.limits.max_recovery_actions=pick(25);
      cfg.limits.max_insertions=pick(4);
      cfg.limits.max_input_bytes=pick(100);
      cfg.memo.max_entries=pick(8);
      cfg.memo.max_bytes=pick(2048);
    }
    const bool token_mode=i%2==1;
    ParseResult result = [&] {
      if (!token_mode) return compare(source,bytes_graph,Scannerless{1},cfg);
      auto tokens=eager_tokens(source);
      auto cached=compare(source,tokens_graph,TokenInput{tokens},cfg);
      if (!tight) {
        auto lexed=compare(source,tokens_graph,ContextualInput{record_lex,{0},{}},cfg);
        equivalent_observable(cached,lexed);
        validate_result(lexed);
        ++contextual;
      }
      return cached;
    }();
    validate_result(result);
    cached_hits+=static_cast<std::size_t>(result.memo.hits);
    if (!token_mode && !tight) {
      const auto [ok,count]=oracle(bytes,cfg.recover_errors);
      if (!ok) CHECK(result.outcome.status==Status::no_match);
      else if (!count) success(result);
      else recovered(result,count);
    }
    switch (result.outcome.status) {
      case Status::success: ++valid; break;
      case Status::recovered: ++repaired; break;
      case Status::no_match: ++rejected; break;
      case Status::limit_exceeded: ++limited; break;
      default: CHECK(false);
    }
    check_context=nullptr;
  }
  // For small custom campaigns these classes need not all occur.
  if (iterations>=2000) CHECK(valid && repaired && rejected && limited && cached_hits && contextual);
  std::cout<<"seed="<<seed<<" iterations="<<iterations<<" valid="<<valid<<" recovered="<<repaired
           <<" rejected="<<rejected<<" limited="<<limited<<" cached_hits="<<cached_hits
           <<" contextual_pairs="<<contextual<<" elapsed_ms="
           <<std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-start).count()
           <<'\n';
}
