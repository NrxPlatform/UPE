#include "upe/grammar.hpp"
#include <algorithm>
#include <utility>
#include <atomic>
#include <locale>
#include <iomanip>
#include <set>
#include <sstream>
#include <stdexcept>
#include <unordered_set>

namespace upe::grammar {
namespace {
std::atomic<std::uint64_t> next_builder{1};
std::string hash_string(const std::string& input) {
  // Reproducible non-cryptographic content fingerprint; versioned by caller.
  std::uint64_t value = 14695981039346656037ULL;
  for (unsigned char c : input) { value ^= c; value *= 1099511628211ULL; }
  std::ostringstream out; out.imbue(std::locale::classic()); out.exceptions(std::ios::badbit | std::ios::failbit); out << "fnv1a64-v2:" << std::hex << std::setw(16) << std::setfill('0') << value;
  return out.str();
}
}
bool ValidationReport::valid() const noexcept {
  return std::none_of(issues.begin(), issues.end(), [](const auto& issue) { return issue.level == Issue::Level::error; });
}
bool ValidationReport::contains(std::string_view code) const noexcept {
  return std::any_of(issues.begin(), issues.end(), [&](const auto& issue) { return issue.code == code; });
}
GrammarBuilder::GrammarBuilder(LanguageKey key) : language_(std::move(key)), owner_(next_builder.fetch_add(1)) {}
GrammarBuilder::GrammarBuilder(GrammarBuilder&& other) : GrammarBuilder(LanguageKey{}) {
  *this = std::move(other);
}
GrammarBuilder& GrammarBuilder::operator=(GrammarBuilder&& other) {
  if (this == &other) return *this;
  language_ = std::exchange(other.language_, LanguageKey{});
  tokens_ = std::exchange(other.tokens_, TokenNamespace{});
  owner_ = std::exchange(other.owner_, next_builder.fetch_add(1));
  expressions_ = std::exchange(other.expressions_, {});
  rules_ = std::exchange(other.rules_, {});
  natives_ = std::exchange(other.natives_, {});
  memo_rules_ = std::exchange(other.memo_rules_, {});
  entrypoints_ = std::exchange(other.entrypoints_, {});
  return *this;
}
void GrammarBuilder::set_token_namespace(TokenNamespace tokens) {
  if (!tokens.language || !tokens.revision || tokens_.language)
    throw std::invalid_argument("missing or duplicate token namespace");
  tokens_ = tokens;
}
void GrammarBuilder::own(ExprId expression) const {
  if (expression.owner_ != owner_) throw std::invalid_argument("GRAM-03: foreign expression");
  if (expression.value >= expressions_.size()) throw std::out_of_range("unknown expression");
}
void GrammarBuilder::own(RuleHandle rule) const {
  if (rule.owner != owner_) throw std::invalid_argument("rule handle belongs to another builder");
}
RuleHandle GrammarBuilder::declare_rule(std::string name, RuleId id) {
  if (name.empty() || id.value == 0) throw std::invalid_argument("rule requires name and nonzero stable id");
  for (const auto& rule : rules_) if (rule.name == name || rule.id.value == id.value) throw std::invalid_argument("duplicate rule name or id");
  rules_.push_back({id, std::move(name), false, {}});
  return {id, owner_};
}
void GrammarBuilder::define(RuleHandle handle, ExprId expression) {
  own(handle);
  own(expression);
  for (auto& rule : rules_) if (rule.id.value == handle.id.value) {
    if (rule.defined) throw std::invalid_argument("rule defined twice");
    rule.defined = true; rule.definition = expression; return;
  }
  throw std::invalid_argument("unknown rule handle");
}
void GrammarBuilder::register_native(NativeRuleDescriptor descriptor) {
  if (descriptor.id.value == 0 || descriptor.stable_name.empty()) throw std::invalid_argument("invalid native descriptor");
  for (const auto& n : natives_) if (n.id.value == descriptor.id.value || n.stable_name == descriptor.stable_name)
    throw std::invalid_argument("duplicate native descriptor");
  natives_.push_back(std::move(descriptor));
}
void GrammarBuilder::register_native(NativeRuleDescriptor descriptor, parse::NativeCallback callback,
                                     std::shared_ptr<const void> lifetime) {
  if (!callback || descriptor.callback || descriptor.lifetime)
    throw std::invalid_argument("invalid or duplicate native callback binding");
  descriptor.callback = callback;
  descriptor.lifetime = std::move(lifetime);
  register_native(std::move(descriptor));
}
void GrammarBuilder::enable_memoization(RuleHandle rule) {
  own(rule);
  if (std::none_of(rules_.begin(),rules_.end(),[&](const Rule& r){return r.id.value==rule.id.value;}))
    throw std::invalid_argument("unknown memoization rule");
  memo_rules_.insert(rule.id.value);
}
void GrammarBuilder::set_entrypoint(std::string name, RuleHandle handle) {
  own(handle);
  if (name.empty()) throw std::invalid_argument("empty entrypoint name");
  const auto it = std::find_if(rules_.begin(), rules_.end(), [&](const Rule& r) { return r.id.value == handle.id.value; });
  if (it == rules_.end() || !entrypoints_.emplace(std::move(name), handle.id).second) throw std::invalid_argument("invalid or duplicate entrypoint");
}
ExprId GrammarBuilder::add(Expression expr) {
  for (const auto operand : expr.operands) own(operand);
  if (expressions_.size() >= UINT32_MAX) throw std::length_error("expression id exhausted");
  ExprId id{static_cast<std::uint32_t>(expressions_.size()), owner_}; expressions_.push_back(std::move(expr)); return id;
}
ExprId GrammarBuilder::token(std::uint32_t kind) { Expression e; e.kind = ExpressionKind::token; e.kind_id = kind; return add(std::move(e)); }
ExprId GrammarBuilder::literal(std::string bytes) { Expression e; e.kind = ExpressionKind::literal; e.bytes = std::move(bytes); return add(std::move(e)); }
ExprId GrammarBuilder::seq(std::vector<ExprId> operands) { Expression e; e.kind = ExpressionKind::sequence; e.operands = std::move(operands); return add(std::move(e)); }
ExprId GrammarBuilder::choice(std::vector<ExprId> operands) { Expression e; e.kind = ExpressionKind::ordered_choice; e.operands = std::move(operands); return add(std::move(e)); }
#define UNARY(name, k) ExprId GrammarBuilder::name(ExprId operand) { Expression e; e.kind = ExpressionKind::k; e.operands = {operand}; return add(std::move(e)); }
UNARY(optional, optional)
UNARY(repeat, repeat)
UNARY(one_or_more, one_or_more)
UNARY(and_predicate, and_predicate)
UNARY(not_predicate, not_predicate)
#undef UNARY
ExprId GrammarBuilder::repeat(ExprId operand, std::uint32_t min, std::uint32_t max) {
  if (min > max) throw std::invalid_argument("invalid bounded repetition range");
  Expression e; e.kind = ExpressionKind::bounded_repeat; e.operands = {operand};
  e.min_occurs = min; e.max_occurs = max; return add(std::move(e));
}
ExprId GrammarBuilder::ref(RuleHandle rule) { own(rule); Expression e; e.kind = ExpressionKind::reference; e.reference = rule; return add(std::move(e)); }
ExprId GrammarBuilder::eof() { Expression e; e.kind = ExpressionKind::eof; return add(std::move(e)); }
ExprId GrammarBuilder::cut() { Expression e; e.kind = ExpressionKind::cut; return add(std::move(e)); }
ExprId GrammarBuilder::node(std::uint32_t kind, ExprId operand) { Expression e; e.kind = ExpressionKind::node; e.kind_id = kind; e.operands = {operand}; return add(std::move(e)); }
ExprId GrammarBuilder::native(NativeRuleId id) { Expression e; e.kind = ExpressionKind::native_rule; e.kind_id = id.value; return add(std::move(e)); }
ExprId GrammarBuilder::recover(ExprId operand, RecoveryProfile profile) {
  if (!profile.error_node_kind ||
      (profile.mode != RecoveryMode::bytes && profile.mode != RecoveryMode::tokens) ||
      (profile.mode == RecoveryMode::bytes && !profile.sync_tokens.empty()) ||
      (profile.mode == RecoveryMode::tokens && !profile.sync_bytes.empty()) ||
      std::find(profile.sync_tokens.begin(), profile.sync_tokens.end(), 0) != profile.sync_tokens.end() ||
      (!profile.missing_kind && (!profile.max_skip_bytes ||
         (profile.mode == RecoveryMode::tokens && !profile.max_skip_tokens))))
    throw std::invalid_argument("invalid recovery profile");
  std::sort(profile.sync_bytes.begin(), profile.sync_bytes.end(),
      [](unsigned char a, unsigned char b) { return a < b; });
  profile.sync_bytes.erase(std::unique(profile.sync_bytes.begin(), profile.sync_bytes.end()),
                           profile.sync_bytes.end());
  std::sort(profile.sync_tokens.begin(), profile.sync_tokens.end());
  profile.sync_tokens.erase(std::unique(profile.sync_tokens.begin(), profile.sync_tokens.end()),
                            profile.sync_tokens.end());
  Expression e; e.kind = ExpressionKind::recovery; e.operands = {operand};
  e.recovery = std::move(profile); return add(std::move(e));
}
ValidationReport GrammarBuilder::validate() const {
  ValidationReport report;
  auto error = [&](std::string code, std::string msg) { report.issues.push_back({Issue::Level::error, std::move(code), std::move(msg)}); };
  auto warning = [&](std::string code, std::string msg) { report.issues.push_back({Issue::Level::warning, std::move(code), std::move(msg)}); };
  if (language_.language.empty() || language_.version.empty() || language_.profile.empty() || language_.revision.empty()) error("GRAM-09", "language/version/profile/revision must be pinned");
  if (entrypoints_.empty()) error("GRAM-02", "no entrypoints");
  std::unordered_map<std::uint32_t, ExprId> definitions;
  for (const auto& rule : rules_) {
    if (!rule.defined) error("GRAM-02", "undefined rule: " + rule.name);
    else definitions.emplace(rule.id.value, rule.definition);
  }
  // Native metadata is validated at freeze and enforced by the bounded runtime context.
  for (const auto& n : natives_) {
    if ((n.side_effects != NativeSideEffects::none && n.side_effects != NativeSideEffects::transactional &&
         n.side_effects != NativeSideEffects::external) ||
        (n.context != NativeContextPolicy::none && n.context != NativeContextPolicy::checkpointed &&
         n.context != NativeContextPolicy::external) ||
        (n.input_mode != parse::NativeInputMode::any && n.input_mode != parse::NativeInputMode::bytes &&
         n.input_mode != parse::NativeInputMode::tokens) ||
        (n.lifetime && !n.callback) || (n.callback && !n.supports_rollback))
      error("GRAM-11", "invalid native execution contract: " + n.stable_name);
    if (n.side_effects == NativeSideEffects::external)
      error("GRAM-11", "external native effects cannot be backtracked safely: " + n.stable_name);
    if (!n.cancellation_safe)
      error("GRAM-11", "native must support cancellation: " + n.stable_name);
    if ((n.side_effects == NativeSideEffects::transactional ||
         n.context == NativeContextPolicy::checkpointed) && !n.supports_rollback)
      error("GRAM-11", "stateful native must support rollback: " + n.stable_name);
    if (n.context == NativeContextPolicy::external)
      error("GRAM-11", "external native context cannot be checkpointed: " + n.stable_name);
    if (n.memoizable && (n.side_effects != NativeSideEffects::none ||
                         n.context != NativeContextPolicy::none || !n.supports_rollback))
      error("GRAM-12", "memoization requires pure, context-free, rollback-safe native: " + n.stable_name);
  }
  for (std::size_t i = 0; i < expressions_.size(); ++i) {
    const auto& expr = expressions_[i];
    for (const auto operand : expr.operands) if (operand.value >= expressions_.size()) error("GRAM-02", "invalid expression operand at " + std::to_string(i));
    if (expr.kind == ExpressionKind::reference && (!definitions.contains(expr.reference.id.value) || expr.reference.owner != owner_)) error("GRAM-02", "undefined/foreign rule reference");
    if ((expr.kind == ExpressionKind::token || expr.kind == ExpressionKind::node) && expr.kind_id == 0) error("GRAM-07", "zero kind id");
    if (expr.kind == ExpressionKind::native_rule && std::none_of(natives_.begin(), natives_.end(), [&](const auto& n) { return n.id.value == expr.kind_id; })) error("GRAM-07", "unregistered native rule");
    if (expr.kind == ExpressionKind::literal && expr.bytes.empty()) error("GRAM-07", "empty literal");
    if ((expr.kind == ExpressionKind::ordered_choice || expr.kind == ExpressionKind::sequence) && expr.operands.empty()) error("GRAM-02", "empty sequence or choice");
    if (expr.kind == ExpressionKind::native_rule) for (const auto& n : natives_) if (n.id.value == expr.kind_id && !n.consumes_input_contract) error("GRAM-08", "native rule lacks source contract");
  }
  // Reverse all expression dependencies once. Both memo eligibility and
  // nullable propagation use worklists instead of repeated graph traversals.
  const auto count = expressions_.size();
  using Index = std::uint32_t;
  std::vector<bool> unsafe(count);
  {
    std::vector<std::vector<Index>> parents(count);
    std::vector<Index> work;
    for (std::size_t i=0;i<count;++i) {
      const auto id=static_cast<Index>(i);
      const auto& e=expressions_[i];
      bool blocked=e.kind==ExpressionKind::native_rule || e.kind==ExpressionKind::cut ||
                   e.kind==ExpressionKind::recovery;
      for (auto child:e.operands) {
        if (child.value<count) parents[child.value].push_back(id);
        else blocked=true;
      }
      if (e.kind==ExpressionKind::reference) {
        const auto it=definitions.find(e.reference.id.value);
        if (it!=definitions.end() && it->second.value<count) parents[it->second.value].push_back(id);
        else blocked=true;
      }
      if (blocked) { unsafe[i]=true; work.push_back(id); }
    }
    while (!work.empty()) {
      const auto id=work.back(); work.pop_back();
      for (auto parent:parents[id]) if (!unsafe[parent]) {
        unsafe[parent]=true; work.push_back(parent);
      }
    }
  }
  for (auto rule:memo_rules_) {
    const auto it=definitions.find(rule);
    if (it==definitions.end() || it->second.value>=count || unsafe[it->second.value])
      error("GRAM-13","memoization rule reaches cut, recovery, native or unresolved graph: "+std::to_string(rule));
  }

  // Least fixed point: each nullable expression is discovered once. For a
  // sequence, all operands must become nullable; a choice needs only one.
  // Dependency occurrences (including duplicates) are counted individually.
  std::vector<bool> nullable(count);
  {
    std::vector<std::vector<Index>> parents(count);
    std::vector<std::size_t> needs(count,1);
    std::vector<Index> work;
    auto mark=[&](Index id) {
      if (!nullable[id]) { nullable[id]=true; work.push_back(id); }
    };
    for (std::size_t i=0;i<count;++i) {
      const auto id=static_cast<Index>(i);
      const auto& e=expressions_[i];
      auto depend=[&](ExprId child) {
        if (child.value<count) parents[child.value].push_back(id);
      };
      switch (e.kind) {
        case ExpressionKind::eof: case ExpressionKind::cut: case ExpressionKind::optional:
        case ExpressionKind::repeat: case ExpressionKind::and_predicate:
        case ExpressionKind::not_predicate: mark(id); break;
        case ExpressionKind::sequence:
          needs[i]=e.operands.size();
          if (!needs[i]) mark(id);
          for (auto child:e.operands) depend(child);
          break;
        case ExpressionKind::ordered_choice:
          for (auto child:e.operands) depend(child);
          break;
        case ExpressionKind::bounded_repeat:
          if (!e.min_occurs) { mark(id); break; }
          if (!e.operands.empty()) depend(e.operands.front());
          break;
        case ExpressionKind::recovery:
          if (e.recovery.missing_kind) { mark(id); break; }
          if (!e.operands.empty()) depend(e.operands.front());
          break;
        case ExpressionKind::node: case ExpressionKind::one_or_more:
          if (!e.operands.empty()) depend(e.operands.front());
          break;
        case ExpressionKind::reference: {
          const auto it=definitions.find(e.reference.id.value);
          if (it!=definitions.end()) depend(it->second);
          break;
        }
        case ExpressionKind::native_rule: {
          const auto it=std::find_if(natives_.begin(),natives_.end(),[&](const auto& n){return n.id.value==e.kind_id;});
          if (it!=natives_.end() && it->may_match_empty) mark(id);
          break;
        }
        default: break;
      }
    }
    while (!work.empty()) {
      const auto id=work.back(); work.pop_back();
      for (auto parent:parents[id]) if (!nullable[parent] && --needs[parent]==0) mark(parent);
    }
  }
  for (const auto& expr : expressions_) if ((expr.kind == ExpressionKind::repeat || expr.kind == ExpressionKind::one_or_more) && !expr.operands.empty() && expr.operands.front().value < nullable.size() && nullable[expr.operands.front().value]) error("GRAM-05", "nullable repeated operand");

  // First-call expression graph, including reference edges to definitions.
  // Non-reference construction edges are acyclic. A cycle through a reference
  // is a first-call recursion cycle; peel the directed graph iteratively.
  {
    std::vector<std::vector<Index>> edges(count);
    std::vector<std::size_t> indegree(count);
    for (std::size_t i=0;i<count;++i) {
      const auto& e=expressions_[i];
      auto add=[&](ExprId child) {
        if (child.value<count) {
          edges[i].push_back(child.value);
          ++indegree[child.value];
        }
      };
      if (e.kind==ExpressionKind::reference) {
        const auto it=definitions.find(e.reference.id.value);
        if (it!=definitions.end()) add(it->second);
      } else if (e.kind!=ExpressionKind::bounded_repeat || e.max_occurs!=0) {
        for (auto child:e.operands) {
          add(child);
          if (e.kind==ExpressionKind::sequence &&
              (child.value>=count || !nullable[child.value])) break;
        }
      }
    }
    std::vector<Index> work;
    for (std::size_t i=0;i<count;++i) if (!indegree[i]) work.push_back(static_cast<Index>(i));
    std::size_t visited=0;
    while (!work.empty()) {
      const auto id=work.back(); work.pop_back(); ++visited;
      for (auto child:edges[id]) if (--indegree[child]==0) work.push_back(child);
    }
    if (visited!=count) error("GRAM-04","left recursion detected in first-call graph");
  }
  // Cut scope has two possible states per expression. Shared visited state
  // across entrypoints is safe because the state fully determines validation.
  {
    std::vector<unsigned char> seen(count);
    std::vector<std::pair<ExprId,bool>> work;
    auto visit=[&](ExprId id,bool in_choice) {
      if (id.value>=count) return;
      const auto bit=static_cast<unsigned char>(in_choice ? 2 : 1);
      if (!(seen[id.value]&bit)) {
        seen[id.value]|=bit; work.emplace_back(id,in_choice);
      }
    };
    for (const auto& entry:entrypoints_) {
      const auto it=definitions.find(entry.second.value);
      if (it!=definitions.end()) visit(it->second,false);
    }
    while (!work.empty()) {
      const auto [id,in_choice]=work.back(); work.pop_back();
      const auto& e=expressions_[id.value];
      if (e.kind==ExpressionKind::cut && !in_choice) error("GRAM-06","cut without choice scope");
      for (auto child:e.operands) visit(child,in_choice || e.kind==ExpressionKind::ordered_choice);
      if (e.kind==ExpressionKind::reference) {
        const auto it=definitions.find(e.reference.id.value);
        if (it!=definitions.end()) visit(it->second,in_choice);
      }
    }
  }
  // Reachability includes calls after consuming prefixes, unlike left recursion.
  std::set<std::uint32_t> reached;
  std::vector<bool> seen(expressions_.size());
  std::vector<ExprId> pending;
  auto enqueue = [&](RuleId rule) {
    if (reached.insert(rule.value).second && definitions.contains(rule.value))
      pending.push_back(definitions.at(rule.value));
  };
  for (const auto& entry : entrypoints_) enqueue(entry.second);
  while (!pending.empty()) {
    const auto id = pending.back().value;
    pending.pop_back();
    if (id >= seen.size() || seen[id]) continue;
    seen[id] = true;
    const auto& expr = expressions_[id];
    if (expr.kind == ExpressionKind::reference) enqueue(expr.reference.id);
    pending.insert(pending.end(), expr.operands.begin(), expr.operands.end());
  }
  for (const auto& rule : rules_) if (!reached.contains(rule.id.value)) warning("GRAM-10", "unreachable rule: " + rule.name);
  return report;
}
std::shared_ptr<const FrozenGrammar> GrammarBuilder::freeze(const ValidationReport&) const {
  const auto report = validate();
  if (!report.valid()) throw std::logic_error("cannot freeze invalid grammar");
  auto frozen = std::make_shared<FrozenGrammar>();
  frozen->tokens_ = tokens_;
  frozen->language_ = language_; frozen->expressions_ = expressions_;
  frozen->entrypoints_ = entrypoints_; frozen->native_rules_ = natives_; frozen->memo_rules_ = memo_rules_;
  for (const auto& rule : rules_) frozen->rule_definitions_.emplace(rule.id.value, rule.definition);
  std::ostringstream signature;
  signature.imbue(std::locale::classic());
  signature.exceptions(std::ios::badbit | std::ios::failbit);
  auto field = [&](const std::string& value) { signature << value.size() << ':' << value; };
  field(language_.language); field(language_.version); field(language_.profile); field(language_.revision);
  if (tokens_.language) signature << "T" << tokens_.language << ':' << tokens_.revision << ';';
  for (const auto& r : rules_) {
    signature << "R" << r.id.value << ':'; field(r.name); signature << ':' << r.definition.value << ';';
  }
  for (const auto& n : natives_) {
    signature << "H" << n.id.value << ':'; field(n.stable_name);
    signature << ':' << n.may_match_empty << ':' << n.consumes_input_contract
    << ':' << static_cast<int>(n.side_effects) << ':' << static_cast<int>(n.context)
    << ':' << n.cancellation_safe << ':' << n.supports_rollback << ':'
    << n.memoizable << ':' << n.declared_lookahead_bytes << ';';
  }
  // Code addresses/lifetime handles are never fingerprinted. A changed hook
  // implementation requires a new pinned frontend/grammar revision.
  for (const auto& n : natives_) if (n.callback || n.input_mode != parse::NativeInputMode::any)
    signature << "N" << n.id.value << ':' << bool(n.callback) << ':' << static_cast<int>(n.input_mode) << ';';
  for (auto rule : memo_rules_) signature << "M" << rule << ';';
  for (const auto& e : expressions_) {
    signature << "E" << static_cast<int>(e.kind) << ':' << e.kind_id << ':' << e.reference.id.value << ':' << e.bytes.size() << ':' << e.bytes << ':';
    for (auto operand : e.operands) signature << operand.value << ',';
    if (e.kind == ExpressionKind::bounded_repeat) signature << "B" << e.min_occurs << ':' << e.max_occurs;
    if (e.kind == ExpressionKind::recovery) {
      const auto& p = e.recovery;
      signature << "V" << static_cast<int>(p.mode) << ':' << p.error_node_kind << ':'
        << p.max_skip_bytes << ':' << p.max_skip_tokens << ':' << p.missing_kind << ':'
        << p.sync_bytes.size() << ':' << p.sync_bytes << ':';
      for (auto k : p.sync_tokens) signature << k << ',';
    }
    signature << ';';
  }
  std::vector<std::pair<std::string, RuleId>> sorted(entrypoints_.begin(), entrypoints_.end());
  std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
  for (const auto& entry : sorted) {
    signature << "P"; field(entry.first); signature << ':' << entry.second.value << ';';
  }
  frozen->fingerprint_ = hash_string(signature.str());
  return frozen;
}
} // namespace upe::grammar
