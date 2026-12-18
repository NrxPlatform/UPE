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
