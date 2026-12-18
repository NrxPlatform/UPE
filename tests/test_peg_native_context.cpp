#include "native_fixture.hpp"
using namespace fixture;
static LexedToken lex(const SourceSlice& source,const LexerState& state) {
  const auto at=state.byte_offset;
  auto next=state; ++next.byte_offset;
  const bool contextual=state.modes==std::vector<std::uint32_t>{1,2} &&
                        state.indents==std::vector<std::uint32_t>{0,4};
  const char byte=source.source().bytes()[at];
  auto kind=static_cast<TokenKind>(contextual ? 3 : 1);
  auto type=ElementClass::token;
  if (byte==' ') { kind=9; type=ElementClass::trivia; }
  if (byte=='!') { kind=8; type=ElementClass::error; }
  return {{source.snapshot(),{at,at+1},{5,7,kind},type},std::move(next)};
}
static NativeResult mutate(NativeParseContext& c) {
  CHECK(c.input_mode()==NativeInputMode::tokens);
  CHECK(c.mode()==1 && c.indent()==0 && !c.context_at(0));
  c.push_mode(2); c.push_indent(4); c.push_context(42);
  CHECK(c.mode()==2 && c.indent()==4 && c.context_at(0)==42);
  auto token=c.peek_token();
  CHECK(token && token->kind.kind==3 && token->range.begin==c.position());
  if (!c.consume_token(3)) return mismatch();
  return match();
}
static NativeResult pristine(NativeParseContext& c) {
  CHECK(c.mode()==1 && c.indent()==0 && !c.context_at(0));
  CHECK(c.consume_token(1));
  return match();
}
static NativeResult inspect(NativeParseContext& c) {
  CHECK(c.mode()==2 && c.indent()==4 && c.context_at(0)==42);
  c.pop_mode(); c.pop_indent();
  CHECK(c.mode()==1 && c.indent()==0);
  CHECK(c.consume_token(1));
  return match();
}
static NativeResult eager(NativeParseContext& c) {
  auto t=c.peek_token();
  if (t && t->type==ElementClass::trivia) CHECK(c.consume_token(t->kind.kind));
  t=c.peek_token();
  CHECK(t && c.peek_token_text()==std::optional<std::string>("x"));
  if (t->type==ElementClass::error) {
    CHECK(!c.consume_token(t->kind.kind));
    return mismatch("regular token");
  }
  return c.consume_token(1) ? match() : mismatch();
}
int main() {
  Grammar f;
  auto& g=f.g;
  g.register_native(stateful(1,"mutate",NativeInputMode::tokens),mutate);
  g.register_native(stateful(2,"pristine",NativeInputMode::tokens),pristine);
  g.register_native(stateful(3,"inspect",NativeInputMode::tokens),inspect);
  auto mut=g.native({1});
  auto original=g.native({2});
  auto check=g.native({3});
  // Lookahead must leave the contextual state pristine. A failed alternative
  // after a successful native call must also restore all of its effects.
  auto graph=f.freeze(g.seq({g.and_predicate(mut),
    g.choice({g.seq({mut,g.token(88)}),g.seq({original,mut,check})})}));
  auto r=parse_full(whole("abc"),graph,ContextualInput{lex,{1},{0}},options());
  success(r);
  CHECK(r.outcome.token_cursor==3);
  CHECK(r.tree->leaf(0).kind().kind==1 && r.tree->leaf(1).kind().kind==3 && r.tree->leaf(2).kind().kind==1);

  Grammar e;
  e.g.register_native(descriptor(1,"eager",NativeInputMode::tokens),eager);
  auto eg=e.freeze(e.g.native({1}));
  auto source=whole(" x");
  std::vector<LexicalElement> tokens{
    {source.snapshot(),{0,1},{5,7,9},ElementClass::trivia},
    {source.snapshot(),{1,2},{5,7,1},ElementClass::token}};
  auto good=parse_full(source,eg,TokenInput{tokens},options());
  success(good);
  CHECK(good.outcome.token_cursor==2 && good.tree->leaf(0).type()==ElementClass::trivia);
  tokens[1]=LexicalElement(source.snapshot(),{1,2},{5,7,8},ElementClass::error);
  auto err=parse_full(source,eg,TokenInput{tokens},options());
  failed(err,Status::no_match,FailureReason::unexpected_input);
  CHECK(err.outcome.failure->offset==1);
  failed(parse_full(source,eg,Scannerless{1},options()),
    Status::unsupported_configuration,FailureReason::unsupported_configuration);
}
