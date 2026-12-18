#include "peg_fixture.hpp"
using namespace fixture;

// An independent finite-language oracle for ordered choice under sequence.
// Each of the first two groups commits to its first successful spelling.
static bool accepts(std::string_view input) {
  for (auto group : {0,1}) {
    const auto pair = group == 0 ? "ab" : "ba";
    if (input.starts_with(pair)) input.remove_prefix(2);
    else if (!input.empty()) input.remove_prefix(1);
    else return false;
  }
  return input == "a";
}

static std::shared_ptr<const FrozenGrammar> build(bool bytes) {
  Grammar f;
  auto& g = f.g;
  auto a = bytes ? g.literal("a") : g.token(1);
  auto b = bytes ? g.literal("b") : g.token(2);
  auto first = g.declare_rule("first",{31});
  auto second = g.declare_rule("second",{32});
  g.define(first,g.node(12,g.choice({g.seq({a,b}),a,b})));
  g.define(second,g.node(13,g.choice({g.seq({b,a}),b,a})));
  return f.freeze(g.seq({g.ref(first),g.ref(second),a}));
}

int main() {
  const auto bytes = build(true);
  const auto tokens = build(false);
  unsigned hits = 0;
  for (unsigned length = 0; length <= 8; ++length) {
    for (unsigned mask = 0; mask < (1u << length); ++mask) {
      std::string input(length,'a');
      for (unsigned i = 0; i < length; ++i)
        if (mask & (1u << i)) input[i] = 'b';
      auto src = whole(input);
      std::vector<LexicalElement> items;
      for (std::size_t i = 0; i < input.size(); ++i)
        items.emplace_back(src.snapshot(),ByteRange{i,i+1},
                           TokenIdentity{5,7,input[i]=='a' ? 1u : 2u},ElementClass::token);
      const auto x = parse_full(src,bytes,Scannerless{1},options());
      const auto y = parse_full(src,tokens,TokenInput{items},options());
      if (accepts(input)) {
        ++hits;
        success(x);
        success(y);
        for (const auto* result : {&x,&y}) {
          RedNode root(result->tree);
          CHECK(root.child_count() == 3 && root.child(2).is_leaf());
          CHECK(root.child(0).kind() == 12 && root.child(1).kind() == 13);
          CHECK(root.child(1).range().end == length-1);
          CHECK(root.child(0).range().end == (input.starts_with("ab") ? 2u : 1u));
        }
      } else {
        failed(x,Status::no_match,FailureReason::unexpected_input);
        failed(y,Status::no_match,FailureReason::unexpected_input);
        CHECK(x.outcome.failure->offset == y.outcome.failure->offset);
      }
    }
  }
  // Accepted spellings are aaa, baa, abaa, bbaa, abbaa.
  CHECK(hits == 5);
}
