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
