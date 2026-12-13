# Shipyard

C++23 authoring library, independent of simulation and galaxy internals.
The library implements loading, schema checks, direct totals, explicit v3
migration, structural validation, docking checks, performance evaluation, and
headless PNG/ZIP rendering.
The `shipyard` executable exposes the same operations through one-shot
commands and a local HTTP service.

Build (CMake 3.20+, g++-13, OpenSSL 3.x development files):

~~~sh
cmake -S shipyard -B build/shipyard -DCMAKE_CXX_COMPILER=g++-13 -DCMAKE_BUILD_TYPE=Release
cmake --build build/shipyard --parallel 2
~~~

## CLI and HTTP

Run `build/shipyard/shipyard <operation> --input FILE`, or leave out the
option to read stdin. `--input -` also selects stdin. `selftest` with no input
uses an empty request. Successful and failed operations write one JSON result
to stdout. Exit codes are 0 for PASS, 1 for a domain FAIL, 2 for usage, schema or
input errors, and 3 for unavailable operations or internal failures.

Run `build/shipyard/shipyard serve` to enable `POST /v1/<operation>` on
`127.0.0.1:8080`. Each POST takes an `application/json` body in the same shape
as the command input. Use `--bind` and `--port` to change the listener.

| Operation | Request |
| --- | --- |
| `build` | A blueprint or definition directly, or one of `{"definition":{…}}`, `{"stock":"wren"}`, `{"blank":{}}`, and `{"blank":{"buildType":"station"}}`. Blank sources use active defaults. The procedural `generator` source returns `unsupported_operation`. |
| `validate` | A blueprint or definition directly or under `definition`. |
| `perf` | A blueprint or definition directly or under `definition`, with optional sibling `loads`. Overrides are `cargo`, `jumpFuel`, and `sublightFuel` fractions from 0 to 1. |
| `dock` | `{"host":{…},"visitor":{…},"target":{"deckIndex":0,"moduleId":1}}`. Both designs are embedded. Deck indices are zero-based. |
| `render` | A blueprint or definition directly or under `definition`, with optional sibling `options` containing `width`, `height`, or `labels`. |
| `selftest` | `{}`. Reports the installed v4 validation cases. Rustbucket's expected rejection includes the missing-airlock error. |

The four passing stock references are Wren, Skiff, Kestrel Tender, and
Wayfarer Anchorage. Use the IDs `wren`, `skiff`, `kestrel-tender`, and
`wayfarer-anchorage`. `rustbucket` exposes the deliberate negative example.
The stock files preserve the canonical blueprint geometry and loads from the
forward migration. The active rules determine all derived results.

`build`, `validate`, and `perf` expose the normalized design under
`data.definition` when available. Save that value to import it in another
operation. The validator independently recomputes the definition and checks it
under the active rules.

CLI `render` requires `--output-dir DIR`. It creates new files in that
directory and reports the names, media types, dimensions, and hashes. HTTP
includes the same metadata and a `base64` field per artifact. HTTP 200 carries
evaluated PASS and FAIL envelopes, 400 indicates malformed input, 413 a
resource limit, 422 invalid schema, 501 an unavailable operation, 503 busy or
timed out, and 500 an internal failure. Busy or timed-out requests carry
`Retry-After: 1`. `GET /healthz` checks liveness and `GET /readyz` checks
whether the loaded service can accept work.

The service admits one operation at a time. HTTP connection handling has a
fixed pool and bounded backlog. After the headers arrive, operations have a
5-second default deadline, including body reading, execution and result
encoding. A dedicated process enforces the execution deadline so timed-out
calculations cannot keep using the worker slot. Use `--request-timeout-ms` to
change the deadline (1–60,000 ms). Socket reads have a separate inactivity
limit of up to 2 seconds. The shared defaults are 8 MiB of input and 64 JSON
containers. Use `--max-input-bytes` or `--max-nesting` to lower them.
`--max-output-bytes` bounds serialized output (16 MiB by default).
`--max-render-pixels` lowers the renderer's pixel limit described in
[RENDERING.md](RENDERING.md). These are operational settings.
On the lane's g++-13 Release build, a 2048 × 1365 Wayfarer Anchorage render
used 16,773,120 combined pixels, emitted 444,276 artifact bytes, and took
0.22 s with 53,256 KiB peak CLI RSS. This gives a local reference for the
defaults. Deployment sizing requires measurements on the exact image digest.

`cmake --install build/shipyard --prefix PREFIX` installs the executable and
its data. `--assets DIR` selects the directory containing the verified schema,
rules and stock assets. `--rules FILE` explicitly selects an alternate validated
snapshot for CLI use. For HTTP it also requires the expected SHA-256 via
`--rules-sha256`. HTTP reads the snapshot and stock once at startup. Requests
carry embedded designs or installed IDs.

## C++ library

Link the CMake target `apsis::shipyard` and include
`<apsis/shipyard/loader.hpp>`. Load `SchemaSet::load("shipyard/schemas")`,
then `load_rules(exact_file_bytes, schemas)` once. Pass the immutable snapshot
to `import_definition`. No runtime schema fetch or external reference access
occurs. Keep the supplied schemas with the library. See [DEPENDENCIES.md](DEPENDENCIES.md).

`Result<T>` contains an optional value and sorted machine-readable issues
(code, severity, message, JSON Pointer path, details). A missing value is a
loading/input/calculation failure. Successful import means an inspectable
definition, not structural approval: readiness is null and pending issues name
#50/#51 and unresolved docking conventions. The wrapper identifies schema,
active rules version, and lowercase SHA-256 of the exact rules bytes, including
whitespace. Failed rules loading produces no snapshot or rules identity.
Imported caches and embedded rules are discarded and replaced by active data.

Migration-note overflow retains the newest ordinary notes in order and one
bounded dropped-history notice within the active count and text limits.
V4 exports set `migrationNotesDropped` when the first entry is this notice.
A cap of one retains only the notice. Import validates ordinary note text
before culling, and stable notes reimport identically. **Luna, under owner
delegation 2026-11-23** made the retention decision (#82).

Rules are the sole balance authority. Budgets are never clamped. Design names
are trimmed before applying the name cap; an empty result becomes
`Unnamed design` (including carried craft and blank-factory design defaults).
`technicalLimits.maxBlueprintNameCharacters` is 80;
`technicalLimits.maxBudgetInputCr` is 100000000, solely an input sanity limit.
Blueprint and ship/station default names count extended grapheme clusters using
vendored utf8proc, without Unicode normalization; generic schema, deck and note
lengths remain scalar-based. Decision: **Luna, under owner delegation 2026-11-23**.
The shipyard does not enforce player affordability. Ports have no size envelope;
hangars retain their rule-defined dimensions and deck count. Port F03 alignment
uses same-deck orthogonal centre distance. Docking uses the four right-angle facings.

Include `<apsis/shipyard/validator.hpp>` for the public operations:

~~~cpp
auto report = apsis::shipyard::validate(definitionBytes, rules, schemas);
auto docking = apsis::shipyard::dock(stationBytes, deckIndex, moduleId,
                                    visitorBytes, rules, schemas);
~~~

Both return the `apsis-shipyard-result-v1` JSON envelope. Validation includes a
recomputed definition when normalization succeeds, even on structural failure.
Docking reports each F18 check separately; `DockOptions` independently controls
`structural` (a), `portReachability` (b), `matchingAirlock` (c), and
`approachClearance` (d). CLI and HTTP always use defaults and never map request
fields to these switches; the public types remain for independent tests of the
real checks. The F03/F21 decision by Luna, under owner delegation 2026-11-23,
applies to ports. A compatible exterior outward-facing airlock on the port
deck satisfies check (c) if the exact footprint centres coincide or differ by
at most one cell along a single axis. Docking reads the port-only
`docking.alignment` policy from the loaded rules. The schema fixes the same-deck,
single-axis one-cell convention, which also applies to older v4 snapshots
without the policy. Hangar check (c) reports `pending_F21` for an eligible
airlock, independently of the cardinal-only F19 envelope fit.
See CONTRACT.md for complete check and diagnostic semantics.

Include `<apsis/shipyard/perf.hpp>` for performance and blank authoring sources:

~~~cpp
using namespace apsis::shipyard;
auto performance = perf(definitionBytes, rules, schemas);
auto loaded = perf(definitionBytes, rules, schemas, LoadFractions{.cargo = 0.5});
auto blankShip = perf(canonical_json(blank_blueprint(rules)), rules, schemas);
auto blankStation = perf(canonical_json(blank_blueprint(rules, BlankType::station)),
                        rules, schemas);
~~~

`perf` returns the same result envelope with `data.performance`, a recomputed
`data.definition`, and distinct `ready` and `jumpReady` flags. It reports current,
empty, half, and full scenarios, propellant and jump charges, endurance, and power
at idle, cruise, and jump. Optional fractions override current loads for the
requested design; carried craft retain their own current loads. Performance
findings use active rule severities, defaulting to `warning`; an active `error`
fails the result. Formula failures reject with structured errors, except the
exact pending-F20 evaluations in DESIGN.md: those emit `pending_F20` and omit
the values, including dependent values, without numeric substitutes. Blank
sources use active defaults and retain their structural validation report.
`blank_blueprint` throws `std::length_error` if generation would exceed 4096
decks or 8 MiB of deck names in total.

See [CONTRACT.md](CONTRACT.md) for input, formula, migration, numeric comparison,
and canonical serialization contracts. The five performance suites are listed
in [tests/README.md](tests/README.md).

Include `<apsis/shipyard/render.hpp>` for the headless CPU renderer. Its
`render` operation validates through the existing library and returns in-memory
per-deck PNGs, `stack.png`, a hashed manifest, and a deterministic stack ZIP.
See [RENDERING.md](RENDERING.md) for the public API, exact pixel/manifest contract,
operational bounds and independent-test surface.

Multi-deck holds and orthogonal docking follow the final decisions of
Luna, under owner delegation 2026-11-23. See [HOLDS.md](HOLDS.md) for the
optional rectangle/span records, ladder access, catwalk/open-column and
hangar boundaries, cargo interfaces, span labels and material accounting.
