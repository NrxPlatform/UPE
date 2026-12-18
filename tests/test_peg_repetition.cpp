#include "peg_fixture.hpp"
using namespace fixture;

int main() {
  auto check = [](auto graph, std::string_view input, bool accepted) {
    auto r = parse_full(whole(std::string(input)),graph,Scannerless{1},options());
    if (accepted) success(r);
    else failed(r,Status::no_match,FailureReason::unexpected_input);
    return r;
  };
  for (int mode=0; mode<4; ++mode) {
    Grammar f;
    auto& g=f.g;
    auto pair=g.node(10,g.seq({g.literal("a"),g.literal("b")}));
    auto rep=mode==0 ? g.optional(pair) : mode==1 ? g.repeat(pair) :
             mode==2 ? g.one_or_more(pair) : g.repeat(pair,1,2);
    auto graph=f.freeze(g.seq({rep,g.literal("a")}));
    check(graph,"a",mode<2);
    auto one=check(graph,"aba",true);
    CHECK(RedNode(one.tree).child_count()==2);
    check(graph,"ababa",mode!=0);
    check(graph,"abababa",mode==1 || mode==2);
    check(graph,"abb",false);
  }
  // The failed second iteration rolls back its partial leaf, which the suffix consumes.
  Grammar f;
  auto& g=f.g;
  auto a=g.literal("a");
  auto many=f.freeze(g.seq({g.repeat(g.node(15,g.seq({a,g.literal("b")}))),a}));
  auto r=check(many,"aba",true);
  CHECK(RedNode(r.tree).child_count()==2 && r.tree->metrics().leaves==3);
  CHECK(r.budget.events > r.tree->metrics().leaves+4);
  // A PEG repetition never gives back a successful iteration.
  Grammar greedy;
  auto item=greedy.g.literal("a");
  check(greedy.freeze(greedy.g.seq({greedy.g.repeat(item),item})),"aaa",false);
  // A finite nullable operand is safe; the exact iteration count is observable.
  Grammar bounded;
  auto nil=bounded.g.node(33,bounded.g.optional(bounded.g.literal("z")));
  auto finite=bounded.freeze(bounded.g.repeat(nil,2,3));
  auto zero=check(finite,"",true);
  CHECK(RedNode(zero.tree).child_count()==3);
  auto opts=options();
  opts.limits.max_events=2;
  failed(parse_full(whole(""),finite,Scannerless{1},opts),
         Status::limit_exceeded,FailureReason::budget_events);
  Grammar none;
  check(none.freeze(none.g.repeat(none.g.literal("x"),0,0)),"",true);
  // Static nullability includes bounded repeats and references.
  for (int i=0;i<3;++i) {
    Grammar invalid;
    auto& b=invalid.g;
    auto child=b.declare_rule("child",{23});
    auto base=b.literal("x");
    b.define(child,i==0 ? b.optional(base) : i==1 ? b.repeat(base,0,2) : b.and_predicate(base));
    b.define(invalid.root,b.repeat(b.ref(child)));
    b.set_entrypoint("main",invalid.root);
    CHECK(b.validate().contains("GRAM-05"));
    bool rejected=false;
    try { (void)b.freeze(); } catch(const std::logic_error&) { rejected=true; }
    CHECK(rejected);
  }
  Grammar range;
  bool rejected=false;
  try { (void)range.g.repeat(range.g.literal("x"),4,2); }
  catch(const std::invalid_argument&) { rejected=true; }
  CHECK(rejected);
  auto finger=[](unsigned max) {
    Grammar q;
    return std::string(q.freeze(q.g.repeat(q.g.literal("x"),1,max))->fingerprint());
  };
  CHECK(finger(2)==finger(2) && finger(2)!=finger(3));
}
