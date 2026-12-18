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
using Input = std::variant<Scannerless, TokenInput>;

struct ParseOptions {
  grammar::LanguageKey language;
  std::string entrypoint;
  SyntaxKind root_kind{};
  BudgetLimits limits{};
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
// in token mode and stays zero in scannerless mode.
ParseResult parse_full(SourceSlice source, std::shared_ptr<const grammar::FrozenGrammar> grammar,
                       Input input, const ParseOptions& options);
} // namespace upe::parse
