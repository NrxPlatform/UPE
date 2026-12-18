#pragma once
#include "upe/native.hpp"
#include <cstdint>
#include <set>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace upe::grammar {
struct RuleId { std::uint32_t value{}; };
// Construction handles are builder-local. Only the index is semantic after freeze.
struct ExprId {
  std::uint32_t value{};
  ExprId() = default;
private:
  friend class GrammarBuilder;
  ExprId(std::uint32_t index, std::uint64_t owner) : value(index), owner_(owner) {}
  std::uint64_t owner_{};
};
struct TokenNamespace { std::uint32_t language{}, revision{}; };
struct NativeRuleId { std::uint32_t value{}; };
struct RuleHandle { RuleId id; std::uint64_t owner{}; };
struct LanguageKey { std::string language, version, profile, revision;
  bool operator==(const LanguageKey&) const = default;
};
enum class ExpressionKind { token, literal, sequence, ordered_choice, optional, repeat, one_or_more, and_predicate, not_predicate, reference, eof, cut, node, native_rule, bounded_repeat, recovery };
// Synchronization leaves the delimiter unconsumed. EOF is always a sync point.
enum class RecoveryMode { bytes, tokens };
struct RecoveryProfile {
  RecoveryMode mode{RecoveryMode::bytes};
  std::uint32_t error_node_kind{};
  std::string sync_bytes; // individual byte delimiters, not patterns
  std::vector<std::uint32_t> sync_tokens; // significant token kinds
  std::uint64_t max_skip_bytes{4096}, max_skip_tokens{256};
  std::uint32_t missing_kind{}; // zero = no insertion; otherwise insert one token
};
struct Expression {
  ExpressionKind kind{};
  std::vector<ExprId> operands;
  std::uint32_t kind_id{}; // token, syntax or native id depending on expression
  RuleHandle reference{};
  std::string bytes;
  std::uint32_t min_occurs{}, max_occurs{};
  RecoveryProfile recovery{};
};
// Frozen native metadata and an optional executable callback binding.
enum class NativeSideEffects { none, transactional, external };
enum class NativeContextPolicy { none, checkpointed, external };
struct NativeRuleDescriptor {
  NativeRuleId id;
  std::string stable_name;
  bool may_match_empty{};
  bool consumes_input_contract{true};
  NativeSideEffects side_effects{NativeSideEffects::none};
  NativeContextPolicy context{NativeContextPolicy::none};
  bool cancellation_safe{true};
  bool supports_rollback{true};
  bool memoizable{false};
  std::uint32_t declared_lookahead_bytes{}; // from entry; zero = slice/work bounds only
  parse::NativeInputMode input_mode{parse::NativeInputMode::any};
  parse::NativeCallback callback{};
  std::shared_ptr<const void> lifetime{}; // optional frontend/code lifetime pin
};
struct Issue { enum class Level { warning, error }; Level level; std::string code, message; };
struct ValidationReport {
  std::vector<Issue> issues;
  bool valid() const noexcept;
  bool contains(std::string_view code) const noexcept;
};
class FrozenGrammar final {
public:
  TokenNamespace token_namespace() const noexcept { return tokens_; }
  const LanguageKey& language() const noexcept { return language_; }
  const std::vector<Expression>& expressions() const noexcept { return expressions_; }
  std::string_view fingerprint() const noexcept { return fingerprint_; }
  const std::unordered_map<std::string, RuleId>& entrypoints() const noexcept { return entrypoints_; }
  const std::unordered_map<std::uint32_t, ExprId>& rule_definitions() const noexcept { return rule_definitions_; }
  const std::vector<NativeRuleDescriptor>& native_rules() const noexcept { return native_rules_; }
  bool memoization_eligible(RuleId rule) const noexcept { return memo_rules_.contains(rule.value); }
private:
  friend class GrammarBuilder;
  LanguageKey language_;
  TokenNamespace tokens_{};
  std::vector<Expression> expressions_;
  std::unordered_map<std::string, RuleId> entrypoints_;
  std::unordered_map<std::uint32_t, ExprId> rule_definitions_;
  std::vector<NativeRuleDescriptor> native_rules_;
  std::set<std::uint32_t> memo_rules_;
  std::string fingerprint_;
};
class GrammarBuilder final {
public:
  explicit GrammarBuilder(LanguageKey key);
  GrammarBuilder(const GrammarBuilder&) = delete;
  GrammarBuilder& operator=(const GrammarBuilder&) = delete;
  GrammarBuilder(GrammarBuilder&& other);
  GrammarBuilder& operator=(GrammarBuilder&& other);
  // Bind the frontend's numeric token identities to this pinned grammar.
  void set_token_namespace(TokenNamespace tokens);
  RuleHandle declare_rule(std::string name, RuleId id);
  void define(RuleHandle rule, ExprId expression);
  void register_native(NativeRuleDescriptor descriptor);
  void register_native(NativeRuleDescriptor descriptor, parse::NativeCallback callback,
                       std::shared_ptr<const void> lifetime = {});
  void enable_memoization(RuleHandle rule);
  void set_entrypoint(std::string name, RuleHandle rule);
  ExprId token(std::uint32_t kind);
  ExprId literal(std::string bytes);
  ExprId seq(std::vector<ExprId> operands);
  ExprId choice(std::vector<ExprId> operands);
  ExprId optional(ExprId operand);
  ExprId repeat(ExprId operand);
  ExprId repeat(ExprId operand, std::uint32_t min, std::uint32_t max);
  ExprId one_or_more(ExprId operand);
  ExprId and_predicate(ExprId operand);
  ExprId not_predicate(ExprId operand);
  ExprId ref(RuleHandle rule);
  ExprId eof();
  ExprId cut();
  ExprId node(std::uint32_t syntax_kind, ExprId operand);
  ExprId native(NativeRuleId id);
  ExprId recover(ExprId operand, RecoveryProfile profile);
  ValidationReport validate() const;
  std::shared_ptr<const FrozenGrammar> freeze(const ValidationReport& ignored = {}) const;
private:
  struct Rule { RuleId id; std::string name; bool defined{}; ExprId definition{}; };
  ExprId add(Expression expr);
  void own(ExprId expression) const;
  void own(RuleHandle rule) const;
  LanguageKey language_;
  TokenNamespace tokens_{};
  std::uint64_t owner_;
  std::vector<Expression> expressions_;
  std::vector<Rule> rules_;
  std::vector<NativeRuleDescriptor> natives_;
  std::set<std::uint32_t> memo_rules_;
  std::unordered_map<std::string, RuleId> entrypoints_;
};
} // namespace upe::grammar
