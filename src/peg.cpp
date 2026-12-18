#include "upe/peg.hpp"
#include <algorithm>
#include <unordered_set>
#include <set>
#include <utility>

namespace upe::parse {
namespace {
using Kind = grammar::ExpressionKind;
using grammar::ExprId;
using grammar::Expression;
using grammar::FrozenGrammar;

// Ordinary mismatches travel back through the PEG frames. Configuration and
// resource failures abort the session and can never select another branch.
struct Stop {
  Status status;
  FailureReason reason;
  ByteOffset at;
  const char* message;
};

class Interpreter {
  enum class Match { yes, no, committed };
  struct Transaction {
    Checkpoint session;
    BuilderCheckpoint events;
    std::size_t leaf_count;
  };
  struct Frame {
    ExprId id;
    Transaction mark;
    std::uint64_t entry_cut_count{};
    std::size_t next{};
    std::uint64_t repetitions{};
    ByteOffset iteration_start{};
    std::optional<FailureCandidate> saved_expectations;
    std::optional<std::pair<std::uint32_t,ByteOffset>> active_ref;
    bool recovery_enabled{};
  };
  const SourceSlice& source_;
  const FrozenGrammar& graph_;
  Input input_;
  SessionContracts session_;
  CstEventBuilder events_;
  std::vector<LexicalElement> leaves_;
  std::vector<Frame> frames_;
  std::set<std::pair<std::uint32_t,ByteOffset>> active_refs_;
  std::optional<FailureCandidate> last_failure_;
  // Outermost dynamic choice newly committed on the current failed path.
  // It survives rollback so a recovery boundary cannot silently uncut a caller.
  std::optional<std::size_t> failure_cut_depth_;
  std::size_t probe_depth_{};
  bool recover_errors_{};


  Transaction checkpoint() {
    return {session_.checkpoint(), events_.checkpoint(), leaves_.size()};
  }
  void rollback(Transaction mark) {
    events_.rollback(mark.events);
    leaves_.erase(leaves_.begin() + mark.leaf_count, leaves_.end());
    session_.restore(std::move(mark.session));
  }
  void commit(const Transaction& mark) { events_.commit(mark.events); }


  ByteOffset offset() const { return session_.lexer_state().byte_offset; }
  void position(ByteOffset at) {
    auto state = session_.lexer_state();
    state.byte_offset = static_cast<std::size_t>(at);
    session_.set_lexer_state(std::move(state));
  }
  [[noreturn]] void unsupported(const char* message) const {
    throw Stop{Status::unsupported_configuration, FailureReason::unsupported_configuration,
               offset(), message};
  }
  [[noreturn]] void limit(FailureReason reason, const char* message) const {
    throw Stop{Status::limit_exceeded, reason, offset(), message};
  }
  [[noreturn]] void invariant(const char* message) const {
    throw Stop{Status::internal_error, FailureReason::internal_error, offset(), message};
  }
  void step() {
    if (!session_.step()) limit(FailureReason::budget_steps, "PEG work limit");
  }
  void event() {
    if (!session_.charge_event()) limit(FailureReason::budget_events, "CST event limit");
  }
  ExprId definition(grammar::RuleId rule) const {
    return graph_.rule_definitions().at(rule.value);
  }
  const Expression& expression(ExprId id) const { return graph_.expressions().at(id.value); }

  bool physical_element(const LexicalElement& leaf, ByteOffset start) const {
    const auto key = leaf.kind();
    const auto ns = graph_.token_namespace();
    const auto range = leaf.range();
    return leaf.snapshot() == source_.snapshot() && range.begin == start &&
           range.end > start && range.end <= source_.range().end &&
           key.language == ns.language && key.revision == ns.revision && key.kind &&
           (leaf.type() == ElementClass::token || leaf.type() == ElementClass::trivia ||
            leaf.type() == ElementClass::error);
  }
  void validate_input() {
    const auto ns = graph_.token_namespace();
    if (!ns.language || !ns.revision) unsupported("missing frozen token namespace");
    if (const auto* scanner = std::get_if<Scannerless>(&input_)) {
      if (!scanner->literal_kind) unsupported("missing literal token kind");
      return;
    }
    if (const auto* lexer = std::get_if<ContextualInput>(&input_)) {
      if (!lexer->next) unsupported("missing contextual lexer");
      session_.set_lexer_state({static_cast<std::size_t>(offset()),
                               lexer->initial_modes, lexer->initial_indents});
      return;
    }
    auto next = offset();
    for (const auto& leaf : std::get<TokenInput>(input_).elements) {
      step();
      if (!physical_element(leaf, next)) unsupported("invalid token coverage or identity");
      next = leaf.range().end;
    }
    if (next != source_.range().end) unsupported("incomplete token coverage");
  }

  // Check all reachable expressions, including untried alternatives. Other
  // entrypoints may legitimately require different adapters or later stages.
  ExprId select(const ParseOptions& options) {
    if (options.language != graph_.language() || !options.root_kind)
      unsupported("incompatible language key or missing root kind");
    auto entry = graph_.entrypoints().find(options.entrypoint);
    if (entry == graph_.entrypoints().end()) unsupported("unknown entrypoint");
    const auto root = definition(entry->second);
    std::unordered_set<std::uint32_t> seen;
    std::vector<ExprId> pending;
    auto visit = [&](ExprId id) {
      step();
      if (seen.insert(id.value).second) pending.push_back(id);
    };
    visit(root);
    while (!pending.empty()) {
      const auto& e = expression(pending.back());
      pending.pop_back();
      switch (e.kind) {
        case Kind::token:
          if (std::holds_alternative<Scannerless>(input_)) unsupported("token needs token input");
          break;
        case Kind::literal:
          if (!std::holds_alternative<Scannerless>(input_)) unsupported("literal needs byte input");
          break;
        case Kind::reference: visit(definition(e.reference.id)); break;
        case Kind::recovery:
          if ((e.recovery.mode == grammar::RecoveryMode::bytes) !=
              std::holds_alternative<Scannerless>(input_))
            unsupported("recovery profile incompatible with input adapter");
          break;
        case Kind::sequence: case Kind::ordered_choice: case Kind::node: case Kind::eof:
        case Kind::optional: case Kind::repeat: case Kind::one_or_more: case Kind::bounded_repeat:
        case Kind::and_predicate: case Kind::not_predicate: case Kind::cut: break;
        default: unsupported("operator unavailable in S2.3");
      }
      for (auto id : e.operands) visit(id);
    }
    return root;
  }

  void append(const LexicalElement& leaf) {
    event();
    events_.leaf(leaves_.size());
    leaves_.push_back(leaf);
    position(leaf.range().end);
  }
  // Scan without committing a candidate. Any mode/indent changes from a
  // candidate are applied only when that physical element is consumed.
  std::optional<LexedToken> peek() {
    if (offset() == source_.range().end) return std::nullopt;
    if (const auto* eager = std::get_if<TokenInput>(&input_)) {
      const auto& leaf = eager->elements[session_.cursor()];
      auto state = session_.lexer_state();
      state.byte_offset = static_cast<std::size_t>(leaf.range().end);
      return LexedToken{leaf, std::move(state)};
    }
    if (const auto* lexer = std::get_if<ContextualInput>(&input_)) {
      step();
      auto lexed = lexer->next(source_, session_.lexer_state());
      if (!physical_element(lexed.element, offset()) ||
          lexed.next_state.byte_offset != lexed.element.range().end)
        invariant("contextual lexer violated physical token contract");
      return lexed;
    }
    return std::nullopt;
  }
  void consume(LexedToken token) {
    append(token.element);
    session_.set_lexer_state(std::move(token.next_state));
    session_.advance(session_.cursor() + 1);
  }
  std::optional<LexedToken> next_significant() {
    auto token = peek();
    while (token && token->element.type() == ElementClass::trivia) {
      step();
      consume(std::move(*token));
      token = peek();
    }
    return token;
  }
  bool miss(std::string expected) {
    failure_cut_depth_.reset();
    last_failure_ = FailureCandidate{static_cast<std::size_t>(offset()), {expected}};
    session_.record_failure(offset(), std::move(expected));
    return false;
  }
  bool eof() {
    if (!std::holds_alternative<Scannerless>(input_)) (void)next_significant();
    return offset() == source_.range().end || miss("end of input");
  }
  bool terminal(const Expression& e) {
    if (e.kind == Kind::eof) return eof();
    if (e.kind == Kind::token) {
      auto token = next_significant();
      if (!token || token->element.type() != ElementClass::token ||
          token->element.kind().kind != e.kind_id)
        return miss("token " + std::to_string(e.kind_id));
      consume(std::move(*token));
      return true;
    }
    const auto end = source_.range().end;
    const auto begin = offset();
    if (e.bytes.size() > end - begin) return miss("literal");
    const ByteRange range{begin, begin + e.bytes.size()};
    const auto bytes = source_.source().view(range);
    for (std::size_t i = 0; i < bytes.size(); ++i) {
      step();
      if (bytes[i] != e.bytes[i]) return miss("literal");
    }
    const auto ns = graph_.token_namespace();
    append({source_.snapshot(), range,
            {ns.language, ns.revision, std::get<Scannerless>(input_).literal_kind},
            ElementClass::token});
    return true;
  }

  void mark_failed_cut() {
    const auto depth = session_.choice_depth();
    if (!failure_cut_depth_ || depth < *failure_cut_depth_) failure_cut_depth_ = depth;
  }

  void recovery_action() {
    step();
    if (!session_.charge_recovery())
      limit(FailureReason::budget_recovery, "recovery action limit");
  }

  // Called with the failed operand fully rolled back to boundary entry.
  // Synchronization never consumes the significant delimiter, and EOF is an
  // implicit delimiter. Every skip charges physical bytes/elements and work.
  bool recover_at(const grammar::RecoveryProfile& profile,
                  const FailureCandidate& failure, bool committed) {
    recovery_action(); // attempted boundaries count even when no repair is possible
    const auto begin = offset();
    const auto ns = graph_.token_namespace();
    std::uint64_t skipped_tokens = 0;
    bool opened = false;
    auto open = [&] {
      if (!opened) { event(); events_.start_error(profile.error_node_kind); opened = true; }
    };
    const bool bytes = profile.mode == grammar::RecoveryMode::bytes;
    while (offset() != source_.range().end) {
      step();
      std::optional<LexedToken> token;
      ByteOffset width = 1;
      if (bytes) {
        const char c = source_.source().bytes()[offset()];
        if (profile.sync_bytes.find(c) != std::string::npos) break;
      } else {
        token = peek();
        if (!token) invariant("missing physical recovery token");
        if (token->element.type() == ElementClass::token &&
            std::binary_search(profile.sync_tokens.begin(), profile.sync_tokens.end(),
                               token->element.kind().kind)) break;
        const auto r = token->element.range();
        width = r.end - r.begin;
        if (skipped_tokens >= profile.max_skip_tokens)
          limit(FailureReason::budget_recovery, "recovery token skip limit");
      }
      if (width > profile.max_skip_bytes - (offset() - begin))
        limit(FailureReason::budget_recovery, "recovery byte skip limit");
      recovery_action();
      open();
      if (bytes) {
        append({source_.snapshot(), {offset(), offset()+1},
                {ns.language, ns.revision, std::get<Scannerless>(input_).literal_kind},
                ElementClass::error});
      } else {
        // Keep trivia provenance; other skipped physical elements are errors
        // with their original lexical identity and exact source span.
        if (token->element.type() != ElementClass::trivia)
          token->element = LexicalElement(source_.snapshot(), token->element.range(),
                                             token->element.kind(), ElementClass::error);
        consume(std::move(*token));
        ++skipped_tokens;
      }
    }
    const auto end = offset();
    if (profile.missing_kind) {
      recovery_action();
      if (!session_.charge_insertion())
        limit(FailureReason::budget_recovery, "synthetic insertion limit");
      open();
      append({source_.snapshot(), {end,end}, {ns.language,ns.revision,profile.missing_kind},
              ElementClass::missing});
    }
    if (!opened) return false; // sync at entry with no insertion: no progress
    event(); events_.finish();
    if (session_.budget().diagnostics >= session_.budget().limits.max_diagnostics)
      limit(FailureReason::budget_diagnostics, "diagnostic limit during recovery");
    std::string message = committed ? "recovered committed failure: expected " : "recovered: expected ";
    message += failure.expected.front();
    for (std::size_t i=1; i<failure.expected.size(); ++i) message += " or " + failure.expected[i];
    DiagnosticBag checked;
    checked.add({"PEG-003", Severity::error, {source_.snapshot(), {begin,end}}, message, {},
                 RecoveryInfo{failure.byte_offset, {begin,end}, profile.missing_kind,
                              failure.expected, committed}});
    // Keep recovery diagnostics speculative until the owning document commits.
    // A failed alternative can erase the record, never its budget charge.
    session_.diagnose(checked.entries().front());
    return true;
  }

  void merge_expectations(std::optional<FailureCandidate> local) {
    if (local) for (auto& expected : local->expected)
      session_.record_failure(local->byte_offset, std::move(expected));
  }

  void enter(ExprId id) {
    step();
    if (session_.budget().depth >= session_.budget().limits.max_depth)
      limit(FailureReason::budget_depth, "PEG frame limit");
    Frame frame{id, checkpoint(), session_.current_choice_cut_count(),
                0, 0, offset(), {}, {}, false};
    frames_.push_back(std::move(frame));
    if (!session_.enter_rule()) invariant("inconsistent evaluator depth");
  }
  void leave(bool matched) {
    auto& frame = frames_.back();
    if (frame.active_ref) active_refs_.erase(*frame.active_ref);
    if (matched) commit(frame.mark);
    else rollback(std::move(frame.mark));
    frames_.pop_back();
    session_.exit_rule();
  }

  // Three recognition outcomes. A committed failure survives ordinary
  // backtracking until the terminal result or an explicit recovery boundary.
  // Predicates isolate their entire probe, including locally reached cuts.
  Match evaluate(ExprId root) {
    enter(root);
    Match match = Match::no;
    while (!frames_.empty()) {
      auto& frame = frames_.back();
      const auto& e = expression(frame.id);
      switch (e.kind) {
        case Kind::sequence:
          if ((frame.next && match != Match::yes) || frame.next == e.operands.size()) break;
          enter(e.operands.at(frame.next++));
          continue;
        case Kind::ordered_choice:
          if (!frame.next) session_.begin_choice();
          else if (match != Match::no || session_.current_choice_committed() ||
                   frame.next == e.operands.size()) {
            if (match == Match::no && session_.current_choice_committed()) {
              mark_failed_cut();
              match = Match::committed;
            }
            session_.end_choice();
            break;
          }
          enter(e.operands.at(frame.next++));
          continue;
        case Kind::reference:
          if (!frame.next) {
            const auto key = std::make_pair(e.reference.id.value, offset());
            if (!active_refs_.insert(key).second) invariant("recursive rule made no input progress");
            frame.active_ref = key;
            ++frame.next;
            enter(definition(e.reference.id));
            continue;
          }
          break;
        case Kind::node:
          if (!frame.next) {
            ++frame.next;
            event();
            events_.start(e.kind_id);
            enter(e.operands.at(0));
            continue;
          }
          if (match == Match::yes) {
            event();
            events_.finish();
          }
          break;
        case Kind::optional:
          if (!frame.next) {
            ++frame.next;
            enter(e.operands.at(0));
            continue;
          }
          if (match == Match::no) match = Match::yes;
          break;
        case Kind::repeat: case Kind::one_or_more: case Kind::bounded_repeat: {
          const bool bounded = e.kind == Kind::bounded_repeat;
          const auto minimum = bounded ? e.min_occurs : (e.kind == Kind::one_or_more ? 1u : 0u);
          if (frame.next) {
            if (match == Match::committed) break;
            if (match == Match::no) {
              match = frame.repetitions >= minimum ? Match::yes : Match::no;
              break;
            }
            if (!bounded && offset() == frame.iteration_start)
              invariant("unbounded repetition made no input progress");
            ++frame.repetitions;
          }
          if (bounded && frame.repetitions == e.max_occurs) {
            match = Match::yes;
            break;
          }
          frame.next = 1;
          frame.iteration_start = offset();
          enter(e.operands.at(0));
          continue;
        }
        case Kind::recovery: {
          if (!frame.next) {
            frame.next = 1;
            frame.recovery_enabled = recover_errors_ && probe_depth_ == 0;
            if (frame.recovery_enabled) frame.saved_expectations = session_.take_expectations();
            enter(e.operands.at(0));
            continue;
          }
          if (!frame.recovery_enabled) break;
          auto local = session_.take_expectations();
          session_.restore_expectations(std::move(frame.saved_expectations));
          if (match == Match::yes) {
            merge_expectations(std::move(local));
            break;
          }
          const bool committed = match == Match::committed;
          auto failure = committed ? last_failure_ : local;
          if (!failure) invariant("missing recovery failure details");
          if (recover_at(e.recovery, *failure, committed)) {
            // If a cut escaped the failed operand's scope, preserve its
            // commitment on the still-active caller choice after repair.
            if (committed && failure_cut_depth_ &&
                *failure_cut_depth_ == session_.choice_depth())
              session_.commit_choice();
            failure_cut_depth_.reset();
            last_failure_.reset();
            match = Match::yes;
          } else merge_expectations(std::move(local));
          break;
        }
        case Kind::and_predicate: case Kind::not_predicate: {
          if (!frame.next) {
            frame.next = 1;
            frame.saved_expectations = session_.take_expectations();
            ++probe_depth_;
            enter(e.operands.at(0));
            continue;
          }
          const bool accepted = e.kind == Kind::and_predicate ? match == Match::yes : match == Match::no;
          // Rollback even successful probes. Preserve only the enclosing
          // expectation scope and record a predicate-level mismatch if needed.
          auto saved = std::move(frame.saved_expectations);
          const bool positive = e.kind == Kind::and_predicate;
          leave(false);
          --probe_depth_;
          failure_cut_depth_.reset();
          session_.restore_expectations(std::move(saved));
          last_failure_.reset();
          if (!accepted) miss(positive ? "positive lookahead" : "negative lookahead");
          match = accepted ? Match::yes : Match::no;
          continue;
        }
        case Kind::cut:
          if (!session_.choice_depth()) invariant("cut without active choice");
          session_.commit_choice();
          match = Match::yes;
          break;
        case Kind::literal: case Kind::token: case Kind::eof:
          match = terminal(e) ? Match::yes : Match::no;
          break;
        default: unsupported("unsupported PEG expression");
      }
      // A cut newly reached within a failing attempt must survive rollback,
      // even if its enclosing choice had already reached an earlier cut.
      if (match != Match::yes && session_.choice_depth() == frame.mark.session.choice_depth &&
          session_.current_choice_cut_count() != frame.entry_cut_count) {
        mark_failed_cut();
        match = Match::committed;
      }
      leave(match == Match::yes);
    }
    return match;
  }

public:
  Interpreter(const SourceSlice& source, const FrozenGrammar& graph, Input input, BudgetLimits limits, bool recover_errors)
      : source_(source), graph_(graph), input_(std::move(input)), session_(limits), recover_errors_(recover_errors) {
    position(source.range().begin);
  }

  void run(ParseResult& result, const ParseOptions& options) {
    std::optional<Transaction> document;
    try {
      const auto root = select(options);
      validate_input();
      document = checkpoint();
      event();
      events_.start(options.root_kind);
      auto match = evaluate(root);
      if (match == Match::yes && !eof()) match = Match::no;
      if (match != Match::yes) {
        const bool committed = match == Match::committed;
        auto failure = committed ? last_failure_ : session_.farthest_failure();
        if (!failure) invariant("missing terminal failure details");
        const auto at = failure->byte_offset;
        std::string message = committed ? "committed choice: expected " : "expected ";
        message += failure->expected.front();
        for (std::size_t i = 1; i < failure->expected.size(); ++i)
          message += " or " + failure->expected[i];
        rollback(std::move(*document));
        document.reset();
        if (session_.budget().diagnostics >= options.limits.max_diagnostics)
          throw Stop{Status::limit_exceeded, FailureReason::budget_diagnostics, at, "diagnostic limit"};
        DiagnosticBag checked;
        checked.add({committed ? "PEG-002" : "PEG-001", Severity::error,
                     {source_.snapshot(), {at, at}}, message, {}});
        session_.commit_failure(checked.entries().front());
        result.diagnostics = session_.committed_diagnostics();
        result.outcome = make_outcome(committed ? Status::committed_failure : Status::no_match,
            0, false, FailureDetail{committed ? FailureReason::committed_choice :
                                               FailureReason::unexpected_input, at, message});
      } else {
        event();
        events_.finish();
        commit(*document);
        document.reset();
        auto tree = std::make_shared<const FlatGreenTree>(events_.build_slice(source_, leaves_));
        auto diagnostics = session_.diagnostics();
        auto outcome = make_outcome(diagnostics.empty() ? Status::success : Status::recovered,
                                    session_.cursor(), true);
        result.tree = std::move(tree);
        result.diagnostics = std::move(diagnostics);
        result.consumed = source_.range();
        result.outcome = std::move(outcome);
      }
    } catch (const Stop& stop) {
      while (!frames_.empty()) leave(false);
      if (document) rollback(std::move(*document));
      result.outcome = make_outcome(stop.status, 0, false,
          FailureDetail{stop.reason, static_cast<std::size_t>(stop.at), stop.message});
    } catch (const std::exception& error) {
      const auto at = offset();
      while (!frames_.empty()) leave(false);
      if (document) rollback(std::move(*document));
      result.outcome = make_outcome(Status::internal_error, 0, false,
          FailureDetail{FailureReason::internal_error, static_cast<std::size_t>(at), error.what()});
    } catch (...) {
      const auto at = offset();
      while (!frames_.empty()) leave(false);
      if (document) rollback(std::move(*document));
      result.outcome = make_outcome(Status::internal_error, 0, false,
          FailureDetail{FailureReason::internal_error, static_cast<std::size_t>(at), "nonstandard lexer exception"});
    }
    result.budget = session_.budget();
  }

};
} // namespace

ParseResult parse_full(SourceSlice source, std::shared_ptr<const FrozenGrammar> grammar,
                       Input input, const ParseOptions& options) {
  const auto start = source.range().begin;
  ParseResult result{std::move(source), std::move(grammar), options.entrypoint, {},
                     {start, start}, {}, {}, BudgetState{options.limits}};
  if (!result.grammar) {
    result.outcome = make_outcome(Status::unsupported_configuration, 0, false,
        FailureDetail{FailureReason::unsupported_configuration, static_cast<std::size_t>(start),
                      "missing grammar"});
    return result;
  }
  try {
    Interpreter(result.input, *result.grammar, std::move(input), options.limits, options.recover_errors).run(result, options);
  } catch (const std::exception& error) {
    result.outcome = make_outcome(Status::internal_error, 0, false,
        FailureDetail{FailureReason::internal_error, static_cast<std::size_t>(start), error.what()});
  }
  return result;
}
} // namespace upe::parse
