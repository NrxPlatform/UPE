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
- [ ] S2.2 maintainer review and local verification on the merged revision; full acceptance remains S2.6.

## Remaining stages
- [ ] S2.3 — richer red leaf navigation, recovery boundaries, synchronization, retained malformed bytes, zero-width insertions, diagnostic policy and tree dump/reconstruction CLI. Complete CORE-09–11.
- [ ] S2.4 — trusted native callback binding and enforcement, context dependencies, cancellation, bounded selective memoization and measured hit/replay equivalence. CORE-05, 08, 14, 16.
- [ ] S2.5 — remaining resource limits, grammar-validation depth, allocation and overflow hardening, concurrency, determinism, properties, fuzz campaigns, core benchmark harness and sanitizer evidence. CORE-12–16.
- [ ] S2.6 — review CORE-01–16, G1/G3, INCR-01–06 readiness, consumer evidence and limitations on the exact Git revision. Record CI run, reviewer and decision.
