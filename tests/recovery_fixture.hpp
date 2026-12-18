#pragma once
#include "peg_fixture.hpp"
namespace fixture {
inline RecoveryProfile byte_recovery(std::string sync = ";", TokenKind missing = 0) {
  RecoveryProfile p;
  p.error_node_kind = 80;
  p.sync_bytes = std::move(sync);
  p.missing_kind = missing;
  return p;
}
inline RecoveryProfile token_recovery(std::vector<std::uint32_t> sync, TokenKind missing = 0) {
  auto p = byte_recovery("",missing);
  p.mode = RecoveryMode::tokens;
  p.sync_tokens = std::move(sync);
  return p;
}
inline void recovered(const ParseResult& r, std::size_t count = 1) {
  CHECK(r.outcome.status == Status::recovered && r.outcome.complete && !r.outcome.failure);
  CHECK(r.tree && r.tree->reconstruct() == r.input.bytes());
  CHECK(r.diagnostics.size() == count && r.budget.depth == 0);
  CHECK(r.consumed.begin == r.input.range().begin && r.consumed.end == r.input.range().end);
  for (const auto& d : r.diagnostics) {
    CHECK(d.code == "PEG-003" && d.severity == Severity::error && d.recovery);
    CHECK(d.primary.source == r.input.snapshot());
    CHECK(d.primary.range.begin >= r.input.range().begin && d.primary.range.end <= r.input.range().end);
    CHECK(d.recovery->failure_offset >= r.input.range().begin &&
          d.recovery->failure_offset <= r.input.range().end);
  }
}
}
