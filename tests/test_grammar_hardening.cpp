#include "peg_fixture.hpp"
#include <locale>
using namespace fixture;

static std::string fingerprint(LanguageKey language) {
  GrammarBuilder g(std::move(language));
  auto root=g.declare_rule("root",{1});
  g.define(root,g.literal(std::string("x\0y",3)));
  g.set_entrypoint("main",root);
  return std::string(g.freeze()->fingerprint());
}
struct Grouped : std::numpunct<char> {
  std::string do_grouping() const override { return "\1"; }
  char do_thousands_sep() const override { return '_'; }
};
int main() {
  // A 50k-expression wrapper chain used to recurse in first-call/cut walks.
  Grammar f;
  auto e=f.g.literal("a");
  for (std::size_t i=0;i<50'000;++i) e=f.g.node(50,e);
  auto graph=f.freeze(e);
  CHECK(graph->expressions().size()==50'001);
  failed(parse_full(whole("a"),graph,Scannerless{1},options()),
         Status::limit_exceeded,FailureReason::budget_depth);
  auto cfg=options(); cfg.limits.max_depth=60'000;
  auto deep=parse_full(whole("a"),graph,Scannerless{1},cfg);
  success(deep);
  CHECK(deep.tree->metrics().nodes==50'001 && deep.tree->metrics().leaves==1);
  // Long chains of forward references must propagate nullability in both
  // directions without recursive C++ calls or repeated fixed-point passes.
  Grammar n;
  std::vector<RuleHandle> rules{n.root};
  for (std::uint32_t i=0;i<2500;++i)
    rules.push_back(n.g.declare_rule("r"+std::to_string(i),{100+i}));
  for (std::size_t i=0;i+1<rules.size();++i) n.g.define(rules[i],n.g.ref(rules[i+1]));
  n.g.define(rules.back(),n.g.optional(n.g.literal("a")));
  n.g.set_entrypoint("main",n.root);
  auto extra=n.g.declare_rule("bad",{3000});
  n.g.define(extra,n.g.repeat(n.g.ref(n.root)));
  CHECK(n.g.validate().contains("GRAM-05"));
  Grammar c;
  auto h=c.g.ref(c.root);
  for (int i=0;i<50'000;++i) h=c.g.optional(h);
  c.g.define(c.root,h); c.g.set_entrypoint("main",c.root);
  CHECK(c.g.validate().contains("GRAM-04"));
  // Former NUL-delimited signature collision.
  CHECK(fingerprint({std::string("a\0b",3),"c","p","r"})!=
        fingerprint({"a",std::string("b\0c",3),"p","r"}));
  const auto original=fingerprint(key);
  const auto saved=std::locale();
  std::locale::global(std::locale(saved,new Grouped));
  const auto localized=fingerprint(key);
  std::locale::global(saved);
  CHECK(original==localized && original.starts_with("fnv1a64-v2:"));
}
