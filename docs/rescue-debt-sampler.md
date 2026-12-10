# Rescue-debt sampler

`tools/rescue_debt_sampler.py` runs fresh deterministic seeds until it observes
at least 100 rescue-debt episodes, or reaches a maximum seed count. It completes
all nine careers for a seed before checking the target: the existing Hauler,
Crisis, and Pathfinder styles at tanks 3, 4, and 6. The final seed can overshoot
the target. Debt duration is a report, not a gameplay gate.

## Build and run

The tools require Python 3.12 or later, CMake 3.25 or later, and a C++23 compiler
with `std::format` support. Build outside the replaceable `sim/` tree. Run from
the repository root with `TMPDIR` set to the session's scratch directory.

On a desktop, run expensive builds and sampling through the host's existing
heavy-work wrapper while holding its exclusive lock in nonblocking mode.
Keep one heavy job per desktop, at most two build workers, and scratch below
1.5 GiB in the owned session directory. If the lock is busy, skip the local
heavy step and record the skip. Do not work around a lock. The underlying
build commands are:

```sh
cmake -S tools -B "$TMPDIR/rescue-debt-build"
cmake --build "$TMPDIR/rescue-debt-build" --target rescue_debt_seed --parallel 2
```

The target builds the serial sampling helper and its simulation libraries; it
does not build the imported experiment or gate executables.

For a normal campaign, provision enough campaign time and submit this command
through the host's heavy-work controls:

```sh
python3 tools/rescue_debt_sampler.py \
  --seed-driver "$TMPDIR/rescue-debt-build/rescue_debt_seed" \
  --output "$TMPDIR/rescue-debt-sample" \
  --target-debts 100 --max-seeds 300 --years 40
```

A desktop implementation session should use a tiny local run with one seed
and a one-year career horizon, through the same heavy-work controls:

```sh
python3 tools/rescue_debt_sampler.py \
  --seed-driver "$TMPDIR/rescue-debt-build/rescue_debt_seed" \
  --output "$TMPDIR/rescue-debt-tiny" \
  --target-debts 100 --max-seeds 1 --years 1
```

The tiny run normally reports `max_seeds` and exits 3 because it has not met
the 100-episode target. That outcome preserves a useful report; it is not a
simulation failure. Use a new output directory for every invocation. The
sampler refuses an existing directory and does not resume campaigns.

Options are `--seed-driver` and `--output` (required), `--target-debts` (default
100), `--max-seeds` (300), `--start-index` (0), `--years` (40), and
`--seed-timeout` (300 seconds per complete seed). Counts and timeout must be
positive; the horizon must be 1 through 1,000,000 years. The timeout bounds an
individual helper process; a timed-out seed is not counted.

## Seeds and episode counts

The helper matches `pilot_exp` wide mode's existing deterministic schedule:

- Seed: `hashN(20261120, seedIndex)`.
- Start year: `20 + 60 * (seedIndex % 3)`, cycling through 20, 80, and 140.
- Major count: five when `seedIndex % 5 == 4`, otherwise four.
- Careers: Hauler, Crisis, and Pathfinder at tanks 3, 4, and 6.

Indices must stay in `[0, 2**32)`, including the whole requested maximum-seed
range. The hash takes uint32 arguments; prohibiting wrap avoids repeated seeds.
Each helper invocation receives one index, so adding seeds never reruns and
recounts a prefix. The controller also rejects duplicate returned seeds and
requires a complete nine-career sweep before counting anything.

An episode starts when a rescue adds debt and no rescue-debt episode is already
open. It clears when all debt reaches zero. Repeated rescues while an episode
is open do not create additional episodes. Wallet-paid rescues are not debts.
The stopping count is the number of `debtClear` entries plus one for each
`debtOpen >= 0`. The `-1` sentinel means no open episode; an open age of zero
still counts. Rescue-price entries are retained for inspection but never drive
the target.

Both tools reject the presence of `APSIS_SET`, `APSIS_OFF`, `APSIS_DRIVE`,
`APSIS_MSPACE`, or `APSIS_MMASS`, including empty values. Unset them before
running so the sample uses the imported default rules and parameters.

## Outputs and outcomes

The output directory contains:

- `seed-NNNNNNNNNN.json`: one complete seed's metadata and nine career records,
  including completed durations, open age, rescue prices, ledger status, and
  career end state/day.
- `summary.json`: target, actual episode count, overshoot, outcome, maximum and
  completed seed counts, next index, requested horizon, helper path, timeout,
  per-style statistics, and the seed/start/major-count/tank manifest with links
  to seed filenames.
- `report.md`: a readable report with every style at each tank and with tanks
  3/4/6 pooled by episode. Pooled rows repeat the strata and are never added
  again to the stopping count.

After every completed seed the sampler updates the summary and report. Files
are replaced atomically individually. If a helper fails, emits invalid output,
times out, or is interrupted, the sampler records the outcome and retains only
previously completed seeds in its count. This checkpoint supports inspection
and choosing a later `--start-index`; it is not automatic resume or aggregation
across separate invocations. Preserve output before session scratch is deleted.

Exit codes are:

- 0 for `target_reached`.
- 1 for a runtime error.
- 2 for invalid command-line arguments or other usage errors before a campaign
  starts.
- 3 for `max_seeds`.
- 130 for `interrupted` after SIGINT or SIGTERM.

SIGINT and SIGTERM update the summary and report to `interrupted` before the
sampler exits, preserving the completed-seed checkpoint instead of leaving its
outcome as `running`. An incomplete seed is not counted. A maximum-seed outcome
explicitly says the requested target was not reached; it never pretends the
available sample is 100 episodes.

Each report row gives the career, total-episode, completed-episode, and
open-episode counts. Observed p50/p90 combine completed clearing durations with
open ages so far. Open ages are **lower bounds at career observation end**,
which can precede the requested horizon at death or bankruptcy. These mixed
statistics are not estimates of completed clearing times. `summary.json` also
provides separate `completedDurationsOnly` counts and quantiles.

The sampler and wide report share grouping and quantiles in `tools/aggwide.py`.
They use 360 days per year, median p50, and nearest-rank p90 (`ceil(0.9 * count)`,
using a one-based rank). Empty sampler groups have zero counts and `null`
quantiles in JSON, rendered as `n/a` in Markdown. The sampler includes zero-day
open episodes and reports the requested horizon. The wide report retains its
historical count of strictly positive open ages and its 40-year caption.

From `sim/` in an Apsis checkout, run `python3 ../tools/aggwide.py` after
generating `pilot_wide.json`. You can also run
`python3 /path/to/apsis/tools/aggwide.py` from any directory containing that
input, including after a `sim/` refresh. Standalone simulation exports bundle
their own report at `tools/aggwide.py`.

## Imported hooks and follow-up work

`tools/rescue_debt_seed.cpp` includes the imported
`sim/tools/pilot_exp.cpp` with its main renamed, then calls its existing
`career()` helper serially. The imported threaded main is never invoked.
The adapter uses existing style constants, tank values, world creation and
stepping, and career results. Those results come from
`Pilot.rescueDebtFrom` and `debtClear` in `sim/src/world/pilotstate.hpp` and the
unchanged debt handling in `sim/src/pilot/pilot.cpp`.

The import has no debt-count stop, seed-offset/list option, incremental output,
or public callable career header. The new controller supplies stopping and
checkpoints, and the helper supplies one-index execution without changing
`sim/`. Including the imported tooling implementation is a layer-4a coupling:
review that adapter when replacing `sim/` with a later import. The missing
public helper also requires suppressing the renamed main's return-type warning
only while including that file.

The sampler runs seed indices through `iter_seed_runs` in `tools/seed_runner.py`.
The runner calls the sampler's hook once per distinct index in input order and
yields its result. The sampler validates each sweep, updates the checkpoint, and
checks the episode target at that seed boundary. The seed runner's pass-rate
reporting is described in [seed-runner.md](seed-runner.md).

The sampler accepts nonnegative completed debt durations and open ages through
the exact career horizon (`years * 360` days), plus the `-1` sentinel for no
open episode. The imported career starts the horizon after the initial player
setup tick; durations exceeding it by even one day are rejected before the
seed is counted.

Sampler coverage is in `tests/test_rescue_debt_cli.py`,
`tests/test_rescue_debt_reporting.py`, and `tests/test_rescue_debt_native.py`,
including completed and open horizon boundaries, repeated SIGTERM during
checkpoint cleanup, and restoration of the previous signal handler. CI builds
`rescue_debt_seed` and runs the native adapter tests.

Lint the authored Python with `ruff check tools/rescue_debt_sampler.py` and
`ruff format --check tools/rescue_debt_sampler.py`. Format-check the adapter
with `clang-format --dry-run --Werror tools/rescue_debt_seed.cpp` when available.
