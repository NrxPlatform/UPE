#include "memo_fixture.hpp"
#include "native_fixture.hpp"
using namespace fixture;
static LexedToken lex(const SourceSlice& source,const LexerState& state) {
  auto at=state.byte_offset; auto next=state; ++next.byte_offset;
  bool whitespace=source.source().bytes()[at]==' ';
  return {{source.snapshot(),{at,at+1},{5,7,whitespace?9u:1u},
           whitespace?ElementClass::trivia:ElementClass::token},std::move(next)};
}
static NativeResult write_context(NativeParseContext& c) {
  c.push_context(42);
  return match();
}
int main() {
  Grammar f;
  auto& g=f.g;
  auto atom=g.declare_rule("atom",{23});
  g.enable_memoization(atom);
  g.define(atom,g.node(40,g.token(1)));
  auto r=g.ref(atom);
  auto graph=f.freeze(g.seq({g.token(1),g.and_predicate(r),r}));
  auto source=whole("!a b !").sub_slice({1,5});
  std::vector<LexicalElement> tokens{
    {source.snapshot(),{1,2},{5,7,1},ElementClass::token},
    {source.snapshot(),{2,3},{5,7,9},ElementClass::trivia},
    {source.snapshot(),{3,4},{5,7,1},ElementClass::token},
    {source.snapshot(),{4,5},{5,7,9},ElementClass::trivia}};
  auto cached=compare(source,graph,TokenInput{tokens});
  success(cached);
  CHECK(cached.memo.hits==1 && cached.outcome.token_cursor==4);
  CHECK(cached.tree->metrics().leaves==4 && cached.tree->leaf(1).type()==ElementClass::trivia);
  CHECK(RedNode(cached.tree).child(1).kind()==40 && RedNode(cached.tree).child(1).range().begin==2);
  // Same statically eligible rule, but contextual lexer dependencies are
  // deliberately not admitted, even if this particular lexer is simple.
  auto bypass=compare(source,graph,ContextualInput{lex,{1},{0}});
  success(bypass);
  CHECK(bypass.memo.hits==0 && bypass.memo.stores==0 && bypass.memo.context_bypasses==2);
  // Native syntactic context also disables admission conservatively.
  Grammar n;
  auto& b=n.g;
  auto d=stateful(); d.may_match_empty=true;
  b.register_native(d,write_context);
  auto nr=b.declare_rule("atom",{23}); b.define(nr,b.literal("x")); b.enable_memoization(nr);
  auto ref=b.ref(nr);
  auto ng=n.freeze(b.seq({b.native({1}),b.and_predicate(ref),ref}));
  auto c=compare(whole("x"),ng,Scannerless{1});
  success(c);
  CHECK(c.memo.context_bypasses==2 && c.memo.entries==0);
}
