#include "peg_fixture.hpp"
using namespace fixture;

static LexedToken lex(const SourceSlice& source,const LexerState& current) {
  const auto at=current.byte_offset;
  CHECK(at>=source.range().begin && at<source.range().end);
  auto next=current;
  ++next.byte_offset;
  const auto c=source.source().bytes()[at];
  TokenKind kind=99;
  auto type=ElementClass::token;
  if (c==' ') {
    type=ElementClass::trivia;
    kind=9;
    next.indents.push_back(4);
  } else if (c=='a' && current.modes==std::vector<std::uint32_t>{1} &&
             current.indents==std::vector<std::uint32_t>{0,4}) {
    kind=1;
    next.modes.push_back(2);
    next.indents.push_back(8);
  } else if (c=='b' && current.modes==std::vector<std::uint32_t>{1,2} &&
             current.indents==std::vector<std::uint32_t>{0,4,8}) {
    kind=2;
    next.modes.pop_back();
    next.indents.pop_back();
  } else if (c=='!') {
    type=ElementClass::error;
  }
  return {{source.snapshot(),{at,at+1},{5,7,kind},type},std::move(next)};
}
static LexedToken malformed(const SourceSlice& source,const LexerState& state) {
  auto v=lex(source,state);
  v.next_state.byte_offset=state.byte_offset; // claims no progress
  return v;
}
static LexedToken foreign(const SourceSlice& source,const LexerState& state) {
  auto v=lex(source,state);
  v.element=LexicalElement(SourceSnapshot::create(std::string(source.source().bytes())),
                           v.element.range(),v.element.kind(),v.element.type());
  return v;
}
static LexedToken throwing(const SourceSlice&,const LexerState&) {
  throw std::runtime_error("lexer failed");
}
static LexedToken foreign_exception(const SourceSlice&,const LexerState&) { throw 1; }
int main() {
  Grammar f;
  auto& g=f.g;
  auto a=g.token(1);
  auto b=g.token(2);
  auto pair=g.node(50,g.seq({a,b}));
  auto first=g.seq({a,g.token(99)});
  auto second=g.seq({g.and_predicate(pair),g.not_predicate(first),pair});
  auto grammar=f.freeze(g.choice({first,second}));
  auto source=whole("@ ab #").sub_slice({1,5});
  ContextualInput input{lex,{1},{0}};
  auto good=parse_full(source,grammar,input,options());
  success(good);
  CHECK(good.outcome.token_cursor==4 && good.tree->metrics().leaves==4);
  CHECK(RedNode(good.tree).child_count()==2 && RedNode(good.tree).child(0).kind()==50);
  CHECK(good.tree->leaf_range(0).begin==1 && good.tree->leaf_range(3).end==5);
  CHECK(good.budget.events>good.tree->metrics().leaves+4);
  CHECK(input.initial_modes==std::vector<std::uint32_t>{1});
  CHECK(input.initial_indents==std::vector<std::uint32_t>{0});
  success(parse_full(source,grammar,input,options()));
  failed(parse_full(source,grammar,ContextualInput{},options()),
         Status::unsupported_configuration,FailureReason::unsupported_configuration);
  for (auto callback : {malformed,foreign,throwing,foreign_exception}) {
    input.next=callback;
    failed(parse_full(source,grammar,input,options()),Status::internal_error,FailureReason::internal_error);
  }
  // A callback cannot return a token crossing the selected slice.
  auto beyond=[](const SourceSlice& slice,const LexerState& state)->LexedToken {
    auto token=lex(slice,state);
    token.element=LexicalElement(slice.snapshot(),{state.byte_offset,slice.range().end+1},
          token.element.kind(),token.element.type());
    token.next_state.byte_offset=slice.range().end+1;
    return token;
  };
  input.next=beyond;
  failed(parse_full(source,grammar,input,options()),Status::internal_error,FailureReason::internal_error);
  input.next=lex;
  auto cfg=options();
  cfg.limits.max_steps=good.budget.steps-1;
  failed(parse_full(source,grammar,input,cfg),Status::limit_exceeded,FailureReason::budget_steps);
}
