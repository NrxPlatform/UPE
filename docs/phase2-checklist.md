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
- [ ] Maintainer review on the merged revision. Phase 1 P1.4f/g remain open.

## Remaining stages

- [ ] S2.2 — optional, bounded and unbounded repetition, zero-progress guards, predicates, contextual lexer transactions, cut propagation and committed failures. Extend CORE-03–07 and CORE-14.
- [ ] S2.3 — richer red leaf navigation, recovery boundaries, synchronization, retained malformed bytes, zero-width insertions, diagnostic policy and tree dump/reconstruction CLI. Complete CORE-09–11.
- [ ] S2.4 — trusted native callback binding and enforcement, context dependencies, cancellation, bounded selective memoization and measured hit/replay equivalence. CORE-05, 08, 14, 16.
- [ ] S2.5 — remaining resource limits, grammar-validation depth, allocation and overflow hardening, concurrency, determinism, properties, fuzz campaigns, core benchmark harness and sanitizer evidence. CORE-12–16.
- [ ] S2.6 — review CORE-01–16, G1/G3, INCR-01–06 readiness, consumer evidence and limitations on the exact Git revision. Record CI run, reviewer and decision.
