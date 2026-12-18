#include "upe/peg.hpp"
#include <algorithm>
#include <unordered_set>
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
  struct Frame {
    ExprId id;
    Checkpoint session;
    BuilderCheckpoint events;
    std::size_t leaf_count;
    std::size_t next{};
  };
  const SourceSlice& source_;
  const FrozenGrammar& graph_;
  Input input_;
  SessionContracts session_;
  CstEventBuilder events_;
  std::vector<LexicalElement> leaves_;
  std::vector<Frame> frames_;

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

  void validate_input() {
    const auto ns = graph_.token_namespace();
    if (!ns.language || !ns.revision) unsupported("missing frozen token namespace");
    if (const auto* scanner = std::get_if<Scannerless>(&input_)) {
      if (!scanner->literal_kind) unsupported("missing literal token kind");
      return;
    }
    auto next = offset();
    for (const auto& leaf : std::get<TokenInput>(input_).elements) {
      step();
      const auto key = leaf.kind();
      const auto range = leaf.range();
      if (leaf.snapshot() != source_.snapshot() || range.begin != next ||
          range.end > source_.range().end || range.end <= range.begin)
        unsupported("token coverage or source revision mismatch");
      if (key.language != ns.language || key.revision != ns.revision || !key.kind)
        unsupported("incompatible token identity");
      if (leaf.type() != ElementClass::token && leaf.type() != ElementClass::trivia &&
          leaf.type() != ElementClass::error)
        unsupported("invalid physical token class");
      next = range.end;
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
          if (!std::holds_alternative<TokenInput>(input_)) unsupported("token needs token input");
          break;
        case Kind::literal:
          if (!std::holds_alternative<Scannerless>(input_)) unsupported("literal needs byte input");
          break;
        case Kind::reference: visit(definition(e.reference.id)); break;
        case Kind::sequence: case Kind::ordered_choice: case Kind::node: case Kind::eof: break;
        default: unsupported("operator unavailable in S2.1");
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
  void trivia() {
    if (const auto* tokens = std::get_if<TokenInput>(&input_)) {
      const auto items = tokens->elements;
      while (session_.cursor() < items.size() &&
             items[session_.cursor()].type() == ElementClass::trivia) {
        step();
        append(items[session_.cursor()]);
        session_.advance(session_.cursor() + 1);
      }
    }
  }
  bool miss(std::string expected) {
    session_.record_failure(offset(), std::move(expected));
    return false;
  }
  bool eof() {
    trivia();
    return offset() == source_.range().end || miss("end of input");
  }
  bool terminal(const Expression& e) {
    if (e.kind == Kind::eof) return eof();
    if (e.kind == Kind::token) {
      trivia();
      const auto items = std::get<TokenInput>(input_).elements;
      const auto i = session_.cursor();
      if (i == items.size() || items[i].type() != ElementClass::token ||
          items[i].kind().kind != e.kind_id)
        return miss("token " + std::to_string(e.kind_id));
      append(items[i]);
      session_.advance(i + 1);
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

  void enter(ExprId id) {
    step();
    if (!session_.enter_rule()) limit(FailureReason::budget_depth, "PEG frame limit");
    frames_.push_back({id, session_.checkpoint(), events_.checkpoint(), leaves_.size()});
  }
  void leave(bool matched) {
    auto& frame = frames_.back();
    if (matched) {
      events_.commit(frame.events);
    } else {
      events_.rollback(frame.events);
      leaves_.erase(leaves_.begin() + frame.leaf_count, leaves_.end());
      session_.restore(std::move(frame.session));
    }
    frames_.pop_back();
    session_.exit_rule();
  }

  // Explicit continuation stack. Each completed child leaves its Boolean
  // result in matched. A failed child has already restored its own checkpoint.
  bool evaluate(ExprId root) {
    enter(root);
    bool matched = false;
    while (!frames_.empty()) {
      auto& frame = frames_.back();
      const auto& e = expression(frame.id);
      switch (e.kind) {
        case Kind::ordered_choice:
        case Kind::sequence: {
          const bool choice = e.kind == Kind::ordered_choice;
          // Choice stops at first success, sequence at first failure.
          if (frame.next && (choice ? matched : !matched)) break;
          if (frame.next == e.operands.size()) break;
          enter(e.operands.at(frame.next++));
          continue;
        }
        case Kind::reference:
          if (!frame.next) {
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
          if (matched) {
            event();
            events_.finish();
          }
          break;
        case Kind::literal: case Kind::token: case Kind::eof:
          matched = terminal(e);
          break;
        default: unsupported("unsupported PEG expression");
      }
      leave(matched);
    }
    return matched;
  }

public:
  Interpreter(const SourceSlice& source, const FrozenGrammar& graph, Input input, BudgetLimits limits)
      : source_(source), graph_(graph), input_(input), session_(limits) {
    position(source.range().begin);
  }

  void run(ParseResult& result, const ParseOptions& options) {
    try {
      const auto root = select(options);
      validate_input();
      event();
      events_.start(options.root_kind);
      if (!evaluate(root) || !eof()) {
        const auto& failure = session_.farthest_failure().value();
        std::string message = "expected " + failure.expected.front();
        for (std::size_t i = 1; i < failure.expected.size(); ++i)
          message += " or " + failure.expected[i];
        const auto at = failure.byte_offset;
        if (session_.budget().diagnostics >= options.limits.max_diagnostics)
          limit(FailureReason::budget_diagnostics, "diagnostic limit");
        DiagnosticBag checked;
        checked.add({"PEG-001", Severity::error, {source_.snapshot(), {at, at}}, message, {}});
        session_.commit_failure(checked.entries().front());
        result.diagnostics = session_.committed_diagnostics();
        result.outcome = make_outcome(Status::no_match, 0, false,
                                     FailureDetail{FailureReason::unexpected_input, at, message});
      } else {
        event();
        events_.finish();
        result.tree = std::make_shared<const FlatGreenTree>(events_.build_slice(source_, leaves_));
        result.consumed = source_.range();
        result.outcome = make_outcome(Status::success, session_.cursor(), true);
      }
    } catch (const Stop& stop) {
      while (!frames_.empty()) leave(false);
      result.outcome = make_outcome(stop.status, 0, false,
          FailureDetail{stop.reason, static_cast<std::size_t>(stop.at), stop.message});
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
    Interpreter(result.input, *result.grammar, input, options.limits).run(result, options);
  } catch (const std::exception& error) {
    result.outcome = make_outcome(Status::internal_error, 0, false,
        FailureDetail{FailureReason::internal_error, static_cast<std::size_t>(start), error.what()});
  }
  return result;
}
} // namespace upe::parse
