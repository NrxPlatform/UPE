#pragma once
#include "upe/cst.hpp"
#include "upe/diagnostics.hpp"
#include <cstdint>
#include <functional>
#include <stdexcept>
#include <optional>
#include <string>
#include <vector>
#include <utility>
namespace upe::parse {
enum class Status { success, recovered, no_match, committed_failure, limit_exceeded, cancelled, internal_error, unsupported_configuration };
enum class FailureReason { none, unexpected_input, committed_choice, budget_steps, budget_events, budget_diagnostics, budget_depth, cancelled, unsupported_configuration, internal_error, budget_recovery, budget_input, budget_nodes, budget_context, budget_checkpoints, budget_failure_bytes, budget_time, allocation_failure, budget_tree_bytes };
struct FailureDetail {
  FailureReason reason{FailureReason::none};
  std::size_t offset{};
  std::string message;
};
struct Outcome {
  Status status{Status::no_match};
  std::uint64_t token_cursor{};
  bool complete{};
  std::optional<FailureDetail> failure;
};
// A status is a terminal result, not a speculative parser return value.
Outcome make_outcome(Status status, std::uint64_t token_cursor, bool complete,
                     std::optional<FailureDetail> failure = {});
// Owned lexer state: implementations may use these stacks for modes/indentation;
// any future external lexer must provide equivalent snapshot/restore semantics.
struct LexerState {
  std::size_t byte_offset{};
  std::vector<std::uint32_t> modes;
  std::vector<std::uint32_t> indents;
  bool operator==(const LexerState&) const = default;
};
struct FailureCandidate {
  std::size_t byte_offset{};
  std::vector<std::string> expected;
};
struct BudgetLimits {
  std::uint64_t max_steps{1'000'000}, max_events{1'000'000}, max_diagnostics{10'000}, max_depth{1'024};
  std::uint64_t max_recovery_actions{10'000}, max_insertions{1'000};
  std::uint64_t max_input_bytes{64*1024*1024}, max_nodes{1'000'000};
  std::uint64_t max_context_entries{4096}; // combined lexical stacks and native context
  std::uint64_t max_checkpoint_bytes{512*1024*1024}; // cumulative logical checkpoint payload
  std::uint64_t max_failure_bytes{8*1024*1024}; // cumulative candidate + diagnostic payload
  std::uint64_t max_time_ms{}; // zero disables cooperative elapsed-time limit
  std::uint64_t max_tree_bytes{256*1024*1024}; // cumulative accounted syntax/event payload
};
struct BudgetState {
  BudgetLimits limits;
  std::uint64_t steps{}, events{}, diagnostics{}, depth{}, peak_depth{}, recovery_actions{}, insertions{};
  std::uint64_t nodes{}, checkpoint_bytes{}, failure_bytes{}, checkpoint_count{}, tree_bytes{};
  bool charge_node();
  bool charge_tree(std::uint64_t bytes);
  bool charge_checkpoint(std::uint64_t bytes);
  bool charge_failure(std::uint64_t bytes);
  bool charge_step();
  bool charge_event();
  bool charge_diagnostic();
  bool charge_recovery();
  bool charge_insertion();
  // Replay equivalent logical work atomically if all budgets permit it.
  bool replay(std::uint64_t steps, std::uint64_t events, std::uint64_t extra_depth,
              std::uint64_t nodes = 0, std::uint64_t checkpoints = 0, std::uint64_t failures = 0, std::uint64_t count = 0, std::uint64_t tree = 0);
  bool enter_rule();
  void exit_rule();
};
struct Checkpoint {
  std::size_t cursor{}, event_mark{}, diagnostic_mark{}, context_mark{}, choice_depth{};
  std::uint64_t generation{};
  std::vector<bool> choice_cuts;
  LexerState lexer_state;
  // Sparse revision data for choices that have reached a cut.
  std::vector<std::pair<std::size_t,std::uint64_t>> cut_counts;
};
struct ChoiceFrame { bool cut{}; std::uint64_t cut_count{}; };
// Cursor and contextual state are deliberately local to a session; the PEG executor uses a separate structured event sink.
class SessionContracts final {
public:
  explicit SessionContracts(BudgetLimits limits = {});
  SessionContracts(const SessionContracts&) = delete;
  SessionContracts& operator=(const SessionContracts&) = delete;
  Checkpoint checkpoint() const;
  void restore(Checkpoint mark); // rollback only speculative state; budget charges never refunded
  void advance(std::size_t cursor);
  const LexerState& lexer_state() const noexcept { return lexer_; }
  void set_lexer_state(LexerState state);
  void set_byte_offset(std::size_t offset) noexcept { lexer_.byte_offset = offset; }
  // Farthest speculative expectations survive rollback but are NOT diagnostics.
  void record_failure(std::size_t byte_offset, std::string expected,
                      const std::function<void()>& poll = {});
  const std::optional<FailureCandidate>& farthest_failure() const noexcept { return farthest_; }
  // Report a committed failure separately; this record survives speculative restore.
  void commit_failure(upe::Diagnostic diagnostic);
  const std::vector<upe::Diagnostic>& committed_diagnostics() const noexcept { return committed_; }
  // Explicit reset for a fresh parse/recovery boundary.
  void clear_failure_tracking();
  // Predicate-local expectations can be moved aside without touching committed diagnostics.
  std::optional<FailureCandidate> take_expectations() noexcept;
  void restore_expectations(std::optional<FailureCandidate> saved) noexcept;
  std::size_t cursor() const noexcept { return cursor_; }
  void emit(upe::CstEvent event);
  void diagnose(upe::Diagnostic diagnostic);
  void push_context(std::uint64_t value);
  void begin_choice();
  void commit_choice(); // PEG cut: nearest dynamically enclosing choice
  bool current_choice_committed() const;
  std::uint64_t current_choice_cut_count() const noexcept;
  std::size_t choice_depth() const noexcept { return choices_.size(); }
  void end_choice();
  const std::vector<std::uint64_t>& context() const noexcept { return context_; }
  const std::vector<upe::CstEvent>& events() const noexcept { return events_; }
  const std::vector<upe::Diagnostic>& diagnostics() const noexcept { return diagnostics_; }
  const BudgetState& budget() const noexcept { return budget_; }
  bool step();
  bool charge_event() { return budget_.charge_event(); }
  bool charge_recovery() { return budget_.charge_recovery(); }
  bool charge_insertion() { return budget_.charge_insertion(); }
  bool charge_node() { return budget_.charge_node(); }
  bool charge_tree(std::uint64_t bytes) { return budget_.charge_tree(bytes); }
  bool charge_checkpoint(std::uint64_t bytes) { return budget_.charge_checkpoint(bytes); }
  bool charge_failure(std::uint64_t bytes) { return budget_.charge_failure(bytes); }
  bool replay(std::uint64_t steps, std::uint64_t events, std::uint64_t extra_depth,
              std::uint64_t nodes = 0, std::uint64_t checkpoints = 0, std::uint64_t failures = 0,
              std::uint64_t count = 0, std::uint64_t tree = 0) {
    return budget_.replay(steps,events,extra_depth,nodes,checkpoints,failures,count,tree);
  }
  bool enter_rule();
  void exit_rule();
private:
  std::uint64_t generation_{};
  std::size_t cursor_{};
  std::vector<upe::CstEvent> events_;
  std::vector<upe::Diagnostic> diagnostics_;
  std::vector<std::uint64_t> context_;
  std::vector<ChoiceFrame> choices_;
  LexerState lexer_;
  std::optional<FailureCandidate> farthest_;
  std::vector<upe::Diagnostic> committed_;
  BudgetState budget_;
};
} // namespace upe::parse
