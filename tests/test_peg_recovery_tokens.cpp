#include "recovery_fixture.hpp"
using namespace fixture;
static LexedToken lex(const SourceSlice& source, const LexerState& state) {
  auto next=state;
  auto at=state.byte_offset;
  ++next.byte_offset;
  const unsigned char c=source.source().bytes()[at];
  TokenKind kind=99;
  ElementClass type=ElementClass::token;
  if (c=='x' && state.modes==std::vector<std::uint32_t>{1}) {
    kind=4; next.modes.push_back(2);
  } else if (c==' ' && state.modes==std::vector<std::uint32_t>{1,2}) {
    kind=9; type=ElementClass::trivia; next.indents.push_back(4);
  } else if (c==255) {
    kind=7; type=ElementClass::error;
  } else if (c==';' && state.modes==std::vector<std::uint32_t>{1,2} &&
             state.indents==std::vector<std::uint32_t>{0,4}) {
    kind=2; next.modes.pop_back(); next.indents.pop_back();
  } else if (c=='b' && state.modes==std::vector<std::uint32_t>{1} &&
             state.indents==std::vector<std::uint32_t>{0}) {
    kind=3;
  }
  return {{source.snapshot(),{at,at+1},{5,7,kind},type},std::move(next)};
}
int main() {
  Grammar f;
  auto& g=f.g;
  auto body=g.recover(g.token(1),token_recovery({2},1));
  auto graph=f.freeze(g.seq({body,g.token(2),g.token(3)}));
  auto source=whole(std::string("!x \xFF;b!",7)).sub_slice({1,6});
  std::vector<LexicalElement> elements{
    {source.snapshot(),{1,2},{5,7,4},ElementClass::token},
    {source.snapshot(),{2,3},{5,7,9},ElementClass::trivia},
    {source.snapshot(),{3,4},{5,7,7},ElementClass::error},
    {source.snapshot(),{4,5},{5,7,2},ElementClass::token},
    {source.snapshot(),{5,6},{5,7,3},ElementClass::token}};
  auto eager=parse_full(source,graph,TokenInput{elements},options());
  auto contextual=parse_full(source,graph,ContextualInput{lex,{1},{0}},options());
  for (const auto* r : {&eager,&contextual}) {
    recovered(*r);
    CHECK(r->outcome.token_cursor==5 && r->tree->metrics().leaves==6);
    CHECK(r->tree->leaf(0).type()==ElementClass::error && r->tree->leaf(0).kind().kind==4);
    CHECK(r->tree->leaf(1).type()==ElementClass::trivia);
    CHECK(r->tree->leaf(2).type()==ElementClass::error && r->tree->leaf(2).kind().kind==7);
    CHECK(r->tree->leaf(3).synthetic() && r->tree->leaf(3).range().begin==4);
    CHECK(r->tree->leaf(4).type()==ElementClass::token && r->tree->leaf(4).kind().kind==2);
    CHECK(r->diagnostics[0].primary.range.begin==1 && r->diagnostics[0].primary.range.end==4);
  }
  // Existing lexical errors never match regular terminals, even with recovery
  // enabled unless a boundary explicitly permits their retention.
  Grammar bare;
  auto bare_graph=bare.freeze(bare.g.token(4));
  failed(parse_full(source,bare_graph,TokenInput{elements},options()),Status::no_match,FailureReason::unexpected_input);
  failed(parse_full(source,graph,Scannerless{1},options()),Status::unsupported_configuration,FailureReason::unsupported_configuration);
  // Wrong mode rejected even if the wrapped operand is EOF (adapter-neutral).
  Grammar wrong;
  auto wrong_graph=wrong.freeze(wrong.g.recover(wrong.g.eof(),byte_recovery("",2)));
  failed(parse_full(source,wrong_graph,TokenInput{elements},options()),
    Status::unsupported_configuration,FailureReason::unsupported_configuration);
  // Contextual lexer changes inside a discarded recovery alternative roll
  // back before the clean eager-style recognition of that same source.
  Grammar alternative;
  auto& h=alternative.g;
  auto repair=h.seq({h.recover(h.token(1),token_recovery({2},1)),h.token(88)});
  auto fallback=h.seq({h.token(4),h.recover(h.token(7),token_recovery({2})),h.token(2),h.token(3)});
  auto alts=alternative.freeze(h.choice({repair,fallback}));
  auto r=parse_full(source,alts,ContextualInput{lex,{1},{0}},options());
  recovered(r);
  CHECK(r.tree->leaf(0).type()==ElementClass::token && r.diagnostics[0].primary.range.begin==2);
  CHECK(r.budget.diagnostics==2 && r.budget.insertions==1);
}
