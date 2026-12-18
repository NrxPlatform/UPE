#include "upe/peg.hpp"
#include <algorithm>
#include <unordered_set>
#include <set>
#include <utility>
#include <exception>
#include <new>
#include <map>
#include <tuple>
#include <chrono>
#include <limits>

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
  // Other key components (source and bounded slice, grammar fingerprint,
  // entrypoint/options, adapter and token vector) are fixed by this session.
  // No context-dependent graphs or contextual lexers can reach this cache.
  using MemoKey = std::tuple<std::uint32_t,ByteOffset,std::size_t>;
  struct MemoEntry {
    Match match{Match::no};
    ByteOffset end{};
    std::size_t cursor{};
    std::uint64_t steps{}, events{}, extra_depth{}, nodes{}, checkpoints{}, failures{}, checkpoint_count{}, tree_bytes{};
    std::size_t choice_depth{};
    std::vector<CstEvent> fragment; // leaf indices relative to this fragment
    std::vector<LexicalElement> leaves;
    std::optional<FailureCandidate> expectations;
    bool changed_failure{};
    std::optional<FailureCandidate> last_failure;
  };
  struct MemoCapture {
    MemoKey key;
    std::size_t event_start{};
    std::uint64_t steps{}, events{}, depth{}, peak{}, failure_revision{}, nodes{}, checkpoints{}, failures{}, checkpoint_count{}, tree_bytes{};
    std::size_t choice_depth{};
    std::optional<FailureCandidate> saved_expectations;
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
    std::optional<MemoCapture> memo{};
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
  std::stop_token cancellation_;
  const std::chrono::steady_clock::time_point started_{std::chrono::steady_clock::now()};
  MemoOptions memo_options_;
  MemoStats memo_stats_;
  std::map<MemoKey,MemoEntry> memo_;
  std::vector<std::size_t> capturing_; // reference frame indices
  std::uint64_t failure_revision_{};


  // Overflow-safe logical payload accounting. Check before making a copy.
  static constexpr std::uint64_t choice_checkpoint_unit = sizeof(bool)+sizeof(std::pair<std::size_t,std::uint64_t>);
  void checkpoint_charge() {
    const auto& state = session_.lexer_state();
    const auto& budget = session_.budget();
    auto remaining = budget.limits.max_checkpoint_bytes-budget.checkpoint_bytes;
    const auto available = remaining;
    auto add = [&](std::uint64_t count, std::uint64_t unit) {
      if (count > remaining/unit) limit(FailureReason::budget_checkpoints,"checkpoint payload limit");
      remaining -= count*unit;
    };
    add(1,sizeof(Transaction));
    add(state.modes.size(),sizeof(std::uint32_t));
    add(state.indents.size(),sizeof(std::uint32_t));
    // Conservative upper bound including a cut revision for each choice.
    add(session_.choice_depth(),choice_checkpoint_unit);
    if (!session_.charge_checkpoint(available-remaining)) invariant("checkpoint charge mismatch");
  }
  Transaction checkpoint() {
    poll();
    checkpoint_charge();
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
    session_.set_byte_offset(static_cast<std::size_t>(at));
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
  void poll() const {
    if (cancellation_.stop_requested())
      throw Stop{Status::cancelled,FailureReason::cancelled,offset(),"parse cancelled"};
    const auto ms = session_.budget().limits.max_time_ms;
    if (ms && static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now()-started_).count()) >= ms)
      limit(FailureReason::budget_time,"parse time limit");
  }
  void step() {
    poll();
    if (!session_.step()) limit(FailureReason::budget_steps, "PEG work limit");
  }
  void event(bool node = false, bool leaf = false) {
    poll();
    if (!session_.charge_event()) limit(FailureReason::budget_events, "CST event limit");
    if (node && (session_.budget().nodes >= std::numeric_limits<std::uint32_t>::max() ||
                 !session_.charge_node())) limit(FailureReason::budget_nodes,"CST node limit");
    const auto bytes=sizeof(CstEvent)+(node ? FlatGreenTree::entry_payload_bytes(leaf) : 0);
    if (!session_.charge_tree(bytes)) limit(FailureReason::budget_tree_bytes,"CST payload limit");
  }
  void check_context(std::size_t modes, std::size_t indents, std::size_t extra = 0) const {
    auto remaining = session_.budget().limits.max_context_entries;
    for (auto count : {modes,indents,session_.context().size(),extra}) {
      if (count > remaining) limit(FailureReason::budget_context,"context entry limit");
      remaining -= count;
    }
  }
  void check_context(const LexerState& state, std::size_t extra = 0) const {
    check_context(state.modes.size(),state.indents.size(),extra);
  }
  template<class F> void charge_failure_payload(F&& calculate) {
    const auto& budget = session_.budget();
    auto remaining = budget.limits.max_failure_bytes-budget.failure_bytes;
    const auto available = remaining;
    auto add = [&](std::uint64_t count, std::uint64_t unit = 1) {
      if (count > remaining/unit) limit(FailureReason::budget_failure_bytes,"failure payload limit");
      remaining -= count*unit;
    };
    calculate(add);
    if (!session_.charge_failure(available-remaining)) invariant("failure payload charge mismatch");
  }
  std::string failure_message(const FailureCandidate& failure,const char* prefix) {
    const std::string_view start(prefix);
    charge_failure_payload([&](auto add) {
      // Account for diagnostic message plus optional recovery expectation list,
      // including a separator allowance and string records.
      add(1,sizeof(Diagnostic)); add(start.size());
      for (const auto& expected : failure.expected) {
        poll(); add(1,sizeof(std::string)+4); add(expected.size(),2);
      }
    });
    std::string message(start);
    for (std::size_t i=0;i<failure.expected.size();++i) {
      poll();
      if (i) message += " or ";
      message += failure.expected[i];
    }
    return message;
  }
  ExprId definition(grammar::RuleId rule) const {
    return graph_.rule_definitions().at(rule.value);
  }
  const Expression& expression(ExprId id) const { return graph_.expressions().at(id.value); }

  const grammar::NativeRuleDescriptor& native_descriptor(std::uint32_t id) const {
    const auto& rules = graph_.native_rules();
    const auto it = std::find_if(rules.begin(),rules.end(),[&](const auto& n){return n.id.value==id;});
    if (it == rules.end() || !it->callback) unsupported("unbound reachable native rule");
    return *it;
  }
  NativeInputMode native_mode() const {
    return std::holds_alternative<Scannerless>(input_) ? NativeInputMode::bytes : NativeInputMode::tokens;
  }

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
      check_context(lexer->initial_modes.size(),lexer->initial_indents.size());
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
        case Kind::native_rule: {
          const auto& n = native_descriptor(e.kind_id);
          if (n.input_mode != NativeInputMode::any && n.input_mode != native_mode())
            unsupported("native rule incompatible with input adapter");
          break;
        }
        case Kind::recovery:
          if ((e.recovery.mode == grammar::RecoveryMode::bytes) !=
              std::holds_alternative<Scannerless>(input_))
            unsupported("recovery profile incompatible with input adapter");
          break;
        case Kind::sequence: case Kind::ordered_choice: case Kind::node: case Kind::eof:
        case Kind::optional: case Kind::repeat: case Kind::one_or_more: case Kind::bounded_repeat:
        case Kind::and_predicate: case Kind::not_predicate: case Kind::cut: break;
        default: unsupported("operator unavailable in owned PEG runtime");
      }
      for (auto id : e.operands) visit(id);
    }
    return root;
  }

  void append(const LexicalElement& leaf) {
    event(true,true);
    events_.leaf(leaves_.size());
    leaves_.push_back(leaf);
    position(leaf.range().end);
  }
  // Scan without committing a candidate. Any mode/indent changes from a
  // candidate are applied only when that physical element is consumed.
  std::optional<LexedToken> peek() {
    if (offset() == source_.range().end) return std::nullopt;
    if (const auto* eager = std::get_if<TokenInput>(&input_)) {
      if (session_.cursor() >= eager->elements.size()) invariant("eager token cursor out of range");
      const auto& leaf = eager->elements[session_.cursor()];
      auto state = session_.lexer_state();
      state.byte_offset = static_cast<std::size_t>(leaf.range().end);
      return LexedToken{leaf, std::move(state)};
    }
    if (const auto* lexer = std::get_if<ContextualInput>(&input_)) {
      step();
      auto lexed = lexer->next(source_, session_.lexer_state());
      poll();
      if (!physical_element(lexed.element, offset()) ||
          lexed.next_state.byte_offset != lexed.element.range().end)
        invariant("contextual lexer violated physical token contract");
      check_context(lexed.next_state);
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
  void set_last_failure(std::optional<FailureCandidate> failure) {
    last_failure_ = std::move(failure);
    failure_cut_depth_.reset();
    if (failure_revision_ == std::numeric_limits<std::uint64_t>::max())
      limit(FailureReason::budget_steps,"failure revision exhausted");
    ++failure_revision_;
  }
  bool miss(std::string expected) {
    charge_failure_payload([&](auto add) {
      add(2,sizeof(FailureCandidate)+sizeof(std::string)); add(expected.size(),2);
    });
    set_last_failure(FailureCandidate{static_cast<std::size_t>(offset()), {expected}});
    session_.record_failure(offset(), std::move(expected),[this] { poll(); });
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

  // A callback receives capabilities, not the mutable session or raw source.
  // Its frame owns all output and context changes. A first fatal API error is
  // retained even if the callback catches it and attempts to return success.
  class NativeContext final : public NativeParseContext {
    Interpreter& parser_;
    const grammar::NativeRuleDescriptor& descriptor_;
    ByteOffset begin_;
    std::size_t open_nodes_{};
    std::exception_ptr fatal_;

    template<class F> decltype(auto) guarded(F&& action) {
      if (fatal_) std::rethrow_exception(fatal_);
      try {
        parser_.step();
        return std::forward<F>(action)();
      } catch (...) {
        fatal_ = std::current_exception();
        throw;
      }
    }
    void require_mode(NativeInputMode expected) const {
      if (parser_.native_mode()!=expected) parser_.invariant("native input mode violation");
    }
    void require_context(bool write, bool lexical=false) const {
      if (descriptor_.context != grammar::NativeContextPolicy::checkpointed ||
          (write && descriptor_.side_effects != grammar::NativeSideEffects::transactional))
        parser_.invariant("native context effect not declared");
      if (lexical && !std::holds_alternative<ContextualInput>(parser_.input_))
        parser_.invariant("native lexical context requires contextual input");
    }
    void check_end(ByteOffset end) const {
      if (end > parser_.source_.range().end || end < begin_ ||
          (descriptor_.declared_lookahead_bytes && end-begin_ > descriptor_.declared_lookahead_bytes))
        parser_.invariant("native source/lookahead bound exceeded");
    }
    std::optional<LexedToken> token() {
      require_mode(NativeInputMode::tokens);
      auto item=parser_.peek();
      if (item) check_end(item->element.range().end);
      return item;
    }
    std::optional<std::uint32_t> top(bool mode_stack) {
      return guarded([&]() -> std::optional<std::uint32_t> {
        require_context(false,true);
        const auto& state=parser_.session_.lexer_state();
        const auto& stack=mode_stack ? state.modes : state.indents;
        if (stack.empty()) return {};
        return stack.back();
      });
    }
    void change_stack(bool mode_stack,std::optional<std::uint32_t> value) {
      guarded([&] {
        require_context(true,true);
        auto state=parser_.session_.lexer_state();
        auto& stack=mode_stack ? state.modes : state.indents;
        if (value) {
          parser_.check_context(state,1);
          stack.push_back(*value);
        }
        else {
          if (stack.empty()) parser_.invariant("native lexical stack underflow");
          stack.pop_back();
        }
        parser_.session_.set_lexer_state(std::move(state));
      });
    }
  public:
    NativeContext(Interpreter& parser,const grammar::NativeRuleDescriptor& descriptor)
      : parser_(parser), descriptor_(descriptor), begin_(parser.offset()) {}
    void rethrow_fatal() const { if (fatal_) std::rethrow_exception(fatal_); }
    std::size_t open_nodes() const noexcept { return open_nodes_; }
    void step() override { guarded([] {}); }
    NativeInputMode input_mode() override { return guarded([&] {return parser_.native_mode();}); }
    ByteOffset position() override { return guarded([&] {return parser_.offset();}); }
    ByteOffset remaining() override {
      return guarded([&] {return parser_.source_.range().end-parser_.offset();});
    }
    std::optional<unsigned char> peek_byte(ByteOffset relative) override {
      return guarded([&]() -> std::optional<unsigned char> {
        require_mode(NativeInputMode::bytes);
        if (relative >= parser_.source_.range().end-parser_.offset()) return {};
        const auto at=parser_.offset()+relative;
        check_end(at+1);
        return static_cast<unsigned char>(parser_.source_.source().bytes()[at]);
      });
    }
    void consume_bytes(ByteOffset count, TokenKind kind) override {
      guarded([&] {
        require_mode(NativeInputMode::bytes);
        if (!count || !kind || count > parser_.source_.range().end-parser_.offset())
          parser_.invariant("invalid native byte consumption");
        const auto end=parser_.offset()+count;
        check_end(end);
        for (ByteOffset i=0;i<count;++i) parser_.step();
        const auto ns=parser_.graph_.token_namespace();
        parser_.append({parser_.source_.snapshot(),{parser_.offset(),end},
                        {ns.language,ns.revision,kind},ElementClass::token});
      });
    }
    std::optional<NativeToken> peek_token() override {
      return guarded([&]() -> std::optional<NativeToken> {
        auto item=token();
        if (!item) return {};
        return NativeToken{item->element.kind(),item->element.type(),item->element.range()};
      });
    }
    std::optional<std::string> peek_token_text() override {
      return guarded([&]() -> std::optional<std::string> {
        auto item=token();
        if (!item) return {};
        const auto text=item->element.bytes();
        for (std::size_t i=0;i<text.size();++i) parser_.step();
        return std::string(text);
      });
    }
    bool consume_token(TokenKind expected) override {
      return guarded([&] {
        if (!expected) parser_.invariant("zero native token kind");
        auto item=token();
        if (!item || item->element.type()==ElementClass::error ||
            item->element.kind().kind!=expected) return false;
        parser_.consume(std::move(*item));
        return true;
      });
    }
    void start_node(std::uint32_t kind) override {
      guarded([&] {
        if (!kind) parser_.invariant("zero native syntax kind");
        parser_.event(true); parser_.events_.start(kind); ++open_nodes_;
      });
    }
    void finish_node() override {
      guarded([&] {
        if (!open_nodes_) parser_.invariant("native cannot finish a caller node");
        parser_.event(); parser_.events_.finish(); --open_nodes_;
      });
    }
    std::optional<std::uint64_t> context_at(std::size_t index) override {
      return guarded([&]() -> std::optional<std::uint64_t> {
        require_context(false);
        const auto& values=parser_.session_.context();
        if (index>=values.size()) return {};
        return values[index];
      });
    }
    void push_context(std::uint64_t value) override {
      guarded([&] {
        require_context(true);
        parser_.check_context(parser_.session_.lexer_state(),1);
        parser_.session_.push_context(value);
      });
    }
    std::optional<std::uint32_t> mode() override { return top(true); }
    std::optional<std::uint32_t> indent() override { return top(false); }
    void push_mode(std::uint32_t value) override { change_stack(true,value); }
    void pop_mode() override { change_stack(true,{}); }
    void push_indent(std::uint32_t value) override { change_stack(false,value); }
    void pop_indent() override { change_stack(false,{}); }
  };

  bool execute_native(const Expression& e) {
    const auto& descriptor=native_descriptor(e.kind_id);
    const auto begin=offset();
    poll();
    NativeContext context(*this,descriptor);
    NativeResult result;
    try { result=descriptor.callback(context); }
    catch (...) { context.rethrow_fatal(); throw; }
    context.rethrow_fatal();
    poll();
    if (result.status==NativeMatch::no_match)
      return miss(result.expected.empty() ? "native "+descriptor.stable_name : std::move(result.expected));
    if (result.status!=NativeMatch::match) invariant("invalid native recognition status");
    if (context.open_nodes()) invariant("native matched with unbalanced nodes");
    if (!descriptor.may_match_empty && offset()==begin)
      invariant("native violated consuming success contract");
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
      if (!opened) { event(true); events_.start_error(profile.error_node_kind); opened = true; }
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
    auto message = failure_message(failure,committed ? "recovered committed failure: expected " : "recovered: expected ");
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
    if (local) for (auto& expected : local->expected) {
      poll();
      session_.record_failure(local->byte_offset, std::move(expected),[this] { poll(); });
    }
  }

  void note_depth(std::uint64_t depth) {
    for (auto index : capturing_) {
      auto& capture=*frames_[index].memo;
      capture.peak=std::max(capture.peak,depth);
    }
  }
  bool memo_context_safe() const {
    // The graph is transitively native/cut/recovery free by freeze validation.
    // Stay conservative about contextual lexer state and opaque native context.
    const auto& lexer=session_.lexer_state();
    return !std::holds_alternative<ContextualInput>(input_) &&
           lexer.modes.empty() && lexer.indents.empty() && session_.context().empty();
  }
  void replay_fragment(const MemoEntry& entry) {
    // Work, emitted (including abandoned) events, and peak depth have already
    // been charged logically. Only the live, committed fragment is replayed.
    const auto base=leaves_.size();
    for (const auto& leaf : entry.leaves) {
      poll(); leaves_.push_back(leaf);
    }
    for (const auto& e : entry.fragment) {
      poll();
      switch (e.type) {
        case CstEventType::start_node:
          if (e.error_node) invariant("error event in pure memo fragment");
          events_.start(e.kind); break;
        case CstEventType::leaf:
          if (e.leaf_index>=entry.leaves.size()) invariant("invalid memo leaf reference");
          events_.leaf(base+e.leaf_index); break;
        case CstEventType::finish_node: events_.finish(); break;
        default: invariant("invalid memo event");
      }
    }
    position(entry.end);
    session_.advance(entry.cursor);
    merge_expectations(entry.expectations);
    if (entry.changed_failure) set_last_failure(entry.last_failure);
  }
  // A pure rule may be reused under a different number of outer choices.
  // Each captured checkpoint copied those outer choices; rebase its logical
  // resource charge just as replay rebases its leaf indices.
  std::optional<std::uint64_t> rebased_checkpoints(const MemoEntry& entry) const {
    const auto current=session_.choice_depth();
    const auto old=entry.choice_depth;
    const auto delta=current>=old ? current-old : old-current;
    constexpr auto max=std::numeric_limits<std::uint64_t>::max();
    if (delta>max/choice_checkpoint_unit) return {};
    const auto per=delta*choice_checkpoint_unit;
    if (per && entry.checkpoint_count>max/per) return {};
    const auto change=per*entry.checkpoint_count;
    if (current>=old) {
      if (change>max-entry.checkpoints) return {};
      return entry.checkpoints+change;
    }
    if (change>entry.checkpoints) return {};
    return entry.checkpoints-change;
  }
  std::optional<Match> begin_memo(Frame& frame, grammar::RuleId rule) {
    if (!memo_options_.enabled || !graph_.memoization_eligible(rule)) return {};
    if (!memo_context_safe()) { ++memo_stats_.context_bypasses; return {}; }
    poll();
    const MemoKey key{rule.value,offset(),session_.cursor()};
    const auto found=memo_.find(key);
    if (found!=memo_.end()) {
      const auto& entry=found->second;
      // With insufficient headroom execute the original path, so the exact
      // resource failure offset/counters are not manufactured by a cache hit.
      const auto checkpoints=rebased_checkpoints(entry);
      if (!checkpoints ||
          !session_.replay(entry.steps,entry.events,entry.extra_depth,
                           entry.nodes,*checkpoints,entry.failures,entry.checkpoint_count,entry.tree_bytes)) {
        ++memo_stats_.budget_bypasses;
        return {};
      }
      ++memo_stats_.hits;
      note_depth(session_.budget().depth+entry.extra_depth);
      replay_fragment(entry);
      return entry.match;
    }
    ++memo_stats_.misses;
    if (memo_.size()>=memo_options_.max_entries || memo_stats_.bytes>=memo_options_.max_bytes) {
      ++memo_stats_.capacity_skips; return {};
    }
    const auto& budget=session_.budget();
    frame.memo=MemoCapture{key,events_.events().size(),budget.steps,budget.events,
                           budget.depth,budget.depth,failure_revision_,budget.nodes,
                           budget.checkpoint_bytes,budget.failure_bytes,budget.checkpoint_count,budget.tree_bytes,session_.choice_depth(),
                           session_.take_expectations()};
    capturing_.push_back(frames_.size()-1);
    return {};
  }
  void admit_memo(const Frame& frame,const MemoCapture& capture,Match match,
                  const std::optional<FailureCandidate>& local) {
    if (memo_.size()>=memo_options_.max_entries) { ++memo_stats_.capacity_skips; return; }
    const auto event_count=events_.events().size()-capture.event_start;
    const auto leaf_count=leaves_.size()-frame.mark.leaf_count;
    const bool changed=failure_revision_!=capture.failure_revision;
    // Capacity accounting: entry/key/index allowance, live event/leaf values,
    // candidate vector elements and string payloads. Not allocator RSS.
    const auto available=memo_options_.max_bytes-memo_stats_.bytes;
    std::size_t bytes=0;
    auto add=[&](std::size_t n,std::size_t unit) {
      if (unit && n>(available-bytes)/unit) return false;
      bytes+=n*unit;
      return true;
    };
    auto candidate=[&](const std::optional<FailureCandidate>& f) {
      if (!f) return true;
      if (!add(f->expected.size(),sizeof(std::string))) return false;
      for (const auto& expected : f->expected) if (!add(expected.size(),1)) return false;
      return true;
    };
    if (!add(1,sizeof(MemoKey)+sizeof(MemoEntry)+4*sizeof(void*)) ||
        !add(event_count,sizeof(CstEvent)) || !add(leaf_count,sizeof(LexicalElement)) ||
        !candidate(local) || (changed && !candidate(last_failure_))) {
      ++memo_stats_.capacity_skips; return;
    }
    try {
      MemoEntry entry;
      entry.match=match; entry.end=offset(); entry.cursor=session_.cursor();
      entry.steps=session_.budget().steps-capture.steps;
      entry.events=session_.budget().events-capture.events;
      entry.extra_depth=capture.peak-capture.depth;
      entry.nodes=session_.budget().nodes-capture.nodes;
      entry.checkpoints=session_.budget().checkpoint_bytes-capture.checkpoints;
      entry.failures=session_.budget().failure_bytes-capture.failures;
      entry.checkpoint_count=session_.budget().checkpoint_count-capture.checkpoint_count;
      entry.tree_bytes=session_.budget().tree_bytes-capture.tree_bytes;
      entry.choice_depth=capture.choice_depth;
      entry.expectations=local; entry.changed_failure=changed;
      if (changed) entry.last_failure=last_failure_;
      entry.fragment.reserve(event_count);
      for (std::size_t i=capture.event_start;i<events_.events().size();++i) {
        poll();
        auto e=events_.events()[i];
        if (e.type==CstEventType::leaf) {
          if (e.leaf_index<frame.mark.leaf_count) invariant("memo fragment references external leaf");
          e.leaf_index-=frame.mark.leaf_count;
          if (e.leaf_index>=leaf_count) invariant("memo fragment leaf out of range");
        }
        entry.fragment.push_back(e);
      }
      entry.leaves.reserve(leaf_count);
      for (std::size_t i=frame.mark.leaf_count;i<leaves_.size();++i) {
        poll(); entry.leaves.push_back(leaves_[i]);
      }
      if (memo_.emplace(capture.key,std::move(entry)).second) {
        ++memo_stats_.stores; memo_stats_.bytes+=bytes; memo_stats_.entries=memo_.size();
      }
    } catch (const std::bad_alloc&) {
      // An optional cache admission failure does not invalidate recognition.
      ++memo_stats_.capacity_skips;
    }
  }
  void finish_memo(Frame& frame,Match match) {
    if (!frame.memo) return;
    if (capturing_.empty() || capturing_.back()!=frames_.size()-1)
      invariant("memo capture stack mismatch");
    capturing_.pop_back();
    auto capture=std::move(*frame.memo);
    frame.memo.reset();
    auto local=session_.take_expectations();
    session_.restore_expectations(std::move(capture.saved_expectations));
    if (match==Match::committed || session_.diagnostics().size()!=frame.mark.session.diagnostic_mark ||
        !memo_context_safe()) invariant("ineligible effect in pure memo rule");
    admit_memo(frame,capture,match,local);
    merge_expectations(std::move(local));
  }

  void enter(ExprId id) {
    step();
    if (session_.budget().depth >= session_.budget().limits.max_depth)
      limit(FailureReason::budget_depth, "PEG frame limit");
    Frame frame{id, checkpoint(), session_.current_choice_cut_count(),
                0, 0, offset(), {}, {}, false};
    frames_.push_back(std::move(frame));
    if (!session_.enter_rule()) invariant("inconsistent evaluator depth");
    note_depth(session_.budget().depth);
  }
  void leave(bool matched) {
    auto& frame = frames_.back();
    if (frame.memo && !capturing_.empty() && capturing_.back()==frames_.size()-1) capturing_.pop_back();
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
      poll();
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
            if (const auto cached=begin_memo(frame,e.reference.id)) {
              match=*cached;
              break;
            }
            enter(definition(e.reference.id));
            continue;
          }
          finish_memo(frame,match);
          break;
        case Kind::node:
          if (!frame.next) {
            ++frame.next;
            event(true);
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
            set_last_failure({});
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
          session_.restore_expectations(std::move(saved));
          set_last_failure({});
          if (!accepted) miss(positive ? "positive lookahead" : "negative lookahead");
          match = accepted ? Match::yes : Match::no;
          continue;
        }
        case Kind::cut:
          if (!session_.choice_depth()) invariant("cut without active choice");
          session_.commit_choice();
          match = Match::yes;
          break;
        case Kind::native_rule:
          match = execute_native(e) ? Match::yes : Match::no;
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
  Interpreter(const SourceSlice& source, const FrozenGrammar& graph, Input input, const ParseOptions& options)
      : source_(source), graph_(graph), input_(std::move(input)), session_([&] {
        auto limits=options.limits;
        limits.max_nodes=std::min<std::uint64_t>(limits.max_nodes,std::numeric_limits<std::uint32_t>::max());
        return limits;
      }()),
        recover_errors_(options.recover_errors), cancellation_(options.cancellation), memo_options_(options.memo) {
    position(source.range().begin);
  }

  void run(ParseResult& result, const ParseOptions& options) {
    std::optional<Transaction> document;
    try {
      poll();
      if (source_.range().end-source_.range().begin > options.limits.max_input_bytes)
        limit(FailureReason::budget_input,"input slice byte limit");
      const auto root = select(options);
      validate_input();
      document = checkpoint();
      if (!session_.charge_tree(sizeof(FlatGreenTree))) limit(FailureReason::budget_tree_bytes,"CST payload limit");
      event(true);
      events_.start(options.root_kind);
      auto match = evaluate(root);
      if (match == Match::yes && !eof()) match = Match::no;
      poll();
      if (match != Match::yes) {
        const bool committed = match == Match::committed;
        auto failure = committed ? last_failure_ : session_.farthest_failure();
        if (!failure) invariant("missing terminal failure details");
        const auto at = failure->byte_offset;
        auto message = failure_message(*failure,committed ? "committed choice: expected " : "expected ");
        rollback(std::move(*document));
        document.reset();
        if (session_.budget().diagnostics >= options.limits.max_diagnostics)
          throw Stop{Status::limit_exceeded, FailureReason::budget_diagnostics, at, "diagnostic limit"};
        DiagnosticBag checked;
        checked.add({committed ? "PEG-002" : "PEG-001", Severity::error,
                     {source_.snapshot(), {at, at}}, message, {}});
        session_.commit_failure(checked.entries().front());
        auto diagnostics = session_.committed_diagnostics();
        auto outcome = make_outcome(committed ? Status::committed_failure : Status::no_match,
            0, false, FailureDetail{committed ? FailureReason::committed_choice :
                                               FailureReason::unexpected_input, at, message});
        poll();
        result.diagnostics = std::move(diagnostics);
        result.outcome = std::move(outcome);
      } else {
        event();
        events_.finish();
        commit(*document);
        document.reset();
        auto tree = std::make_shared<const FlatGreenTree>(events_.build_slice(source_, leaves_, [this] { poll(); }));
        poll();
        auto diagnostics = session_.diagnostics();
        auto outcome = make_outcome(diagnostics.empty() ? Status::success : Status::recovered,
                                    session_.cursor(), true);
        poll();
        result.tree = std::move(tree);
        result.diagnostics = std::move(diagnostics);
        result.consumed = source_.range();
        result.outcome = std::move(outcome);
      }
    } catch (const Stop& stop) {
      result.budget = session_.budget(); result.budget.depth = 0; result.memo = memo_stats_;
      result.outcome = make_outcome(stop.status, 0, false,
          FailureDetail{stop.reason, static_cast<std::size_t>(stop.at), stop.message});
    } catch (const std::bad_alloc&) {
      // No allocation-dependent rollback during fatal unwind. The entire
      // private session is discarded; no partial output has been published.
      result.outcome = make_outcome(Status::limit_exceeded, 0, false,
          FailureDetail{FailureReason::allocation_failure, static_cast<std::size_t>(offset()), {}});
    } catch (const std::length_error&) {
      result.outcome = make_outcome(Status::limit_exceeded, 0, false,
          FailureDetail{FailureReason::allocation_failure, static_cast<std::size_t>(offset()), {}});
    } catch (const std::exception& error) {
      result.budget = session_.budget(); result.budget.depth = 0; result.memo = memo_stats_;
      result.outcome = make_outcome(Status::internal_error, 0, false,
          FailureDetail{FailureReason::internal_error, static_cast<std::size_t>(offset()), error.what()});
    } catch (...) {
      result.outcome = make_outcome(Status::internal_error, 0, false,
          FailureDetail{FailureReason::internal_error, static_cast<std::size_t>(offset()), "nonstandard lexer/native exception"});
    }
    result.budget = session_.budget();
    // Fatal abort does not restore a potentially incomplete checkpoint.
    // Private state is reclaimed by the Interpreter destructor.
    result.budget.depth = 0;
    result.memo = memo_stats_;
  }

};
} // namespace

ParseResult parse_full(SourceSlice source, std::shared_ptr<const FrozenGrammar> grammar,
                       Input input, const ParseOptions& options) {
  const auto start = source.range().begin;
  ParseResult result{std::move(source), std::move(grammar), {}, {},
                     {start, start}, {}, {}, BudgetState{options.limits}};
  try {
    result.entrypoint = options.entrypoint;
    if (!result.grammar) {
      result.outcome = make_outcome(Status::unsupported_configuration, 0, false,
          FailureDetail{FailureReason::unsupported_configuration, static_cast<std::size_t>(start),
                        "missing grammar"});
      return result;
    }
    Interpreter(result.input, *result.grammar, std::move(input), options).run(result, options);
  } catch (const std::bad_alloc&) {
    result.outcome = make_outcome(Status::limit_exceeded, 0, false,
        FailureDetail{FailureReason::allocation_failure, static_cast<std::size_t>(start), {}});
  } catch (const std::length_error&) {
    result.outcome = make_outcome(Status::limit_exceeded, 0, false,
        FailureDetail{FailureReason::allocation_failure, static_cast<std::size_t>(start), {}});
  } catch (const std::exception& error) {
    result.outcome = make_outcome(Status::internal_error, 0, false,
        FailureDetail{FailureReason::internal_error, static_cast<std::size_t>(start), error.what()});
  }
  return result;
}
} // namespace upe::parse
