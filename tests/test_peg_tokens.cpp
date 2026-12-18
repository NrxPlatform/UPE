#include "peg_fixture.hpp"
using namespace fixture;

int main() {
  Grammar f;
  auto& g = f.g;
  auto a = g.token(1);
  auto fail = g.seq({a,g.token(42)});
  auto ok = g.seq({a,g.token(2),g.eof()});
  auto graph = f.freeze(g.choice({fail,ok}));
  auto src = whole("@ ab  c #").sub_slice({1,8});
  auto make = [&](ByteRange range, unsigned kind, ElementClass type) {
    return LexicalElement(src.snapshot(),range,{5,7,kind},type);
  };
  using enum ElementClass;
  std::vector<LexicalElement> items{
    make({1,2},9,trivia), make({2,4},1,token), make({4,6},9,trivia),
    make({6,7},2,token), make({7,8},9,trivia)
  };
  auto r = parse_full(src,graph,TokenInput{items},options());
  success(r);
  CHECK(r.outcome.token_cursor == 5 && r.consumed.end == 8);
  CHECK(r.tree->metrics().leaves == 5 && r.tree->leaf_range(1).end == 4);
  CHECK(r.budget.events == 10);
  auto invalid = [&](std::vector<LexicalElement> stream) {
    failed(parse_full(src,graph,TokenInput{stream},options()),
           Status::unsupported_configuration,FailureReason::unsupported_configuration);
  };
  auto bad = items;
  bad.pop_back();
  invalid(bad);
  bad = items;
  bad[1] = make({3,4},1,token);
  invalid(bad);
  bad[1] = make({1,4},1,token);
  invalid(bad);
  bad[1] = make({2,2},1,missing);
  invalid(bad);
  bad[1] = {whole("@ ab  c #",8).snapshot(),{2,4},{5,7,1},token};
  invalid(bad);
  for (auto identity : {TokenIdentity{5,8,1},TokenIdentity{4,7,1},TokenIdentity{5,7,0}}) {
    bad[1] = {src.snapshot(),{2,4},identity,token};
    invalid(bad);
  }
  items[3] = make({6,7},2,error);
  auto mismatch = parse_full(src,graph,TokenInput{items},options());
  failed(mismatch,Status::no_match,FailureReason::unexpected_input);
  CHECK(mismatch.outcome.failure->offset == 6);
  CHECK(mismatch.diagnostics.front().message == "expected token 42 or token 2");
  items.clear();
  CHECK(r.tree->reconstruct() == " ab  c ");
  Grammar blank;
  auto eof = blank.freeze(blank.g.eof());
  success(parse_full(whole(""),eof,TokenInput{},options()));
  items.push_back(make({1,2},9,trivia));
  success(parse_full(src.sub_slice({0,1}),eof,TokenInput{items},options()));
}
