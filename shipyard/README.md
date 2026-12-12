# Shipyard core

C++23 authoring library, independent of simulation and galaxy internals.
The library implements loading, schema checks, direct totals, explicit v3
migration, structural validation, docking checks, performance evaluation, and
headless PNG/ZIP rendering.
Public CLI/HTTP adapters remain separate work.

Build (CMake 3.20+, g++-13, OpenSSL 3.x development files):

~~~sh
cmake -S shipyard -B build/shipyard -DCMAKE_CXX_COMPILER=g++-13 -DCMAKE_BUILD_TYPE=Release
cmake --build build/shipyard --parallel 2
~~~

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

Rules are the sole balance authority. Budgets are never clamped. Design names
are trimmed before applying the name cap; an empty result becomes
`Unnamed design` (including carried craft and blank-factory design defaults). `technicalLimits.maxBlueprintNameCharacters` is 80;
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
operational bounds, and independent-test surface. CLI/HTTP adapters remain #52.

Multi-deck holds and orthogonal docking follow the final decisions of
Luna, under owner delegation 2026-11-23. See [HOLDS.md](HOLDS.md) for the
optional rectangle/span records, ladder access, catwalk/open-column and
hangar boundaries, cargo interfaces, span labels and material accounting.

The versioned station generator is available through
`<apsis/shipyard/generator.hpp>`. Call
`generate_station(seed, station_generator_version, rules, schemas)` with a
64-bit unsigned seed. Version 1 arranges a station's systems and a seeded
amenity along a single corridor. The seed, generator version and fingerprint
of the active rules fix the layout and canonical definition. The build report
comes from the ordinary validator, including `data.definition` and any
findings. Rule snapshots that cannot accommodate the layout and unsupported
generator versions return a structured failure.
