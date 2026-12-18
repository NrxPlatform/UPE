# Phase 2 implementation checklist

The five implementation stages each ship as a single overlay. S2.6 collects final evidence. See [acceptance audit](phase2-acceptance-audit.md) and the separate parser_docs.zip specifications.

## S2.0 and S2.1 — baseline and owned interpreter

- [x] Check input archives against the S2.0 SHA-256 values and inspect current source contracts.
- [x] Reject foreign and default expression handles in definitions and every operand position. Transfer ownership on move. Keep fingerprints independent of builder identity.
- [x] Check entrypoint, pinned language key, token namespace and input compatibility. Separate general reachability from left-recursion analysis.
- [x] Execute frozen literals, tokens, sequences, ordered choices, references, EOF and node wrappers with whole-slice recognition.
- [x] Preserve physical input order on successful parses. Roll back failed branches across position, leaves and the CST event builder.
- [x] Return checked outcomes, absolute byte ranges, source and grammar ownership, diagnostics and budgets. Bound evaluator frames and charge failed work.
- [x] Verify focused builds, aggregate suite, smoke filter, external consumer and local matrix.
- [x] Maintainer reported S2.1 done and authorized S2.2. Exact-revision CI and raw logs were not supplied; Phase 1 P1.4f/g remain open.

## S2.2 — transactional control flow

- [x] Coordinate checkpoints across physical byte/token cursors, contextual lexer state, CST events, leaves, session context, speculative diagnostics and dynamically scoped cuts; preserve monotonic charges.
- [x] Execute optional and greedy repetition (zero-or-more, one-or-more and finite inclusive bounds) with failed-attempt rollback and no iteration surrender.
- [x] Extend grammar validation, fingerprinting and recursion checks for bounded repetition; reject statically nullable unbounded bodies and guard dynamic no-progress execution.
- [x] Execute positive/negative lookahead in isolated expectation and transaction scopes, restoring state on both probe success and failure.
- [x] Implement nearest-choice cuts; propagate committed failures through references, sequences, choices, optional/repetition. Keep successful inner commitments local. Publish a causal committed diagnostic only at the terminal boundary.
- [x] Add trusted contextual token adapter; test mode/indent changes, trivia, source identity, slice bounds, malformed results and thrown exceptions across rollback.
- [x] Add independent tests and an exhaustive short-input oracle for control-flow composition; retain aggregate execution.
- [x] Maintainer reported 39/39 passing and requested S2.3. Compiler/configuration details, exact Git revision and CI were not supplied; full acceptance remains S2.6.

## S2.3 — lossless CST and recovery integration

- [x] Add frozen, fingerprinted recovery profiles for scannerless and token adapters. Reject invalid modes, kinds and nullable unbounded recovery operands.
- [x] Execute explicit recovery boundaries, synchronize before delimiters or EOF, preserve skipped bytes/trivia in marked error nodes, and optionally insert one zero-width expected leaf.
- [x] Distinguish full recovered results and structured PEG-003 diagnostics from clean matches and terminal failures. Provide strict mode.
- [x] Roll back abandoned repairs, diagnostics and contextual lexer changes; confine lookahead and preserve caller cuts across repair.
- [x] Enforce safe progress, profile skip bounds, monotonic recovery/insertion/work/event/diagnostic budgets and explicit resource failure.
- [x] Expose retained red leaf identity/class, error/missing markers, parent/index, source bytes and range navigation; retain the flat green storage baseline.
- [x] Add independent focused tests, deterministic malformed-input oracle and synthetic tree dump/reconstruction CLI. Extend CORE-05, CORE-09–11, CORE-14/15.
- [x] Maintainer authorized continuation to S2.4; no maintainer test logs or exact Git revision supplied. Full acceptance remains S2.6.

## S2.4 — native execution and selective memoization

- [x] Bind immutable native callbacks and optional lifetime pins at freeze; preserve metadata-only declaration compatibility and reject reachable unbound/mismatched execution.
- [x] Provide restricted byte/token, structural event and checkpointed context capabilities; enforce descriptor modes, lookahead/slice bounds, consuming success, balance and declared additional effects.
- [x] Use existing transactions for native cursor, node, leaf, context, mode/indent and failure candidates; keep fatal operation errors sticky even if a hook catches an exception.
- [x] Add cooperative host cancellation and native step polling; distinguish cancellation/resource/internal failures from ordinary no-match and recovery.
- [x] Freeze explicit memo rule eligibility, transitively reject cut/recovery/native graphs, bypass contextual input and opaque native context.
- [x] Execute a bounded per-session success/failure cache, rebase live event fragments, restore expectation/causal failure behavior, charge equivalent logical work/events/peak depth and fall back when budget or capacity prevent replay.
- [x] Verify actual hits, nested/recursive capture, scannerless/eager trivia, predicates, committed failure/recovery, capacity and budget equivalence; exhaust short-input memo-on/off pairs.
- [x] Local GCC Debug aggregate and independent focused tests completed. Per maintainer request, other build variants are not run in assistant environment.
- [x] Maintainer reported 57/57 passing and authorized S2.5. Configuration, exact revision and CI were not supplied.
- [ ] Maintainer complete remaining variant/leak/CI evidence on exact merged revision; final acceptance remains S2.6.

## S2.5 — resource limits, concurrency and hardening

- [x] Add source-slice, cumulative node/tree/checkpoint/failure-payload, context-entry and cooperative elapsed-time budgets; preserve monotonic work, recovery and diagnostics.
- [x] Extend memo replay to charge the new logical allowances, including rebase of checkpoint payload for outer choice depth; compare on/off success and limit outcomes.
- [x] Contain C++ allocation/container-capacity failures, discard private aborted sessions rather than attempting allocation-dependent rollback, and poll flat-tree finalization.
- [x] Use iterative validation graph worklists for deep grammars and canonical locale-independent versioned fingerprints.
- [x] Exercise adversarial deep nesting, wide alternatives, long tokens, overflow-adjacent budgets, context exhaustion, timeout/cancellation and one-shot allocation faults.
- [x] Execute parallel serial-equivalence checks with shared immutable source/grammar, independent sessions, native/contextual/eager inputs, memo, cancellation, and retained revision views.
- [x] Add seeded fuzz/property harness and core benchmark; run Debug smoke and extended campaigns, preserve independent test targets and aggregate runner.
- [x] Configure CI to require supported leak checking and fail on sanitizer errors; not executed in assistant environment.
- [ ] Maintainer verify S2.5 Debug/Release/ASan+UBSan (including leak detection where supported)/Clang on exact merged revision; record raw logs, CI run, toolchain and fuzz/sanitizer evidence.

## Remaining stage
- [ ] S2.6 — review CORE-01–16, G1/G3, INCR-01–06 readiness, consumer evidence and limitations on the exact Git revision. Record CI run, reviewer and decision.
