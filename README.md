# Yubi Challenge — Problem 1: High-Precision Bond Pricing Engine

Deterministic, high-throughput fixed-income pricer in C++17 with **zero third-party dependencies**
(nothing to pin; toolchain pinned via the Docker image).

## Run (one command, ~15 s including build)

```bash
make run        # build + 20k-check test suite + sample book + elasticity + benchmark
# or
docker build -t yubi-bond . && docker run --rm yubi-bond
```
Other targets: `make test`, `make bench`, `make clean`.

## Capabilities

| Capability | Where |
|---|---|
| Integer-serial dates, end-of-month rules, business-day adjustment + holiday calendar | `src/date.hpp`, `src/calendar.hpp` |
| Day counts: 30/360, 30E/360, ACT/360, ACT/365F, ACT/ACT (ISDA), ACT/ACT-ICMA | `src/daycount.cpp` |
| Schedules: backward from maturity, short front stubs, zero-coupon, 1/2/4/12 per year | `src/schedule.cpp` |
| Price<->yield (street convention), accrued, Macaulay/modified duration, convexity, DV01, price-yield elasticity | `src/bond.cpp` |
| Market data: discount-curve pricing and z-spread solve | `src/curve.cpp`, `Bond::zSpreadFromCleanPrice` |
| Price elasticity of demand: constant-elasticity log-log fit + profit-maximising quote | `src/elasticity.cpp` |
| Batch CSV pricer, deterministic multithreading | `src/batch.cpp`, `src/main.cpp` |

## Execution flow

`CSV row -> strict parse/validate -> Bond (schedule built once) -> SettlementView (flows at settlement)
-> {price from yield | safeguarded Newton on ln(price) for yield} -> analytics -> fixed-format row`.
Bad rows never abort a batch; they return `ERROR:<reason>` in place.

## CLI

```bash
build/ypx price --input data/sample_bonds.csv [--holidays F] [--curve F] [--threads N]
build/ypx elasticity --input data/sample_demand.csv --unit-cost 99.5
```
Columns: `id,issue,maturity,coupon_pct,frequency,day_count,bdc,settlement,mode,value`
(`mode` Y = value is yield %, P = value is clean price per 100).

## Optional UI

`make build && node ui/server.js` (Node >= 18, no npm install) -> http://localhost:8080 :
single-page pricing workbench backed by the same binary. (No MERN stack needed: no database or
build step keeps the 3-minute / pinned-build mandates trivially satisfied.)

## Conventions (state these when defending)

- Prices per 100 nominal. Yield: annual nominal, compounded at coupon frequency (annual for zero-coupon).
- Street convention: fractional first period `w`; cash flow k discounted at `(1+y/f)^-(w+k)`.
- Accrual/year fractions use **unadjusted** dates; business-day adjustment affects payment dates (curve pricing).
- Month-end maturity => month-end coupon dates. Settlement must satisfy `issue <= settle < maturity`.
- Supported yields: [-50%, +1000%]; outside that the engine rejects rather than guesses.
- Build flags `-ffp-contract=off`, no `-ffast-math`: bit-reproducible per toolchain.
