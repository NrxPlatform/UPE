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

---

# S2.4 — Native execution and selective memoization

**2026-12-18 · Local Debug implementation evidence, maintainer verification pending.** The maintainer authorized S2.4 and requested only Debug build/test in this environment; other variants will be executed on the maintainer machine. The source was reconstructed from the original Phase 1 ZIP and accepted S2.1/S2.2 overlays identified above plus `UPE-S2.3-patch.zip` (SHA-256 `39277d7f2ccb64bae1855cc7e18872dc862c81ca7ec177a68f5f16e7906858d2`). All baseline archive hashes were verified. S2.3 continuation approval is recorded, but no maintainer test log, compiler details, Git SHA, branch, worktree cleanliness or CI was supplied. S2.4 is an added/modified-file overlay on S2.3. The authoritative parser_docs.zip is unchanged.

## S2.4 execution policies and boundaries

- Keep the native C++ grammar builder, metadata contracts and immutable frozen graph. `register_native(desc,callback,lifetime)` binds a function pointer and optional shared frontend lifetime pin. Metadata-only descriptors continue to freeze for Phase 1 compatibility; reaching an unbound hook or incompatible adapter is an unsupported configuration even in an untried alternative. Validate effect, mode, rollback and cancellation metadata. Fingerprint bound presence and declared mode but not code addresses or pins; author must change the pinned revision when hook semantics change.
- NativeParseContext is borrowed for one invocation and exposes checked byte peek/consumption, physical token metadata/spelling/consumption, node start/finish, append-only syntactic context and contextual lexer mode/indent stacks. No raw session/builder/snapshot handle, arbitrary event injection, synthetic leaf insertion, direct cut or committed diagnostic publication. The native result is typed match/no_match with optional expectation description; fatal outcomes come from runtime capabilities. A nonzero declared_lookahead_bytes now bounds physical read/consume extent relative to hook entry; zero means slice/work bounds. Successful non-nullable hooks must make physical byte progress and balance their own nodes; a failing hook's open speculative nodes are safely restored. Token callbacks handle trivia explicitly, cannot consume a lexical error as a clean match and must use the selected namespace. Spelling copies and byte consumption are work charged per byte.
- Reads of additional context require checkpointed policy; writes also require transactional effects. Ordinary syntax consumption/emission is not an extra context effect. Only contextual input supports mode/indent stack operations. Session checkpoints retain lexer stacks, append-only context length and builder/leaf boundaries, thus rollback restores these effects even after a successful hook inside a discarded branch or predicate. Native no_match is recoverable by explicit boundaries, but exceptions, progress/bounds/effect violations and cancellation/limits never are. The restricted context keeps the first fatal exception sticky even if a callback catches it and returns success. This is cooperative trusted C++ execution, not a sandbox: arbitrary external effects, retaining borrowed context, or running unbounded CPU loops without step() are forbidden but cannot be fully prevented. Nested PEG dispatch from native code, arbitrary native recovery/diagnostic emission, dynamic loading, zero-width lexical controls and mixed-mode/child frontend activation remain unavailable.
- ParseOptions accepts a C++20 stop_token. Poll before/after callback, after contextual lexing, during evaluator work/event operations, memo replay/copy and before terminal publication. Native CPU-only loops must cooperate through step(). Contextual lexer callbacks and external C++ bodies cannot be forcibly interrupted; tests inject a stop request at controlled points to prove propagation. Cancellation publishes no tree or speculative diagnostics. Finer-grained cancellation during other allocations/tree construction and complete allocation/time limits remain S2.5.
- Memoization requires both enable_memoization(rule) before freeze and options.memo.enabled=true for the parse. Freeze rejects transitively native/cut/recovery-containing or unresolved graphs; right recursion is allowed subject to existing validation and active reference guards. A native descriptor's memoizable promise alone is not sufficient eligibility. Runtime bypasses contextual input, nonempty modes/indents or opaque session context. Unmarked rules and directly evaluated entrypoint definitions are not cached. No mixed-context cache, cross-session cache, cross-revision/incremental reuse, or native replay is implemented.
- A session table fixes the complete source snapshot and bounded slice, grammar graph/fingerprint, input adapter/token stream, entrypoint and options. The explicit key adds rule ID, absolute byte position and physical token cursor. Eligibility prevents reading parser-specific mutable state, so no partial context fingerprint is used. Success and ordinary failure records own end cursor/byte offset, relative live CST event fragment, retained lexical values, local farthest expectation set and causal last-failure effect. Replay rebases leaf indices and merges expectation scope; it restores exactly the ordinary transaction behavior, including lookahead and failure propagation to an enclosing cut/recovery boundary. No committed/fatal/recovered rule entry is admitted. Cache entries survive speculative rollback because pure dependency keys and immutable fragments remain valid.
- Hits atomically charge the original logical steps/events (including abandoned work) plus relative peak evaluator depth. If these would exceed remaining budgets, evaluate live instead, preserving exact limit offset and counters. This preserves logical budget semantics under tested deterministic input/options, while actual execution and asynchronous cancellation timing may differ. Stop admission at bounded max_entries/max_bytes (defaults 4096 entries/4 MiB accounted payload); allocation failure when admitting an optional entry bypasses admission. Existing entries remain usable. Count entry/key/index allowance, event/leaf value storage, candidate elements and string payload; not exact allocator RSS. Stats expose hits, misses, stores, capacity skips, budget/context bypasses and resident count/bytes. No eviction policy or speed guarantee; copying checkpoints, red paths and capture-depth bookkeeping remain correctness-first choices. S2.5 will evaluate throughput/memory and broaden bounded resource evidence.
- Public native descriptor, options, result and budget layouts changed; recompile consumers. No external parser/graph dependencies, grammar DSL, frontend registry, query system, language implementation or fine-grained incrementality introduced.

## Actually executed evidence (Debug only)

Linux x86_64 Debian 13, GCC 14.2.0, CMake/CTest 3.31.6, Unix Makefiles, C++20, -g, -Wall -Wextra -Wpedantic -Werror. Clean reconstructed source Debug build of upe_tests ran all 47 previous and 10 new registrations. Final code including the additional tied-expectation case was rebuilt and retested.

| Configuration | Result |
|---|---|
| GCC Debug | 57/57 PASS, zero failed or skipped |
| GCC Release | Not run — maintainer requested local variants |
| GCC ASan + UBSan | Not run — maintainer requested local variants |
| Leak detection | Not run — unresolved S2.3 host restriction, no S2.4 leak claim |
| Clang Debug | Not run — maintainer requested local variants |

| New focused registration (independent target) | Evidence |
|---|---|
| grammar.native.binding (test_grammar_native_binding) | CORE-16: frozen callback binding, address-independent fingerprint, mode fingerprint, lifetime pin through result ownership, null binding and unsafe rollback metadata. |
| grammar.memo (test_grammar_memo) | CORE-07/08/16: selected rule id, fingerprint, builder ownership/move, recursive pure graph, transitive refusal of native/cut/recovery including native memoizable promise. |
| peg.native.bytes (test_peg_native_bytes) | CORE-05/09/10/11/16: scannerless digits native with exact slice and CST shape, expected text, native partial mismatch rollback including open node, recovery from boundary entry. |
| peg.native.context (test_peg_native_context) | CORE-04/05/10/16: physical token/trivia and lexical errors, owned spelling, real contextual lexical mode/indent and context mutation, rollback of probes/failed branch, input mode mismatch. |
| peg.native.failures (test_peg_native_failures) | CORE-05/14/16: exceeded read/consume bounds including token text, wrong mode, zero progress/kind, node imbalance/underflow, undeclared and read-only effect violation, invalid status, standard/nonstandard exception and caught-but-sticky contract error; unbound preflight and legal nullable hook. |
| peg.native.limits (test_peg_native_limits) | CORE-14/16: work/event limit sticky, pre-cancel, controlled stop inside context and immediately before callback return; no fallback/recovery or tree/diagnostic leakage. |
| peg.memo.equivalence (test_peg_memo_equivalence) | CORE-04/05/06/08/09/10: real probe-to-consume success hits, cached ordinary failure, tied expectation order, causal committed failure and repaired tree/diagnostic equivalence. |
| peg.memo.tokens (test_peg_memo_tokens) | CORE-05/08/10/11: eager token + trivia slice identity/rebased leaves and token cursor, contextual and nonempty native-context bypass. |
| peg.memo.limits (test_peg_memo_limits) | CORE-08/14: observed nested hits, entry/byte/zero admission limits, all lower step/event/depth thresholds including exact failure offsets, nonrefunded logical charges, recursive fragments and session-local isolation. |
| peg.memo.oracle (test_peg_memo_oracle) | CORE-08/09/10/15: 2,186 cases over a,b,semicolon of lengths 0–6 with strict/recovery modes; compare paired full memo-off/on results, observed cache hits, valid/recovered/failure cases. |

The equivalence helper compares status, complete, cursor, consumed ranges, failure reason/offset/message, tree availability, exact reconstruction and full deterministic dump (node hierarchy, class/kind, ranges, leaf bytes), diagnostic codes/severity/ranges/messages and recovery info, logical steps/events/diagnostics/depth/peak/recovery/insertions. This is memo-on/off differential evidence on original synthetic fixtures, not an independent reference parser or exhaustive proof for all grammars. The focused equivalence target compiled only its own test source plus required libraries and ran 1/1. The S2.4 filter ran all 10/10. No Release/ASan/UBSan/Clang or long fuzz campaign, independent concurrent stress, code sandbox, benchmark, or language completeness evidence is claimed. CORE-08 has a real eligible cache and equivalence path; full CORE-05/08/14/16, G1/G3 review and remaining hardening are not signed off.

## Maintainer reproduction

From repository root after applying S2.4 to S2.3:

```bash
bash scripts/test.sh --filter '^(grammar\.(native\.binding|memo)|peg\.(native|memo)\..*)$' --jobs 4
bash scripts/test.sh --jobs 4
bash scripts/test.sh --release --jobs 4
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 bash scripts/test.sh --asan --jobs 4
CXX=clang++ cmake -S . -B build/clang-debug -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON
cmake --build build/clang-debug --target upe_tests --parallel 4
ctest --test-dir build/clang-debug --output-on-failure
```

Expected 10/10 focused and 57/57 aggregate per supported configuration. Only the Debug/focused commands were executed in the assistant environment for this stage. If leak detection is unavailable, record the reason separately; a detect_leaks=0 run is not leak acceptance. Next: S2.5 concurrency, resource, overflow/validation depth, malformed/fuzz/benchmark hardening; then S2.6 exact-revision acceptance.

---

# S2.5 — Resource limits, concurrency and hardening

**2026-12-18 · Implementation complete; local Debug evidence; Phase 2 acceptance pending.** Maintainer supplied `100% tests passed, 0 tests failed out of 57` for S2.4 and authorized S2.5. The result does not specify compiler, build variant, branch, exact Git SHA or CI run. No other variant is inferred. The source is the original authoritative Phase 1 archive (SHA-256 `a90f272ead1ceb5b6c0fb38c5f3674ecf9b5dc6e4159663377af8b437119dadc`) plus S2.1–S2.3 overlays recorded above and `UPE-S2.4-patch.zip` (SHA-256 `414d95d9a43378692e0c3b2ef09f1c6bb675d7e714dd9fa59e545d4b0c8197db`). No newer merged source was supplied. A clean reconstruction was used to verify final implementation files. The architecture archive SHA-256 remains `ce4ab41b8f97805ba29714ae8007c3d30e410b6860d1efd3f2410e91f148d7c4`. Exact maintainer source SHA, worktree cleanliness and CI remain unverified.

## Hardening policies and resolved integration risks

- Extend `BudgetLimits` with selected slice size (64 MiB), cumulative created entries (1,000,000, additionally bounded by uint32 arena capacity), syntax/event payload (256 MiB), simultaneous combined lexical-mode/indent/native-context entries (4,096), cumulative checkpoint payload (512 MiB), cumulative failure/diagnostic payload (8 MiB), and optional elapsed milliseconds (0 disabled). Explicit distinct FailureReason values distinguish each limit from syntax failure. Existing step/event/depth/recovery/insertion/diagnostic caps remain. Zero means no allowance except for the intentionally disabled time limit. Direct source/snapshot construction and grammar builder registration are not managed parse allocations; CLI enforces input size before constructing a snapshot.
- Resource accounting uses checked subtract-before-add/multiply; speculative node, event, tree, checkpoint and failure payload charges are never refunded. Tree charges account for root storage and logical event/flat entry/edge/leaf/traversal payload. Checkpoints account for transaction storage and lexical stacks plus a conservative bool and cut-revision allowance for each choice. Candidate/diagnostic accounting bounds large native expectation strings and repeated recovery output. The values are platform/ABI-dependent logical payload approximations, **not allocator-exact memory or peak RSS quotas**. Context is a live-entry cap checked before native writes and after trusted lexer returns; callbacks may allocate their own memory before the check.
- Memo entries capture node, syntax/failure/checkpoint payload and checkpoint count as well as the original steps/events/relative peak depth. Outer choice-depth differences adjust the original checkpoint charge by the per-choice allowance times the number of captured checkpoints; all arithmetic and admission/replay headroom are checked. Insufficient replay budget goes through live evaluation to preserve precise resource failure behavior. The common equivalence helper now compares the new logical charges as well as all previously checked observables. Cache admission remains optional, bounded and session-local. Wall time and asynchronous cancellation are not required to have identical timing with/without replay.
- Cancellation and optional elapsed-time polling continue through expression execution, native capabilities, lexer return, farthest-expectation merging/search, memo replay and flat arena validation/build/copy/width accumulation. Wall time is cooperative: arbitrary trusted C++ callback bodies, individual allocations, OS scheduling and destruction cannot be forcibly interrupted. The work counter measures logical parsing operations and does not count every machine instruction.
- A fatal abort now discards the complete unpublished interpreter rather than attempting per-frame checkpoint restore after a possibly interrupted allocation. All mutable state was already private and RAII-owned; only ordinary PEG mismatch restores checkpoint state and potentially selects another branch. C++ `bad_alloc` and `length_error` from execution/capacity map to limit_exceeded/allocation_failure with allocation-minimal failure detail (message may be empty). Other callback exceptions remain internal_error. No partial tree or speculative diagnostics are returned. Actual system OOM/process kill, arbitrary callback exceptions before entering the API and nonstandard allocations outside the parser are outside this best-effort status guarantee. Fault injection is one-shot, not persistent OOM or proof of all allocator failure modes.
- Iterative graph worklists replace recursive first-call and cut walks and repeated nullability passes. Nullability propagation counts each sequence dependency occurrence; first-call edge peeling rejects cycles, including references and nullable prefixes; cut traversal is keyed by expression plus dynamic-choice availability. Reverse dependency propagation rejects memo rules transitively reaching unsafe expressions. Grammar builder remains trusted native code; these changes do not impose an untrusted-grammar sandbox or promise linear complexity for every registration operation.
- Fingerprint format changed from fnv1a64-v1 to fnv1a64-v2: former NUL-separated language fields and delimiter-joined arbitrary names were structurally ambiguous and default stream locale could change numeric encoding. Length-prefix arbitrary strings and use the classic locale. This changes fingerprint identity intentionally, not PEG semantics; any historical stored fingerprints need rebuilding. FNV-1a is still noncryptographic. Frozen definitions retain the same owner rules, explicit language revision and callback lifetime contract.
- Flat arena build now polls and bounds uint32 entry indexing before allocation; reconstruction uses the already validated physical traversal directly, storage metric addition saturates instead of wrapping. The shared green prototype remains comparative only; no recursive shared-node destruction hardening/production promotion is claimed. C++ API layout/signature changes require recompilation. No fine-grained edit/reparse, language frontend, optional query/AST, graph/database, plugin loader or IDE/AI features introduced.
- CI retains the existing Debug/Release/GCC/Clang/ASan+UBSan matrix and now requests leak detection plus fail-fast ASan/UBSan on GitHub Ubuntu. This workflow was edited, **not executed**. If the maintainer host cannot support leak detection, retain the explicit failure/probe and rerun with detect_leaks=0 without claiming leak safety. ThreadSanitizer has not been executed; parallel output-equivalence alone is not a race detector.

## Executed verification (final code)

Linux x86_64, Debian 13, GCC 14.2.0 (Debian 14.2.0-19), CMake/CTest 3.31.6, Unix Makefiles, `-g -std=gnu++20 -Wall -Wextra -Wpedantic -Werror`. Clean Debug reconstruction ran all 57 previous and six new CTest registrations. No skipped tests.

| Configuration / execution | Result |
|---|---|
| GCC Debug aggregate | 63/63 PASS, 2.73 s CTest |
| S2.5 test-runner filter | 6/6 PASS |
| Clean isolated Debug build of test_peg_hardening_allocation | 1/1 PASS, only its own TU plus required libraries |
| GCC Release | Not run — maintainer requested other variants locally |
| GCC ASan + UBSan / leak detection | Not run — maintainer requested other variants locally; prior leak host restriction not resolved by this stage |
| Clang Debug | Not run — maintainer requested other variants locally |
| ThreadSanitizer / exact revision CI | Not run / unverified |

| New CTest registration | Actual evidence |
|---|---|
| grammar.hardening | CORE-07/14/15/16: validate 50,000 nested wrappers; controlled default depth limit and successful 50,001-node flat tree at raised cap; 2,500 forward-reference chain and propagated nullable repetition; deep first-call recursion rejection; former NUL signature collision and custom-locale fingerprint check. |
| peg.hardening.limits | CORE-05/08/14: slice cap, node/tree/checkpoint/failure byte limit boundaries with memo on/off (including different outer choice depth), oversized native expectations, combined context and malicious lexer state output, 10,000 alternatives, long 100,000-byte literal, overflow-adjacent atomic budget replay. |
| peg.hardening.time | CORE-14: time exhaustion inside deliberately delayed native and lexer callbacks, sticky capability error, cancellation precedence, disabled/maximal time values, interruptible flat arena finalization polling. |
| peg.hardening.allocation | CORE-12/14: one-shot replaceable scalar/array new faults at 200 observed allocation indices across memo-off/on executions of a recovered parse; 195 explicit allocation failures, five equivalent optional-cache fallbacks; no false match or leaked speculative publication. Counting is implementation/toolchain-dependent; no sanitizer claim. |
| peg.hardening.concurrency | CORE-13/15, INCR-01/03/05/06: six jthreads, 60 iterations each, 1,440 serial-vs-parallel checks on shared immutable grammar/snapshot and scannerless, eager/contextual-token and native-state parses; independent cancellation and memo state; old/new revisions coexist and a retained red view pins a snapshot after external owners release. |
| peg.hardening.fuzz | CORE-08–11/14/15: 2,000-case CTest smoke with arbitrary bytes, malformed UTF-8/NUL/BOM/CRLF, grammar-aware generation/mutation, sliced sources, strict/recovery mode, randomized resource caps, eager/contextual tokens, exact memo equivalence, independent scannerless recognition/repair oracle and red/leaf source coverage. |

Synthetic CLI Debug build verified valid reconstruction (exit 0), malformed reconstruction including BOM/invalid UTF-8/NUL/CRLF (exit 1; identical bytes and PEG-003), and 64 MiB + 1-byte file rejection before snapshot construction (exit 2, no output).

### Seeded campaign

The fixture/corpus is versioned by the added `tests/test_peg_hardening_fuzz.cpp` and `tests/hardening_fixture.hpp`; RNG is std::mt19937_64 with explicit modulo selection. Each campaign case compares memo-off/on on the same immutable input. For untight token cases, contextual runs are also compared (semantic equivalence; contextual work differs by design). All cases test bounded counters and terminal outcome, successful/recovered physical and structural CST accounting, source identity and diagnostics. Deterministic resource caps may deliberately yield limit_exceeded; those are expected, not failed tests. A failure prints seed, index and input hex; reproduce through index+1 with the same seed. No external corpus or reference parsing runtime.

| Campaign | Seed (hex) | Cases | Valid | Recovered | No match | Limited | Hits | Contextual pairs | Duration |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| CTest smoke, final focused run | 0x5550453235 | 2,000 | 548 | 35 | 1,064 | 353 | 5,308 | 800 | 0.872 s |
| Extended A | 0x5550453235 | 20,000 | 5,489 | 271 | 10,667 | 3,573 | 53,281 | 8,000 | 9.994 s |
| Extended B | 0x123456789abc | 20,000 | 5,485 | 266 | 10,691 | 3,558 | 53,233 | 8,000 | 9.828 s |

Both extended Debug runs completed with **zero property/differential failures**. The smoke sequence overlaps the first extended campaign; counts are executions, not distinct inputs. Deterministic seeded property coverage is not a coverage-guided fuzz campaign, independent full PEG semantics oracle or real-language conformance evidence. Sanitized extended campaign remains maintainer work.

### Measured core benchmark

See [raw Debug CSV](phase2-s25-debug-benchmark.csv), generated by the final Debug `bench_peg_core 20` command. Timings include preflight/evaluation/publication and destruction of each parse result, exclude source/grammar/eager-token construction, and include only synthetic short records. Logical work/payload, final estimated flat storage, and memo stats are recorded per parse. Measured scannerless valid in this run: 0.100538 s (119,358 bytes/s) memo-off versus 0.115242 s (104,129 bytes/s) memo-on across 20 parses of 600 bytes; 3,418 logical steps both, 200 cache hits per enabled parse. Scannerless malformed-recovery: 0.392121 s off versus 0.313099 s on for 20 parses of 1,200 bytes, 400 enabled hits per parse. This is a small noisy Debug baseline, **not evidence of a production speedup or SLA**. No peak RSS measurement, optimized build, concurrent scaling benchmark, or real-language corpus is claimed.

## Incremental readiness trace (not fine-grained reparse)

| ID | Current supporting test evidence |
|---|---|
| INCR-01 | source.snapshot, syntax.red_view, peg.hardening.concurrency |
| INCR-02 | source.encoding, source.unicode, peg.recovery.bytes, peg.hardening.fuzz |
| INCR-03 | peg.hardening.concurrency |
| INCR-04 | parse.control, lexer.checkpoint, peg.contextual, peg.native.context, peg.recovery.transactions |
| INCR-05 | syntax.red_view, peg.hardening.concurrency |
| INCR-06 | peg.memo.equivalence/oracle, peg.hardening.concurrency/fuzz |

These are readiness checks exercised locally; formal IR recording is S2.6. No IF implementation/capability is claimed.

## Reproduction and S2.6 entry

From repository root after applying the S2.5 overlay to the accepted S2.4 source:

```bash
bash scripts/test.sh --filter '^(grammar\.hardening|peg\.hardening\..*)$' --jobs 4
bash scripts/test.sh --jobs 4
bash scripts/test.sh --release --jobs 4
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 bash scripts/test.sh --asan --jobs 4
CXX=clang++ cmake -S . -B build/clang-debug -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON
cmake --build build/clang-debug --target upe_tests --parallel 4
ctest --test-dir build/clang-debug --output-on-failure
./build/debug/test_peg_hardening_fuzz 20000 0x5550453235
./build/debug/test_peg_hardening_fuzz 20000 0x123456789abc
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 ./build/asan/test_peg_hardening_fuzz 20000 0x5550453235
cmake --build build/debug --target bench_peg_core --parallel 4
./build/debug/bench_peg_core 20
```

Expected 6/6 focused and 63/63 aggregate in supported configurations; counts alone do not prove G3. Record exact merged Git SHA/branch/worktree cleanliness, compiler/flags, tests/skips, leak detection, fuzz seeds/duration, CI run, review CORE-01 through CORE-16 against authoritative contracts, Phase 1 carry-forward P1.4f/g and record INCR-01–06 readiness. Optional TSAN on a supported host strengthens CORE-13; it is not implied by Debug concurrency. S2.6 is **acceptance, not another parser feature implementation batch**. G1/G3 and Phase 2 remain pending; no language completeness or IF acceptance.
