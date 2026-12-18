#include "upe/parse_contract.hpp"
#include <atomic>
#include <limits>
#include <algorithm>
#include <utility>
namespace upe::parse {
Outcome make_outcome(Status status, std::uint64_t cursor, bool complete, std::optional<FailureDetail> failure) {
  if ((status == Status::success || status == Status::recovered) && failure)
    throw std::invalid_argument("successful result cannot have terminal failure");
  if ((status == Status::success || status == Status::recovered) && !complete)
    throw std::invalid_argument("successful result must be complete");
  if (status != Status::success && status != Status::recovered && complete)
    throw std::invalid_argument("unsuccessful result cannot be complete");
  if (status == Status::limit_exceeded && (!failure || (failure->reason != FailureReason::budget_steps && failure->reason != FailureReason::budget_events && failure->reason != FailureReason::budget_diagnostics && failure->reason != FailureReason::budget_depth && failure->reason != FailureReason::budget_recovery &&
      failure->reason != FailureReason::budget_input && failure->reason != FailureReason::budget_nodes &&
      failure->reason != FailureReason::budget_context && failure->reason != FailureReason::budget_checkpoints &&
      failure->reason != FailureReason::budget_failure_bytes && failure->reason != FailureReason::budget_time &&
      failure->reason != FailureReason::allocation_failure && failure->reason != FailureReason::budget_tree_bytes)))
    throw std::invalid_argument("resource-limit result needs a budget failure");
  if (status == Status::cancelled && (!failure || failure->reason != FailureReason::cancelled))
    throw std::invalid_argument("cancelled result requires cancellation metadata");
  if (status == Status::unsupported_configuration &&
      (!failure || failure->reason != FailureReason::unsupported_configuration))
    throw std::invalid_argument("unsupported configuration requires matching metadata");
  if (status == Status::committed_failure && (!failure || failure->reason != FailureReason::committed_choice))
    throw std::invalid_argument("committed failure requires cut metadata");
  return {status, cursor, complete, std::move(failure)};
}
namespace {
std::atomic<std::uint64_t> next_session{1};
bool fits(std::uint64_t counter, std::uint64_t limit, std::uint64_t amount) {
  return counter <= limit && amount <= limit-counter;
}
bool charge(std::uint64_t& counter, std::uint64_t limit, std::uint64_t amount = 1) {
  if (!fits(counter,limit,amount)) return false;
  counter += amount;
  return true;
}
}
bool BudgetState::charge_node() { return charge(nodes, limits.max_nodes); }
bool BudgetState::charge_tree(std::uint64_t bytes) { return charge(tree_bytes,limits.max_tree_bytes,bytes); }
bool BudgetState::charge_checkpoint(std::uint64_t bytes) {
  if (checkpoint_count==std::numeric_limits<std::uint64_t>::max() ||
      !charge(checkpoint_bytes,limits.max_checkpoint_bytes,bytes)) return false;
  ++checkpoint_count;
  return true;
}
bool BudgetState::charge_failure(std::uint64_t bytes) { return charge(failure_bytes, limits.max_failure_bytes,bytes); }
bool BudgetState::charge_step() { return charge(steps, limits.max_steps); }
bool BudgetState::charge_event() { return charge(events, limits.max_events); }
bool BudgetState::charge_diagnostic() { return charge(diagnostics, limits.max_diagnostics); }
bool BudgetState::charge_recovery() { return charge(recovery_actions, limits.max_recovery_actions); }
bool BudgetState::charge_insertion() { return charge(insertions, limits.max_insertions); }
bool BudgetState::replay(std::uint64_t work, std::uint64_t emitted, std::uint64_t extra_depth,
                         std::uint64_t constructed, std::uint64_t checkpoints, std::uint64_t failures,
                         std::uint64_t count, std::uint64_t tree) {
  if (!fits(steps,limits.max_steps,work) || !fits(events,limits.max_events,emitted) ||
      !fits(depth,limits.max_depth,extra_depth) || !fits(nodes,limits.max_nodes,constructed) ||
      !fits(checkpoint_bytes,limits.max_checkpoint_bytes,checkpoints) ||
      !fits(failure_bytes,limits.max_failure_bytes,failures) ||
      !fits(checkpoint_count,std::numeric_limits<std::uint64_t>::max(),count) ||
      !fits(tree_bytes,limits.max_tree_bytes,tree)) return false;
  steps += work; events += emitted; nodes += constructed;
  checkpoint_bytes += checkpoints; failure_bytes += failures; checkpoint_count += count; tree_bytes += tree;
  peak_depth = std::max(peak_depth,depth+extra_depth);
  return true;
}
bool BudgetState::enter_rule() {
  if (depth >= limits.max_depth) return false;
  ++depth; if (peak_depth < depth) peak_depth = depth; return true;
}
void BudgetState::exit_rule() { if (depth == 0) throw std::logic_error("rule depth underflow"); --depth; }
SessionContracts::SessionContracts(BudgetLimits limits) : generation_(next_session.fetch_add(1)) { budget_.limits = limits; }
Checkpoint SessionContracts::checkpoint() const {
  Checkpoint mark{cursor_, events_.size(), diagnostics_.size(), context_.size(), choices_.size(), generation_, {}, lexer_, {}};
  mark.choice_cuts.reserve(choices_.size());
  for (std::size_t i = 0; i < choices_.size(); ++i) {
    mark.choice_cuts.push_back(choices_[i].cut);
    if (choices_[i].cut) mark.cut_counts.emplace_back(i, choices_[i].cut_count);
  }
  return mark;
}
void SessionContracts::restore(Checkpoint mark) {
  if (mark.generation != generation_ || mark.event_mark > events_.size() || mark.diagnostic_mark > diagnostics_.size() || mark.context_mark > context_.size() || mark.choice_depth > choices_.size() || mark.choice_cuts.size() != mark.choice_depth)
    throw std::invalid_argument("invalid/foreign/stale checkpoint");
  std::size_t count = 0;
  for (std::size_t i = 0; i < mark.choice_depth; ++i) {
    if (!mark.choice_cuts[i]) continue;
    if (count >= mark.cut_counts.size() || mark.cut_counts[count].first != i || !mark.cut_counts[count].second)
      throw std::invalid_argument("invalid checkpoint cut counts");
    ++count;
  }
  if (count != mark.cut_counts.size()) throw std::invalid_argument("invalid checkpoint cut counts");
  cursor_ = mark.cursor;
  lexer_ = std::move(mark.lexer_state);
  events_.resize(mark.event_mark); diagnostics_.resize(mark.diagnostic_mark);
  context_.resize(mark.context_mark); choices_.resize(mark.choice_depth);
  for (auto& frame : choices_) frame = {};
  for (auto [i, cuts] : mark.cut_counts) choices_[i] = {true, cuts};
}
void SessionContracts::advance(std::size_t cursor) { if (cursor < cursor_) throw std::invalid_argument("cursor moved backwards without restore"); cursor_ = cursor; }
void SessionContracts::set_lexer_state(LexerState state) {
  // A parser checkpoint and lexer cursor must not silently diverge. The lexer
  // may independently look ahead; only the offset is constrained here.
  lexer_ = std::move(state);
}
void SessionContracts::record_failure(std::size_t offset, std::string expected,
                                      const std::function<void()>& poll) {
  if (expected.empty()) throw std::invalid_argument("expected token description cannot be empty");
  if (!farthest_ || offset > farthest_->byte_offset)
    farthest_ = FailureCandidate{offset, {std::move(expected)}};
  else if (offset == farthest_->byte_offset &&
           std::none_of(farthest_->expected.begin(), farthest_->expected.end(), [&](const std::string& item) {
             if (poll) poll();
             return item==expected;
           }))
    farthest_->expected.push_back(std::move(expected));
}
void SessionContracts::commit_failure(upe::Diagnostic diagnostic) {
  if (!budget_.charge_diagnostic()) throw std::length_error("diagnostic budget exceeded");
  committed_.push_back(std::move(diagnostic));
}
void SessionContracts::clear_failure_tracking() { farthest_.reset(); committed_.clear(); }
std::optional<FailureCandidate> SessionContracts::take_expectations() noexcept {
  return std::exchange(farthest_, std::nullopt);
}
void SessionContracts::restore_expectations(std::optional<FailureCandidate> saved) noexcept {
  farthest_ = std::move(saved);
}
void SessionContracts::emit(upe::CstEvent event) {
  if (!budget_.charge_event()) throw std::length_error("event budget exceeded");
  events_.push_back(event);
}
void SessionContracts::diagnose(upe::Diagnostic diagnostic) {
  if (!budget_.charge_diagnostic()) throw std::length_error("diagnostic budget exceeded");
  diagnostics_.push_back(std::move(diagnostic));
}
void SessionContracts::push_context(std::uint64_t value) { context_.push_back(value); }
void SessionContracts::begin_choice() { choices_.push_back({}); }
void SessionContracts::commit_choice() {
  if (choices_.empty()) throw std::logic_error("cut requires choice");
  auto& frame = choices_.back();
  if (frame.cut_count == std::numeric_limits<std::uint64_t>::max())
    throw std::overflow_error("cut count overflow");
  ++frame.cut_count;
  frame.cut = true;
}
std::uint64_t SessionContracts::current_choice_cut_count() const noexcept {
  return choices_.empty() ? 0 : choices_.back().cut_count;
}
bool SessionContracts::current_choice_committed() const { return !choices_.empty() && choices_.back().cut; }
void SessionContracts::end_choice() { if (choices_.empty()) throw std::logic_error("choice underflow"); choices_.pop_back(); }
bool SessionContracts::step() { return budget_.charge_step(); }
bool SessionContracts::enter_rule() { return budget_.enter_rule(); }
void SessionContracts::exit_rule() { budget_.exit_rule(); }
} // namespace upe::parse
