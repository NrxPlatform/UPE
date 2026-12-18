#include "peg_fixture.hpp"
using namespace fixture;

static void committed(std::shared_ptr<const FrozenGrammar> grammar, std::string input, std::size_t at) {
  auto r=parse_full(whole(std::move(input)),grammar,Scannerless{1},options());
  failed(r,Status::committed_failure,FailureReason::committed_choice);
  CHECK(r.outcome.failure->offset==at && r.diagnostics.size()==1);
  CHECK(r.diagnostics[0].code=="PEG-002" && r.diagnostics[0].primary.range.begin==at);
}
int main() {
  // A reference may cut the choice in its caller.
  Grammar f;
  auto& g=f.g;
  auto tail=g.declare_rule("tail",{32});
  g.define(tail,g.seq({g.cut(),g.literal("b")}));
  auto graph=f.freeze(g.choice({g.seq({g.literal("a"),g.ref(tail)}),g.literal("ac")}));
  committed(graph,"ac",1);
  success(parse_full(whole("ab"),graph,Scannerless{1},options()));
  // An inner successful cut does not commit the outer branch.
  Grammar inner;
  auto& h=inner.g;
  auto local=h.choice({h.seq({h.literal("a"),h.cut()}),h.literal("z")});
  auto fallback=inner.freeze(h.choice({h.seq({local,h.literal("b")}),h.literal("ac")}));
  success(parse_full(whole("ac"),fallback,Scannerless{1},options()));
  // A failed committed inner branch propagates until a recovery boundary.
  Grammar outer;
  auto& o=outer.g;
  auto fatal=o.choice({o.seq({o.literal("a"),o.cut(),o.literal("b")}),o.literal("ac")});
  auto nested=outer.freeze(o.choice({o.optional(fatal),o.literal("ac")}));
  committed(nested,"ac",1);
  // Once the outer choice is committed, ordinary optional/repeat termination
  // and uncommitted nested choices still work normally.
  Grammar prior;
  auto& p=prior.g;
  auto after=p.choice({p.literal("z"),p.literal("b")});
  auto ok=prior.freeze(p.choice({p.seq({p.literal("a"),p.cut(),p.optional(p.literal("z")),
      p.repeat(p.literal("q")),after}),p.literal("ac")}));
  success(parse_full(whole("ab"),ok,Scannerless{1},options()));
  committed(ok,"ac",1);
  for (int wrap=0;wrap<4;++wrap) {
    Grammar within;
    auto& w=within.g;
    auto attempt=w.seq({w.literal("a"),w.cut(),w.literal("b")});
    auto body=wrap==0 ? w.optional(attempt) : wrap==1 ? w.repeat(attempt) :
      wrap==2 ? w.one_or_more(attempt) : w.repeat(attempt,0,3);
    auto cut=within.freeze(w.choice({w.seq({w.cut(),body}),w.literal("ac")}));
    committed(cut,"ac",1); // second cut inside the attempt is significant
  }
  // The final failure of a committed branch takes precedence over a farther
  // ordinary failure from an earlier alternative.
  Grammar farther;
  auto& d=farther.g;
  auto err=farther.freeze(d.choice({d.seq({d.literal("abc"),d.literal("z")}),
      d.seq({d.literal("a"),d.cut(),d.literal("q")}),d.literal("abc")}));
  committed(err,"abc",1);
  // A lookahead probe may reach an enclosing cut; it cannot publish the cut.
  for (bool positive : {false,true}) {
    Grammar look;
    auto& l=look.g;
    auto probe=l.seq({l.literal("a"),l.cut(),l.literal("b")});
    auto predicate=positive ? l.and_predicate(probe) : l.not_predicate(probe);
    auto alternative=look.freeze(l.choice({l.seq({predicate,l.literal("z")}),l.literal("ac")}));
    success(parse_full(whole("ac"),alternative,Scannerless{1},options()));
  }
  Grammar positive;
  auto& q=positive.g;
  auto probe=q.and_predicate(q.seq({q.literal("a"),q.cut()}));
  auto restore=positive.freeze(q.choice({q.seq({probe,q.literal("z")}),q.literal("a")}));
  success(parse_full(whole("a"),restore,Scannerless{1},options()));
  // A cut failed inside negative lookahead is not an ordinary failed probe.
  Grammar negative;
  auto& ng=negative.g;
  auto probe_cut=ng.choice({ng.seq({ng.literal("a"),ng.cut(),ng.literal("b")}),ng.literal("ac")});
  auto negative_graph=negative.freeze(ng.seq({ng.not_predicate(probe_cut),ng.literal("ac")}));
  auto r=parse_full(whole("ac"),negative_graph,Scannerless{1},options());
  failed(r,Status::no_match,FailureReason::unexpected_input);
  CHECK(r.diagnostics.front().message=="expected negative lookahead");
}
