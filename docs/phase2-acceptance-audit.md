# Phase 2 acceptance audit — S2.1

**2026-12-18 · Local implementation evidence.** Maintainer acceptance and exact-revision CI are pending. No Git metadata accompanied the ZIP. Branch, SHA, upstream worktree state and GitHub Actions results are unverified. The architecture baseline remains separate.

| Input | SHA-256 |
|---|---|
| universal_parser_engine.zip | `a90f272ead1ceb5b6c0fb38c5f3674ecf9b5dc6e4159663377af8b437119dadc` |
| parser_docs.zip | `ce4ab41b8f97805ba29714ae8007c3d30e410b6860d1efd3f2410e91f148d7c4` |

## Local execution

Linux x86_64, Debian 13, CMake/CTest 3.31.6, Unix Makefiles, C++20 (`-std=gnu++20`), `-Wall -Wextra -Wpedantic -Werror`. The local build used the source ZIP plus the S2.1 overlay. All four configurations built `upe_tests` and ran all 25 previous registrations and seven additions. No skips in the passing runs.

| Configuration | Flags and details | CTest |
|---|---|---|
| GCC 14.2 Debug | -g | 32/32 |
| GCC 14.2 Release | -O3 -DNDEBUG | 32/32 |
| GCC 14.2 ASan + UBSan | Debug, -fsanitize=address,undefined -fno-omit-frame-pointer, halt on error, detect_leaks=0 | 32/32 |
| Clang 19.1.7 Debug | Clang driver bundled with Zig 0.14.1, GNU/Linux x86_64 target, system libstdc++, -g | 32/32 |

**Leak check blocked.** A separate run with detect_leaks=1 failed at LeakSanitizer shutdown for all 32 executables. The verbose probe reported thread attachment denied (errno 1). Leak safety remains unverified. Repeat on a host that supports LeakSanitizer.

## Evidence by test

All fixtures are original synthetic cases. No external parser, corpus, random generator, fuzz campaign or performance measurement was used.

| Focused CTest name | Evidence |
|---|---|
| grammar.ownership | CORE-16 partial. Cross-builder index collision, all operand forms, moves, numeric namespace registration and reproducible fingerprints. |
| peg.bytes | CORE-01/10/11 partial. Reference after consuming prefix, bounded literal and EOF, BOM, NUL, invalid byte, CRLF, empty input, absolute red positions. |
| peg.tokens | CORE-01/05/10/11 partial. Contiguous ownership, identity rejection, trivia rollback, lexical errors, tied expectations, input-vector lifetime. |
| peg.configuration | CORE-16 partial. Missing or mismatched settings, entrypoint-specific input modes, unsupported operators in untried branches. |
| peg.choice | CORE-01/02 and early CORE-05/15. Ordered fallback on ac, rollback of node and leaf output, first-success ties, prefix rejection, repeated results. |
| peg.limits | CORE-14 partial. Right recursion on 3,000 bytes, expression depth, step and event thresholds, diagnostic exhaustion and monotonic charges. |
| peg.equivalence | CORE-01/02. Enumerated all 511 strings over a and b of lengths 0–8. Compared both adapters with a separate ordered-prefix oracle. Five matches per adapter. Checked successful tree shape and reconstruction, and matching failure positions. |

A clean verbose build of test_peg_choice compiled only tests/test_peg_choice.cpp among test sources and passed 1/1. The repaired contract.smoke filter passed 1/1 from a fresh directory. Combined focused filter passed 8/8. The README example built as an external CMake consumer with BUILD_TESTING=OFF using parser_runtime and printed `ac`.

## Reproduction

Run from the repository root after applying the overlay. Use a fresh build directory for each compiler. The Clang commands assume a locally installed clang++.

```bash
bash scripts/test.sh --filter '^contract\.smoke$'
bash scripts/test.sh --filter '^(grammar\.ownership|peg\..*|contract\.smoke)$'
bash scripts/test.sh --jobs 4
bash scripts/test.sh --release --jobs 4
ASAN_OPTIONS=detect_leaks=0:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 bash scripts/test.sh --asan --jobs 4
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 ctest --test-dir build/asan --output-on-failure
CXX=clang++ cmake -S . -B build/clang-debug -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON
cmake --build build/clang-debug --target upe_tests --parallel 4
ctest --test-dir build/clang-debug --output-on-failure
```

## Boundaries and decisions

- The runtime uses one CstEventBuilder with SessionContracts checkpoints and a physical-leaf mark. The legacy unstructured event API remains available for Phase 1 consumers. Speculative charges survive rollback.
- The numeric namespace is explicitly bound by the frontend. Existing unbound grammar construction and freeze still work. Execution requires binding. Full token and syntax registries remain open.
- A frontend supplies the document root kind and scannerless literal kind. Positions are absolute in the retained snapshot. Token-mode cursor counts physical elements. Literal mismatch diagnostics use the beginning of the failed terminal. Ordinary mismatch publishes a single farthest-expectation diagnostic and no partial tree.
- The work counter charges graph visits, eager stream checks, expression entry, trivia scans and literal comparisons. The depth limit counts active evaluator expressions, including references. Budgeting every allocation, expected-set growth and freeze-time recursive analysis remains open.
- The evaluator rejects reachable unsupported combinators before matching. S2.2–S2.5 cover the remaining executors and hardening. G1/G3, full IR evidence, language correctness and incremental parsing remain unclaimed.

---

# S2.2 — Transactions and control flow

**2026-12-18 · Local implementation evidence, maintainer verification pending.** The maintainer reported S2.1 done and requested S2.2. No raw maintainer test log or Git SHA was provided. The source for this stage was reconstructed from the original source archive above plus the accepted `UPE-S2.1-patch.zip` (SHA-256 `317b08ab1fb562c294972d483d60e3264218fe78e62303eeab870782f648687d`). This stage is one added/modified-file overlay relative to that reconstruction. The architecture ZIP remains unchanged.

## Scope and execution policies

- One transaction coordinates the SessionContracts checkpoint, checked LIFO CST builder checkpoint, and physical leaf boundary at each evaluator frame and the document root. Speculative session diagnostic/event buffers, context, lexical state, cuts and token/byte offsets restore together. Budget charges are monotonic; only depth (current, not peak) unwinds. The legacy standalone SessionContracts checkpoint remains reusable; runtime CST marks are LIFO.
- `optional`, `repeat`, `one_or_more` swallow only ordinary mismatch. Failed attempts roll back; successful iterations stay committed to the sequence (no regex-style iteration surrender). The new `repeat(expr,min,max)` uses finite inclusive 32-bit occurrence bounds, rejects inverted bounds, and fingerprints the bounds. A zero maximum does not evaluate the body. Finite nullable bodies are allowed because their work is bounded by the count and the step budget. Unbounded nullable bodies fail static validation, and an additional runtime zero-progress guard returns internal_error if reached. General reachable-operator validation remains conservative, including within zero-count operands.
- Cut tracks the nearest dynamic choice with a per-choice revision count. Failure after a new cut within an attempt is committed, even after a prior cut at the same choice. A pre-existing cut alone does not turn an ordinary optional/repeat termination into a committed failure. A successful inner choice discards its local commitment. A failed committed branch propagates until an explicit recovery boundary (none exists yet). Terminal committed failure produces PEG-002 at the causal terminal mismatch; earlier abandoned alternatives cannot override it with a farther speculative candidate.
- Both predicates roll back the complete probe, including cut state, leaves, events, cursor and lexical context. Their expectation candidates are isolated. Positive lookahead accepts only a match; negative lookahead accepts only an ordinary mismatch. A committed failure inside either probe is a failed predicate at the probe origin, without exporting the cut; an already committed enclosing alternative can still fail committed as usual. Resource/internal failures propagate, never invert. These details implement the existing speculative-predicate and nearest-choice contracts.
- The contextual adapter is a trusted deterministic physical-token function returning an element and next owned LexerState. On consumption, including trivia, the runtime applies the returned mode/indent stacks. It rejects malformed coverage, namespace/snapshot mismatch, synthetic or zero-width lexical elements, and incorrect next offsets as internal_error. Exceptions are contained as internal_error. No external mutable side effects are allowed. The caller may be probed repeatedly at the same state; it is not invoked at slice EOF. Native grammar hooks, arbitrary mutable side effects, zero-width lexical control events, mixed-mode activation, callback lifetime registration and cooperative cancellation are deferred. S2.4/S2.5 must add enforceable budget/context contracts for native execution; the current runtime cannot preempt an arbitrary callback.
- Active reference calls are guarded by (rule ID, absolute byte position) against same-position recursive reentry. Freeze-time left-recursion/nullable-cycle rejection and expression-depth and work budgets remain in force. Source/grammar ownership and existing byte/token adapters are retained. Only full successful parses return a CST in S2.2; recoverable partial/malformed trees remain S2.3.
- The correctness-first checkpoints copy current lexer stacks and choice state. Deep contextual/nested-choice parses may incur substantial copying. Allocation failures, validation recursion depth, additional memory/context limits, optimization and performance evidence remain S2.5 work. Recompile C++ consumers: the Expression, Checkpoint and Input layouts changed and SessionContracts is now noncopyable to avoid duplicated checkpoint-owner identity.

## Executed tests

Linux x86_64, CMake/CTest 3.31.6, Unix Makefiles, C++20 with warnings as errors. Clean reconstructed source builds; all 32 earlier registrations and seven new registrations ran in each configuration.

| Configuration | Result |
|---|---|
| GCC 14.2 Debug | 39/39 |
| GCC 14.2 Release | 39/39 |
| GCC 14.2 Debug ASan + UBSan, detect_leaks=0, halt_on_error=1 | 39/39 |
| Clang 19.1.7 Debug (Zig 0.14.1 driver, GNU/Linux x86_64, system libstdc++) | 39/39 |

No tests were skipped in these runs. A separate full run with leak checking enabled returned 0/39 at LeakSanitizer shutdown; the focused verbose probe explicitly reported thread attachment denied (errno 1). Leak safety is not verified. Repeat the leak-enabled run on a supported host before closing sanitizer acceptance. No upstream CI or user machine was accessed.

| New CTest registration (independent executable) | Evidence and gate mapping |
|---|---|
| parse.control (test_parse_control) | CORE-05/14: session lexer modes, indentation, context, cursors, sparse cut revision restore, speculative diagnostic/event removal and monotonic charges, isolated expectation buffer. |
| peg.repetition (test_peg_repetition) | CORE-03/05/07/14: counts and greedy semantics, failed attempt rollback, zero max, finite nullable node count, static nullable unbounded rejection, bounds/fingerprint, event limit. |
| peg.predicates (test_peg_predicates) | CORE-04/05/14: positive, negative, nested predicates, successful probe rollback, failed probe expectation isolation, prior candidate preserved, resource propagation. |
| peg.cuts (test_peg_cuts) | CORE-06/04/05: reference cuts caller, successful nested cut locality, nested committed failure, repeat/optional termination after prior cut, second cut, diagnostic precedence, probe confinement, no false negative-probe success. |
| peg.contextual (test_peg_contextual) | CORE-05/04/14: real mode/indent changes during a failed branch and lookahead, trivia coverage, absolute slice coordinates, repeatability, input-state independence, invalid lexer outputs and exceptions, step budget. |
| peg.recursion (test_peg_recursion) | CORE-07/14: mutually recursive nullable prefixes with optional, bounded repeat and predicates; successful consuming recursion and depth-limit outcome. |
| peg.control.oracle (test_peg_control_oracle) | CORE-03/04/05/14: exhaustive 1,023 binary strings of lengths 0–9 against an independently written oracle for a composed grammar, eight matches; successful tree reconstruction and terminal failure isolation; resource outcomes through six control forms. |

Fresh independent build of test_peg_cuts compiled only its own test source (plus necessary libraries), CTest 1/1; seven-test runner filter 7/7. All fixtures are original and synthetic. Dynamic native-driven zero progress and native/recovery interaction are not yet executable; no claim of coverage for those paths. CORE-14 is partial: allocation, input/memo/time limits and cancellation remain open. Full CORE/G1/G3 acceptance remains S2.6; no claims regarding language coverage, incremental parsing, performance targets or production readiness.

## S2.2 reproduction

From the repository root after applying S2.2 to accepted S2.1:

```bash
bash scripts/test.sh --filter '^(parse\.control|peg\.(repetition|predicates|cuts|contextual|recursion|control\.oracle))$' --jobs 4
bash scripts/test.sh --jobs 4
bash scripts/test.sh --release --jobs 4
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 bash scripts/test.sh --asan --jobs 4
CXX=clang++ cmake -S . -B build/clang-debug -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON
cmake --build build/clang-debug --target upe_tests --parallel 4
ctest --test-dir build/clang-debug --output-on-failure
```

If leak detection is unsupported on the host, record the blocker separately and rerun the ASan/UBSan command with detect_leaks=0; do not treat that as leak acceptance. The next implementation stage is S2.3 (lossless CST and explicit recovery boundaries), not memoization or language implementation.

---

# S2.3 — Lossless CST and explicit recovery

**2026-12-18 · Local implementation evidence, maintainer verification pending.** The maintainer reported 39/39 passing on S2.2 and authorized S2.3. The supplied result does not identify compiler, configuration or exact Git revision. Git SHA, branch, worktree cleanliness, and upstream CI remain unverified. The implementation source was reconstructed from the original source and accepted S2.1 overlays identified above, plus accepted `UPE-S2.2-patch.zip` (SHA-256 `198b17d4758066d5afe8cf7caaf770d14a628a47604ac722516eb528df9ccaaa`). The authoritative parser_docs.zip SHA remains unchanged. S2.3 is one added/modified-file overlay, relative to that S2.2 baseline.

## Scope and implementation decisions

- Retain native C++ grammar construction, the owned evaluator, absolute source coordinates, dedicated trivia leaves, flat parentless green storage and the transactional event builder. The builder already supported missing element widths; an explicit error-node event flag now distinguishes recovery containers without reserving a global frontend syntax kind. The shared storage comparison prototype also retains this flag.
- `GrammarBuilder::recover(operand, RecoveryProfile)` owns its profile in the frozen expression, validates mode/error kind/sync kinds/no-op bounds, canonicalizes synchronization sets and fingerprints profile fields. Byte mode uses individual byte delimiters and token mode uses significant token-kind IDs. Profile mode must agree with the entrypoint input adapter, including strict mode. The existing reachability check still rejects an unsupported operator even in an untried recovery body.
- On an ordinary or committed operand mismatch, the operand's entire transaction is restored. Recovery starts at boundary entry, preserves skipped bytes, synchronizes before (does not consume) the delimiter or slice EOF, and optionally inserts one zero-width missing element using the declared kind. The operand is not retried; if a recognized prefix is important, put it outside the recovery boundary. A skip-only boundary at a sync point with no progress propagates its original failure; insertion counts as bounded logical progress. Insertion-capable recovery is statically nullable even if its operand consumes, and is rejected in an otherwise nullable unbounded repeat or recursion cycle. Runtime guards remain in force.
- Token skipping consumes complete validated physical elements, including trivia, with the contextual lexer's next owned state. Trivia preserves its type; other skipped elements become explicit error leaves with original language/revision/kind and span. A lexical error or trivia bearing the delimiter's numeric kind is not a significant synchronizer. In scannerless mode each skipped byte becomes one physical error leaf. Error wrappers are explicitly marked even when they contain only trivia or a missing element. Missing tokens never increment physical token_cursor and never change the source position. Neither adapter accepts zero-width synthetic input elements.
- Each attempted boundary, skipped byte (scannerless) or physical lexical element (token mode), and insertion charges a global recovery action and work allowance. Profile byte limits apply to both modes; token counts apply only to token mode and include trivia. Each insertion also charges the global insertion allowance. Successful repair charges one diagnostic and normal CST event charges. Limits produce `limit_exceeded` / `budget_recovery` (or the existing work/event/diagnostic reason). Defaults are 10,000 recovery actions, 1,000 insertions, 4,096 skipped bytes and 256 skipped tokens per profile. The profile permits at most one insertion per invocation. Speculative charges are never refunded.
- Recovery is opt-in per grammar boundary; `ParseOptions::recover_errors=false` additionally disables all repair. A lookahead probe never activates recovery because it recognizes original syntax, not repaired syntax. Ordinary PEG first-success ordering applies to a repaired branch, so authors should place boundaries after a distinguishing prefix or cut where alternatives overlap. Diagnostic candidates are scoped to the operand, and a repaired branch's diagnostic is stored transactionally until a full tree is published. Failed enclosing alternatives erase their speculative diagnostics and error/missing events, not budget charges. Local inner cut commitment stays local; if the failed operand newly cut an enclosing caller choice, the recovered result preserves that caller commitment. Fatal outcomes are never caught as syntax failures.
- A full repaired match is `Status::recovered`, complete, with a tree and PEG-003 error diagnostics. Recovery metadata gives the causal/farthest operand failure offset, expected descriptions, skipped range, optional inserted kind, and whether the operand failed committed. The skipped range equals the primary location; insertion is at its end. Token identity namespace is retained by the parse result. PEG-001 and PEG-002 retain terminal mismatch behavior. A later document failure or exhausted budget publishes no partial tree and no speculative repair diagnostics; only a terminal syntax diagnostic is returned when available. This is intentionally not unconditional best-effort recovery of arbitrary malformed documents.
- Red views now expose direct error/missing markers, retaining lexical values, bytes, source snapshot, parent/index and sibling traversal via children(). The original structural kind() behavior (zero on leaves) is unchanged. The contextual ancestor vector is owned by the red view, not stored in green entries; copied paths and byte-per-leaf scannerless repair are correctness-first choices. Memory/layout optimization and benchmarking remain S2.5. Recompile consumers: expression, event, entry, diagnostic, budget, option and red-handle layouts changed.
- The opt-in parser_cli uses a synthetic assignment grammar only. Dump output has absolute ranges, qualified kinds, error/missing markers and hex bytes. Reconstruction emits exact original bytes on stdout; diagnostics/status go to stderr. No real language support, frontend registry, typed AST, memoization, native grammar hooks, fine-grained reparse or optional extension is introduced.

## Executed evidence

Linux x86_64 Debian 13, CMake/CTest 3.31.6 with Unix Makefiles, C++20, warnings as errors. All 39 previous and eight new registrations executed on clean reconstructed S2.3 sources in each configuration.

| Configuration | CTest |
|---|---|
| GCC 14.2 Debug | 47/47 |
| GCC 14.2 Release | 47/47 |
| GCC 14.2 Debug ASan + UBSan (detect_leaks=0, halt_on_error=1; undefined halt_on_error=1, print_stacktrace=1) | 47/47 |
| Clang 19.1.7 Debug (Zig 0.14.1 driver, GNU/Linux x86_64, system libstdc++) | 47/47 |

No tests skipped in these runs. A separate leak-enabled full run failed 47/47 at LeakSanitizer shutdown; the verbose focused transaction probe reported "Could not attach to thread" (errno 1) and "Failed suspending threads." Leak detection therefore remains blocked in this host, not passed. Repeat with detect_leaks=1 on a supported maintainer/CI host.

| New registration (independent executable) | Acceptance evidence |
|---|---|
| grammar.recovery (test_grammar_recovery) | CORE-07/09/16: profile validation, foreign handle rejection, canonical synchronization-set fingerprint, nullable unbounded and recursive insertion rejection. |
| syntax.recovery (test_syntax_recovery) | CORE-05/10/11: error event rollback, explicit error node, missing range, invalid-byte/NUL fidelity, absolute slice ranges, parent/index/source retention, invalid event flag rejection. |
| syntax.dump (test_syntax_dump) | CORE-10/11: deterministic golden dump with error/missing/trivia and hex bytes. |
| peg.recovery.bytes (test_peg_recovery_bytes) | CORE-09–11: valid/recovered/strict outcomes, multiple repairs and later valid record, BOM/invalid UTF-8/NUL/CRLF, empty bounded slice, EOF and zero-progress synchronization, skipped and inserted ranges. |
| peg.recovery.tokens (test_peg_recovery_tokens) | CORE-05/09–11: eager and contextual inputs, mode/indent transitions during sync, trivia/error provenance, physical token cursor, incompatible profile, lexical-state rollback of abandoned repair. |
| peg.recovery.transactions (test_peg_recovery_transactions) | CORE-04–06/09: discarded repairs and charged diagnostics, caller/nested/layered cuts, strict predicates, operand-local expectations, incomplete document rollback. |
| peg.recovery.limits (test_peg_recovery_limits) | CORE-09/14: exact action/byte/token/insertion/event/step/diagnostic limits, profile insertion-only mode, charges surviving rollback, finite nullable recovery. |
| peg.recovery.oracle (test_peg_recovery_oracle) | CORE-09/10/15: exhaustive 5,461 strings of lengths 0–6 over a,b,semicolon,x. Separate recognition/repair-count oracle found 3 valid, 109 recovered, 5,349 failed. Checked all outcomes and repeated recovered dumps and diagnostic provenance. |

Focused build of test_peg_recovery_transactions compiled only that test translation unit plus required libraries and ran 1/1. Combined filter ran 8/8. Synthetic parser_cli manually built and exercised: valid dump/reconstruct exit 0, malformed dump/reconstruct exit 1 with two PEG-003 reports, strict malformed and unrecognized input exit 1 without tree output. Byte comparison of valid and malformed reconstructed files passed, including BOM, invalid UTF-8, NUL and CRLF in malformed input. Clean reconstructed CLI build independently repeated malformed byte comparison. No real language corpus, external parsing runtime, long fuzz campaign or performance benchmark is involved.

CORE-05/06/09–11 and CORE-14/15 have new focused evidence, not full Phase 2 gate acceptance. CORE-14 remains partial (input/memory/memo/time limits and cancellation outstanding); native/recovery and memo on/off equivalence await S2.4. No claim of general malformed-input recovery, language completeness, concurrency/production hardening, or leak safety.

## Reproduction

From repository root after applying the S2.3 overlay to accepted S2.2:

```bash
bash scripts/test.sh --filter '^(grammar\.recovery|syntax\.(recovery|dump)|peg\.recovery\..*)$' --jobs 4
bash scripts/test.sh --jobs 4
bash scripts/test.sh --release --jobs 4
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 bash scripts/test.sh --asan --jobs 4
CXX=clang++ cmake -S . -B build/clang-debug -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON
cmake --build build/clang-debug --target upe_tests --parallel 4
ctest --test-dir build/clang-debug --output-on-failure
cmake --build build/debug --target parser_cli --parallel 4
```

The README describes the CLI demo and its syntax-error exit code. If leak detection is blocked, rerun ASan/UBSan with detect_leaks=0 and retain the explicit blocker. The next stage is S2.4 native execution and selective memoization: preserve this transaction/status/diagnostic model and compare memoized vs nonmemoized trees and diagnostics exactly.
