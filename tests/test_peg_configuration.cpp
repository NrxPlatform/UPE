#include "peg_fixture.hpp"
using namespace fixture;

int main() {
  Grammar f;
  auto& g = f.g;
  auto other = g.declare_rule("other",{10});
  g.define(other,g.token(9));
  g.set_entrypoint("tokens",other);
  auto graph = f.freeze(g.literal("x"));
  auto src = whole("x");
  auto reject = [&](std::shared_ptr<const FrozenGrammar> grammar, Input input, ParseOptions opts) {
    failed(parse_full(src,grammar,input,opts),Status::unsupported_configuration,
           FailureReason::unsupported_configuration);
  };
  Scannerless bytes{1};
  success(parse_full(src,graph,bytes,options()));
  reject(nullptr,bytes,options());
  reject(graph,Scannerless{0},options());
  reject(graph,TokenInput{},options());
  auto cfg = options();
  cfg.entrypoint = "tokens";
  reject(graph,bytes,cfg);
  std::vector<LexicalElement> tokens{{src.snapshot(),{0,1},{5,7,9},ElementClass::token}};
  success(parse_full(src,graph,TokenInput{tokens},cfg));
  cfg.entrypoint = "unknown";
  reject(graph,bytes,cfg);
  cfg = options();
  cfg.root_kind = 0;
  reject(graph,bytes,cfg);
  for (auto member : {&LanguageKey::language,&LanguageKey::version,
                      &LanguageKey::profile,&LanguageKey::revision}) {
    cfg = options();
    cfg.language.*member = "other";
    reject(graph,bytes,cfg);
  }
  GrammarBuilder unbound(key);
  auto root = unbound.declare_rule("root",{1});
  unbound.define(root,unbound.literal("x"));
  unbound.set_entrypoint("main",root);
  reject(unbound.freeze(),bytes,options());
  // Even an alternative after a matching prefix must be supported.
  for (int i=0; i<8; ++i) {
    Grammar p;
    auto& b = p.g;
    auto x = b.literal("x");
    b.register_native({{1},"hook"});
    std::vector<ExprId> later{b.optional(x),b.repeat(x),b.one_or_more(x),
      b.and_predicate(x),b.not_predicate(x),b.native({1}),b.cut(),b.token(2)};
    reject(p.freeze(b.choice({x,later.at(i)})),bytes,options());
  }
}
