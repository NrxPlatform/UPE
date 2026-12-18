#pragma once
#include "upe/cst_builder.hpp"
#include "upe/grammar.hpp"
#include "upe/parse_contract.hpp"
#include <variant>

namespace upe::parse {
// The eager adapter borrows its elements only for the duration of parse_full().
// The scannerless adapter gives matched physical literals a frontend-defined kind.
struct TokenInput { std::span<const LexicalElement> elements; };
struct Scannerless { TokenKind literal_kind{}; };
// A trusted, deterministic lexer computes one physical element and the next
// state. It is called only before the slice end and must account for at least
// one byte. No external effects or mutable global state are allowed. The
// runtime owns and checkpoints the state, including modes and indentation.
struct LexedToken {
  LexicalElement element;
  LexerState next_state;
};
using LexNext = LexedToken (*)(const SourceSlice&, const LexerState&);
struct ContextualInput {
  LexNext next{};
  std::vector<std::uint32_t> initial_modes;
  std::vector<std::uint32_t> initial_indents;
};
using Input = std::variant<Scannerless, TokenInput, ContextualInput>;

struct ParseOptions {
  grammar::LanguageKey language;
  std::string entrypoint;
  SyntaxKind root_kind{};
  BudgetLimits limits{};
  bool recover_errors{true}; // only explicitly declared recovery boundaries
};

struct ParseResult {
  SourceSlice input;
  std::shared_ptr<const grammar::FrozenGrammar> grammar;
  std::string entrypoint;
  Outcome outcome;
  ByteRange consumed; // absolute bytes, empty at the slice origin on failure
  std::shared_ptr<const FlatGreenTree> tree;
  std::vector<Diagnostic> diagnostics;
  BudgetState budget;
};

// Requires a pinned language key and a frozen token namespace. The entire slice
// must match. token_cursor counts physical input elements (including trivia)
// in eager or contextual token mode and stays zero in scannerless mode.
ParseResult parse_full(SourceSlice source, std::shared_ptr<const grammar::FrozenGrammar> grammar,
                       Input input, const ParseOptions& options);
} // namespace upe::parse
