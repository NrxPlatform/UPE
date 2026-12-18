#include "peg_fixture.hpp"
using namespace fixture;

// Independent oracle for: &(a/b) !bb (ab)? (a !b)* b+
// Enumerate all inputs over binary alphabet including empty and incomplete.
static bool oracle(std::string_view s) {
  if (s.empty() || s.starts_with("bb")) return false;
  if (s.starts_with("ab")) s.remove_prefix(2);
  while (s.starts_with("a") && !s.starts_with("ab")) s.remove_prefix(1);
  return !s.empty() && s.find_first_not_of('b')==std::string_view::npos;
}
int main() {
  Grammar f;
  auto& g=f.g;
  auto a=g.literal("a");
  auto b=g.literal("b");
  auto graph=f.freeze(g.seq({g.and_predicate(g.choice({a,b})),
    g.not_predicate(g.seq({b,b})),g.optional(g.seq({a,b})),
    g.repeat(g.node(10,g.seq({a,g.not_predicate(b)}))),g.one_or_more(b)}));
  unsigned matched=0;
  for (unsigned length=0;length<=9;++length) {
    for (unsigned mask=0;mask<(1u<<length);++mask) {
      std::string input(length,'a');
      for (unsigned i=0;i<length;++i) if (mask&(1u<<i)) input[i]='b';
      auto r=parse_full(whole(input),graph,Scannerless{1},options());
      if (oracle(input)) { success(r); ++matched; }
      else failed(r,Status::no_match,FailureReason::unexpected_input);
    }
  }
  CHECK(matched==8); // b or ab followed by one or more b
  // Nonrecoverable execution stops propagate through every control operator,
  // including a cut-committed branch and a negative predicate.
  for (int i=0;i<6;++i) {
    Grammar f2;
    auto& h=f2.g;
    auto item=h.node(10,h.literal("a"));
    auto expr=i==0 ? h.optional(item) : i==1 ? h.repeat(item) :
              i==2 ? h.one_or_more(item) : i==3 ? h.repeat(item,0,2) :
              i==4 ? h.and_predicate(item) : h.not_predicate(item);
    auto gr=f2.freeze(h.choice({h.seq({h.cut(),expr}),h.literal("a")}));
    auto cfg=options();
    cfg.limits.max_events=1;
    failed(parse_full(whole("a"),gr,Scannerless{1},cfg),
           Status::limit_exceeded,FailureReason::budget_events);
  }
}
