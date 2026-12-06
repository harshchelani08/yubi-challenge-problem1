# Problem 1 – High-Precision Bond Pricing Engine

Candidate Name: Harsh Chelani
Institution & Roll Identifier: Vellore Institute of Technology, Bhopal | 23BCE10828
GitHub Repository Link: (https://github.com/harshchelani08/yubi-challenge)
Target Commit Hash: 8f85d74a8b551a2f6f63533b7b4e68df502476ed

1. Problem Definition
Price fixed-rate bonds deterministically and at high throughput from term-sheet conventions (day counts, schedules, business-day rules), market data (discount curve) and quotes (yield or price), returning risk measures and a demand-elasticity view for quoting.

2. Solution Approach
1. User supplies term sheet + settlement + either a yield or a clean price (CSV, CLI or web form).
2. Engine builds the schedule once, prices or solves, returns clean/dirty/accrued, durations, convexity, DV01, curve price and z-spread.
3. Bad inputs return a per-row error; batch never aborts.
4. Demand module fits `Q = A·P^e` to (price, size) observations and returns the profit-maximising quote `p* = c·e/(1+e)`.

Trade-offs: `double` + explicit tolerances over decimal (throughput; errors ~1e-13 on price, verified); unadjusted-date accrual (market convention) over adjusted; rejection over silent extrapolation outside yields [-50%, 1000%].

3. User Interface
Zero-dependency Node gateway plus a single-page form (`ui/`) calling the same binary. No MERN: no persistence is needed, and avoiding npm keeps the build pinned and fast.

4. System Architecture & Technical Approach
Street-convention price, with `x=y/f`, first-period fraction `w` and flows `CF_k` at `t_k=w+k`:
`P_dirty = Σ CF_k (1+x)^-t_k`. Duration, convexity and DV01 are analytic sums over the same terms; elasticity of price to yield is `-D_mod·y`.
Yield solve: safeguarded Newton on `ln P(x)` (near-linear in `ln(1+x)`) inside a bracket, bisection fallback. Curve: log-linear discount factors (positive forwards), flat-forward extrapolation; z-spread by bisection.
Dates are int32 serials (Hinnant algorithms); schedules are generated backward from maturity so every date is anchored (no month-end drift). Batch work uses a static contiguous partition writing into preallocated slots.

5. Invariants, Concurrency & Edge Conditions
Invariants (20,152 automated checks):
- Par: yield = coupon on a coupon date ⇒ price 100 (30/360, 30E/360, ICMA; freq 1/2/4/12).
- `clean + accrued = dirty`; `0 ≤ accrued ≤ coupon`; price strictly decreasing in yield; zero yield ⇒ price = sum of cash flows.
- Price→yield→price round trip < 1e-9 over 20k random bonds (worst 4e-13).
- Analytic duration/convexity match finite differences (≤1.5e-8 / 6e-5 relative).
- Output is byte-identical for 1, 2, 7, 64 threads and across runs; no NaN/Inf ever printed.
Edge cases: settlement at/after maturity or before issue, leap-day and month-end schedules, stubs (ICMA), negative yields, 1000% yields, impossible prices, malformed dates/numbers/columns, NaN/Inf inputs, holiday-saturated calendars (bounded search).

6. Empirical Benchmarks
Environment: 1 vCPU container, g++ 13.3 `-O2 -ffp-contract=off`, synthetic book of 200,000 bonds (fixed seed; mixed 1–30y tenors, all 6 day counts, all frequencies incl. zero), single thread.
- Price from yield: ~290–325k bonds/s.
- Yield from price: ~240–260k bonds/s; worst round-trip yield error 5.7e-9 bp; 0 failures.
- Latency per bond (schedule build + pricing), µs: p50 1.4–1.8, p99 14–18, p99.9 21–26, max ≈ 80.
Ranges are two runs. Multi-thread scaling is implemented and determinism-tested but not measured (1 core available).

7. Trade-Off Analysis & Scalability Limits
- Schedule rebuilt per row (simple, thread-safe) vs cached by term sheet: caching would cut allocation, our main cost.
- Numerics are `double`: settlement amounts at scale need integer minor units with a defined rounding rule.
- At 10× (≈3M bonds/s needed): bottlenecks are per-row heap allocation, `exp` per cash flow and CSV parsing. Remediation: schedule cache + arena allocation, binary input, SIMD batched `exp`, sharding by bond across workers.
- Not modelled: ex-coupon periods, call/put/floating, amortising, holiday data by market.

8. AI Assistance Audit Log
Tools: Understood the problem statements with the help of ChatGPT made initialisation and tests with help of (Sonnet 5.5, claude.ai).
Flaws found:
1. Solver non-convergence. First yield solver used Newton on raw price. For a 28-year monthly bond (336 flows) it makes only ~1/t progress per step, ran out of 200 iterations and silently returned an unconverged yield; the fuzz test exposed a repriced value of 1e108. Diagnosis: price is ~exp(-t·ln(1+x)), badly curved in x. Fix: Newton on `ln P`, bracket fallback, and a hard error if it fails to converge.
2. Over-wide bracket. Accepted clean prices of 1e9 by returning yields of −80%. Fix: explicit supported yield range with rejection tests.
3. Test mistakes also caught: a noise test with too narrow a price range, and a "nan" substring check that matched an echoed input.
