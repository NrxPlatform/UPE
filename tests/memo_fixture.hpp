#pragma once
#include "recovery_fixture.hpp"
#include "upe/syntax_dump.hpp"
#include <sstream>
namespace fixture {
inline ParseOptions memo_options() { auto o=options(); o.memo.enabled=true; return o; }
inline void equal_range(ByteRange a,ByteRange b) { CHECK(a.begin==b.begin && a.end==b.end); }
inline void equivalent_observable(const ParseResult& a,const ParseResult& b) {
  CHECK(a.outcome.status==b.outcome.status && a.outcome.complete==b.outcome.complete &&
        a.outcome.token_cursor==b.outcome.token_cursor);
  equal_range(a.consumed,b.consumed);
  CHECK(bool(a.outcome.failure)==bool(b.outcome.failure));
  if (a.outcome.failure) {
    CHECK(a.outcome.failure->reason==b.outcome.failure->reason);
    CHECK(a.outcome.failure->offset==b.outcome.failure->offset);
    CHECK(a.outcome.failure->message==b.outcome.failure->message);
  }
  CHECK(bool(a.tree)==bool(b.tree));
  if (a.tree) {
    CHECK(a.tree->reconstruct()==b.tree->reconstruct() && a.tree->metrics().leaves==b.tree->metrics().leaves);
    CHECK(a.tree->snapshot()==b.tree->snapshot());
    std::ostringstream x,y;
    dump_tree(x,RedNode(a.tree)); dump_tree(y,RedNode(b.tree));
    CHECK(x.str()==y.str());
  }
  CHECK(a.diagnostics.size()==b.diagnostics.size());
  for (std::size_t i=0;i<a.diagnostics.size();++i) {
    const auto& x=a.diagnostics[i]; const auto& y=b.diagnostics[i];
    CHECK(x.code==y.code && x.severity==y.severity && x.message==y.message &&
          x.primary.source==y.primary.source && x.related.size()==y.related.size());
    equal_range(x.primary.range,y.primary.range);
    CHECK(bool(x.recovery)==bool(y.recovery));
    if (x.recovery) {
      CHECK(x.recovery->failure_offset==y.recovery->failure_offset &&
            x.recovery->inserted_kind==y.recovery->inserted_kind &&
            x.recovery->committed_failure==y.recovery->committed_failure &&
            x.recovery->expected==y.recovery->expected);
      equal_range(x.recovery->skipped,y.recovery->skipped);
    }
  }
}
inline void equivalent(const ParseResult& a,const ParseResult& b) {
  equivalent_observable(a,b);
  CHECK(a.budget.steps==b.budget.steps && a.budget.events==b.budget.events &&
        a.budget.diagnostics==b.budget.diagnostics &&
        a.budget.depth==b.budget.depth && a.budget.peak_depth==b.budget.peak_depth &&
        a.budget.recovery_actions==b.budget.recovery_actions && a.budget.insertions==b.budget.insertions &&
        a.budget.nodes==b.budget.nodes && a.budget.checkpoint_bytes==b.budget.checkpoint_bytes &&
        a.budget.checkpoint_count==b.budget.checkpoint_count && a.budget.failure_bytes==b.budget.failure_bytes && a.budget.tree_bytes==b.budget.tree_bytes);
}
inline ParseResult compare(SourceSlice source,std::shared_ptr<const FrozenGrammar> grammar,
                           Input input, ParseOptions enabled=memo_options()) {
  auto disabled=enabled; disabled.memo.enabled=false;
  auto plain=parse_full(source,grammar,input,disabled);
  auto cached=parse_full(source,grammar,input,enabled);
  equivalent(plain,cached);
  CHECK(plain.memo.hits==0 && plain.memo.stores==0 && plain.memo.entries==0);
  return cached;
}
}
