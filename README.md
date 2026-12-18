# Universal Parsing Engine (UPE)

A native C++ project to build an independently implemented, multi-language syntax parsing engine. The long-term goal is **complete, lossless syntax parsing** for explicitly versioned languages, with a shared parsing runtime and language-specific frontends. Semantic analysis is a separate layer.

> **Phase 2, S2.4.** The owned PEG interpreter supports transactional native recognition callbacks, cooperative cancellation and opt-in selective memoization for eligible rules, in addition to bounded lossless recovery. Valid and recovered results remain distinct. See the [checklist](docs/phase2-checklist.md) and [local evidence](docs/phase2-acceptance-audit.md) for scope and outstanding gates.

## Architecture direction

- C++20 implementation and C++-authored grammar specifications.
- An owned PEG-based runtime, with specialized native parsing algorithms where required.
- A lossless concrete syntax tree (CST) and optional language-specific typed AST views.
- Separate syntax parsing and semantic analysis.
- One pinned language version per frontend initially; external parsers may be used for development-time conformance comparisons, not as production parser dependencies.
- Incremental parsing is a future optimization, not a current feature.

The planned language coverage includes Python, C, C++, JavaScript, TypeScript, Java, Go, Rust, HTML5, CSS, XML, Markdown, SQL (beginning with a PostgreSQL dialect), Cypher, JSON, YAML, TOML, Bash, CMake, and Jinja2. **These are roadmap targets, not currently supported languages.**

## Requirements

- A C++20-capable compiler.
- CMake 3.20 or newer.
- CTest (included with CMake).

The runtime has no third-party parser dependency. Use Bash for the optional test runner.

## Try the PEG runtime

Link your C++20 target to `upe_peg_runtime` (alias `parser_runtime`). This complete example matches the second alternative after the first consumes a common prefix and fails.

```cpp
#include "upe/peg.hpp"
#include <iostream>

int main() {
  const upe::grammar::LanguageKey key{"example", "1", "document", "r1"};
  upe::grammar::GrammarBuilder g(key);
  g.set_token_namespace({10, 1});
  auto root = g.declare_rule("document", {1});
  auto a = g.literal("a");
  auto ab = g.seq({a, g.literal("b")});
  auto ac = g.seq({a, g.literal("c")});
  g.define(root, g.choice({ab, ac}));
  g.set_entrypoint("main", root);

  auto source = upe::SourceSnapshot::create("ac", "sample", 1);
  auto result = upe::parse::parse_full(
      upe::SourceSlice(source, {0, source->size()}), g.freeze(),
      upe::parse::Scannerless{1}, {key, "main", 100, {}});
  if (result.outcome.status != upe::parse::Status::success) return 1;
  std::cout << result.tree->reconstruct() << '\n';
}
```

- Pass the exact frozen language key, entrypoint and a nonzero root syntax kind. Bind a nonzero numeric token language and revision before freeze. This mapping also qualifies the literal kind in byte mode.
- Use `Scannerless{literal_kind}` for exact byte literals or `TokenInput{elements}` for eager tokens. The borrowed elements must cover the selected slice contiguously on the identical snapshot. Trivia is preserved and skipped during recognition. Error elements cannot match regular tokens. Synthetic inputs are rejected.
- Every successful parse consumes the selected slice completely, even without an explicit EOF expression. The result owns the snapshot and grammar. Byte spans are absolute. The token cursor counts physical elements including trivia and stays zero in byte mode.
- The runtime supports sequence, ordered choice, references, EOF, node wrappers, mode-appropriate terminals, optional, zero-or-more, one-or-more, bounded repetition, positive/negative lookahead and cut. Repetition is greedy and never gives back successful iterations. Use `g.repeat(expr, min, max)` for finite inclusive occurrence bounds (including zero); finite nullable bodies are allowed, but unbounded nullable bodies are rejected.
- A cut commits the nearest dynamically enclosing choice. Committed failures cannot fall through alternatives or be swallowed by optional/repetition. Lookahead always restores speculative state, including cuts and expectation candidates; a negative probe succeeds only on ordinary mismatch. A committed failure inside a probe makes the probe fail ordinarily without exporting the commitment.
- Use `ContextualInput{next, initial_modes, initial_indents}` for token-oriented grammars that require contextual lexing. The trusted function pointer `next` receives the selected source slice and read-only lexer state, returning a `LexedToken` containing one physical element and its next state. Each element must consume at least one byte within the slice, on the same snapshot and token namespace. Mode and indentation changes commit only on consumption and are restored on rollback. Callbacks must be deterministic, have no external side effects, and may be invoked repeatedly at the same state. Zero-width lexical events and mixed byte/token modes are not yet supported. Trusted native hooks use the bounded context described below.
- Unsupported reachable operators or configurations return `unsupported_configuration`. Ordinary syntax mismatches return `no_match` (PEG-001); committed failures return `committed_failure` (PEG-002). Malformed lexer results and exceptions return `internal_error`. Full matches publish a tree; a full repaired match returns `recovered` with error diagnostics (PEG-003), never `success`. Incomplete or resource/internal failures publish no tree.
- Use builder-returned expression handles. The builder is movable and noncopyable. Handles follow a move. Recompile C++ consumers after applying this stage.

## Explicit recovery and CST inspection

Recovery is a native grammar combinator, configured by a frozen profile. For example, inside a scannerless assignment rule:

```cpp
upe::grammar::RecoveryProfile value;
value.error_node_kind = 80;
value.sync_bytes = ";";       // synchronize on this byte or slice EOF
value.max_skip_bytes = 32;
value.missing_kind = 2;       // insert one zero-width expected token

auto assignment = g.seq({
    g.literal("a="),
    g.recover(g.literal("b"), value),
    g.literal(";")
});
```

- Recovery first attempts the operand normally. Only an explicitly declared boundary repairs syntax mismatch (ordinary or committed); it never catches resource, unsupported or internal failures.
- A failing operand rolls back to boundary entry. Panic-mode recovery retains skipped source in a marked error node, stops before the synchronization delimiter (or at the slice end), and optionally appends one missing token. It does not retry the operand or pretend the skipped region was valid syntax.
- In token mode assign `value.mode = RecoveryMode::tokens` and use `sync_tokens` instead of `sync_bytes`. Only matching regular token kinds synchronize; trivia and lexical errors do not. Skipped trivia remains trivia, other skipped tokens retain their original identities as error leaves.
- The profile bounds skipped bytes and, in token mode, physical elements (including trivia); EOF is always a synchronization point. A boundary which is already at sync with no insertion cannot advance and propagates its original failure. Every attempted boundary, skipped unit and insertion counts against the session recovery action budget. Insertions also have a separate global limit. A profile or global limit violation is `limit_exceeded` with `budget_recovery`.
- Choose recovery boundaries deliberately (usually after a distinguishing prefix/cut). In an ordinary PEG choice, the first repaired alternative that ultimately succeeds wins just as any successful alternative does. A repair in a subsequently abandoned branch rolls back its CST and diagnostic, but not its budget charges. Repairing a failure does not erase a cut that committed an enclosing caller. Lookahead evaluates strict recognition without activating recovery, and `ParseOptions::recover_errors = false` disables recovery for the entire parse.
- A recovered result has `outcome.complete == true`, `outcome.status == Status::recovered`, an immutable tree and PEG-003 diagnostics. The diagnostic recovery metadata records the original failure offset, expected descriptions, skipped absolute range, insertion kind (if any), and committed-failure provenance. Inserted tokens use the frozen numeric namespace; they consume no physical elements or bytes. On incomplete parse failure the entire document rolls back and only the terminal failure is published (no partial tree).
- Red views expose `leaf()` (retaining lexical value), `is_error()`, `is_missing()`, `bytes()`, `snapshot()`, `parent()`, `child_index()` and `children()`. `kind()` continues to return the structural syntax kind (zero for a leaf); use `leaf().kind()` for qualified lexical identity. The root and each leaf retain absolute ranges. The flat green tree remains parentless.

A small opt-in CLI demonstrates the synthetic grammar for repeated `a=b;` assignments and CRLF/LF separators. It does not advertise support for any roadmap language. In particular, an unrecognized leading BOM or arbitrary prefix outside a declared assignment recovery boundary may produce no tree; binary fidelity is guaranteed when a full clean/recovered tree exists.

```sh
cmake -S . -B build/debug -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON
cmake --build build/debug --target parser_cli -j 2
printf 'a=;a=b;\n' > demo.txt
build/debug/parser_cli dump demo.txt
build/debug/parser_cli reconstruct demo.txt > reconstructed.txt
cmp demo.txt reconstructed.txt
build/debug/parser_cli dump demo.txt --strict
```

Dump output includes absolute spans, element classes, qualified token kinds and hexadecimal leaf bytes. Reconstruction writes only original bytes to stdout; statuses and diagnostics go to stderr. The exit code is 0 (clean syntax), 1 (recovered or syntax failure), or 2 (usage, I/O, unsupported, resource, or internal failure). Exit code 1 is expected for the recovered demo above, even when reconstruction is exact.

## Native recognition hooks

A hook is a C++ function registered before freeze. It receives a borrowed, restricted `NativeParseContext` rather than the source snapshot or mutable parser internals. For example, a scannerless decimal recognizer:

```cpp
upe::parse::NativeResult decimal(upe::parse::NativeParseContext& ctx) {
  upe::ByteOffset length = 0;
  while (auto ch = ctx.peek_byte(length)) {
    if (*ch < '0' || *ch > '9') break;
    ++length;
  }
  if (!length) return {upe::parse::NativeMatch::no_match, "decimal digits"};
  ctx.start_node(30);
  ctx.consume_bytes(length, 9); // frontend token kind
  ctx.finish_node();
  return {upe::parse::NativeMatch::match};
}
```

Inside a grammar builder's construction code:

```cpp
upe::grammar::NativeRuleDescriptor desc;
desc.id = {1};
desc.stable_name = "decimal";
desc.input_mode = upe::parse::NativeInputMode::bytes;
g.register_native(desc, &decimal);
auto integer = g.native({1});
```

- The binding and optional `shared_ptr<const void>` frontend lifetime pin are retained by the frozen grammar. Metadata-only native declarations still freeze for Phase 1 compatibility, but a reachable unbound native rule is rejected at parse preflight. Callback addresses and pins are not fingerprinted; bump the pinned grammar/frontend revision when changing callback semantics.
- Every operation charges work and polls cancellation. Byte/token accesses and consumption are checked against the selected slice and the declared input mode. A nonzero `declared_lookahead_bytes` is an enforced maximum physical read/consume extent from hook entry in S2.4; zero means slice and work bounds only. Native token peeks return physical identities, ranges and classes; `peek_token_text()` returns owned spelling and charges work per byte. Token hooks explicitly handle trivia. A lexical error cannot be consumed as clean syntax.
- Hooks may emit balanced structural nodes and consume source-backed leaves. They cannot close a caller node, insert synthetic leaves, commit a cut, directly publish diagnostics, or bypass the current transaction. Ordinary mismatch rolls back partial effects and contributes a failure candidate. A non-nullable hook returning success without byte progress is an internal error. Hook exceptions, contract violations and sticky fatal budget/cancellation errors cannot become ordinary PEG mismatch even when caught within the callback.
- Native context reads require `NativeContextPolicy::checkpointed`; additional writes require `NativeSideEffects::transactional`. Context values are append-only; contextual input also supports mode/indent stack access and pushes/pops. These effects roll back through alternatives and predicates. `none` still permits ordinary transactional recognition output (nodes and consumed leaves), but not undeclared extra context effects. Recovery remains an explicit grammar boundary outside the hook.
- Set `ParseOptions::cancellation` to a host-owned C++20 `std::stop_token` from a `std::stop_source`. Cancellation is polled in the interpreter and before/after callbacks, and can be requested during execution. CPU-only native loops must call `ctx.step()`. Native functions and contextual lexer callbacks are trusted, not sandboxed or forcibly preemptible; never retain the borrowed context or perform irreversible/external mutable effects. Nested PEG invocation from a callback, direct native recovery emission, cross-mode dispatch and dynamic plugin loading are not part of this first capability interface.

## Selective memoization

Memoization is off by default. Opt in to individual declared rules, then enable caching for a parse:

```cpp
auto atom = g.declare_rule("atom", {2});
g.define(atom, g.node(40, g.literal("a")));
g.enable_memoization(atom);

auto ref = g.ref(atom);
g.define(root, g.seq({g.and_predicate(ref), ref}));
g.set_entrypoint("main", root);
auto frozen = g.freeze();

// In the caller:
options.memo.enabled = true;
options.memo.max_entries = 4096;
options.memo.max_bytes = 4 * 1024 * 1024;
```

The lookahead and consuming reference can share recognition at the same input position. Inspect `result.memo.hits`, `misses`, `stores`, `entries`, `bytes`, `capacity_skips`, `budget_bypasses` and `context_bypasses` after the parse.

- Only opted-in rule references are considered. Freeze rejects a request reaching native, cut or recovery expressions (including transitively through other rules). Native descriptor `memoizable` is still a metadata promise, not a proven replay contract. The runtime bypasses caching for contextual adapters or nonempty opaque session context. The root definition executed directly as the entrypoint is not a memoized reference.
- Every table is local to one immutable source slice, frozen grammar, entrypoint, input adapter and options. The key adds the rule ID, absolute byte position and physical token cursor. No cross-parse/revision reuse exists; eligible rules cannot read context/modes or emit recovery/cut/native effects.
- An entry owns success or ordinary failure, local expectations and causal failure changes, end position/cursor, and live CST events/leaves with fragment-relative indices. Replay rebases leaf indices and participates in normal transactions, including probes. Fatal outcomes are not stored.
- Hits charge the original logical work, event count (including discarded events) and relative peak evaluator depth. If headroom is insufficient, evaluation runs normally to preserve the exact limit outcome/offset. This saves real recognition work while preserving the logical budget contract, not an asymptotic performance guarantee. Logical cancellation timing is cooperative and may differ with actual execution time.
- The bounded table stops admitting new entries at either entry or accounted-byte capacity. Existing entries remain reusable; capacity misses run the ordinary evaluator. The byte accounting covers entry/key, index allowance, event/leaf values and expectation payloads, not exact allocator RSS. Test equivalence before extending eligibility or adding eviction/cross-revision reuse.

## Build and test

```sh
bash scripts/test.sh --filter '^peg\.memo\.equivalence$'
bash scripts/test.sh --filter '^(grammar\.ownership|peg\..*|contract\.smoke)$'
bash scripts/test.sh
bash scripts/test.sh --release
ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 bash scripts/test.sh --asan
```

For direct CMake use, build the desired executable before invoking CTest. Each focused test builds independently.

```sh
cmake -S . -B build/debug -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON
cmake --build build/debug --target test_peg_memo_equivalence -j 2
ctest --test-dir build/debug -R '^peg\.memo\.equivalence$' --output-on-failure
cmake --build build/debug --target upe_tests -j 2
ctest --test-dir build/debug --output-on-failure
```

The consolidated architecture lives in the separate project archive `parser_docs.zip`. Repository checklists and audits track implementation evidence.

## Contributing and license

The project is in its initial architecture and implementation stage. Please open an issue before undertaking substantial changes to core contracts or grammar APIs.

**License not yet selected.** Before inviting contributions or accepting pull requests, add a `LICENSE` file and document the contribution terms. Publishing a repository publicly does not by itself grant others permission to reuse or redistribute its code.
