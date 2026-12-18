#pragma once
#include "check.hpp"
#include "upe/peg.hpp"
#include <utility>

namespace fixture {
using namespace upe;
using namespace upe::grammar;
using namespace upe::parse;
inline const LanguageKey key{"synthetic","1","full","r1"};
inline ParseOptions options() { return {key,"main",100,{}}; }
inline SourceSlice whole(std::string bytes, std::uint64_t revision = 7) {
  auto src = SourceSnapshot::create(std::move(bytes),"fixture",revision);
  return {src,{0,src->size()}};
}
struct Grammar {
  GrammarBuilder g{key};
  RuleHandle root = g.declare_rule("root",{22});
  Grammar() { g.set_token_namespace({5,7}); }
  std::shared_ptr<const FrozenGrammar> freeze(ExprId expr) {
    g.define(root,expr);
    g.set_entrypoint("main",root);
    return g.freeze();
  }
};
inline void failed(const ParseResult& r, Status status, FailureReason reason) {
  CHECK(r.outcome.status == status && !r.outcome.complete && r.outcome.failure);
  CHECK(r.outcome.failure->reason == reason && !r.tree && r.outcome.token_cursor == 0);
  CHECK(r.consumed.begin == r.input.range().begin && r.consumed.end == r.consumed.begin);
  CHECK(r.budget.depth == 0);
  if (status != Status::no_match && status != Status::committed_failure) CHECK(r.diagnostics.empty());
}
inline void success(const ParseResult& r) {
  CHECK(r.outcome.status == Status::success && r.outcome.complete && !r.outcome.failure);
  CHECK(r.tree && r.tree->reconstruct() == r.input.bytes() && r.diagnostics.empty());
  CHECK(r.consumed.begin == r.input.range().begin && r.consumed.end == r.input.range().end);
  CHECK(r.budget.depth == 0);
}
}
