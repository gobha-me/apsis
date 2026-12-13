# Loader contract

## Input, formulas, and schemas

Strict UTF-8 JSON rejects duplicate keys after escape decoding, nonfinite
numbers, unknown versions/authoritative fields, invalid shapes, and excessive
nesting before totals. Defaults are operational parser bounds of 8 MiB per
document and 64 nested containers; callers can set `InputLimits`. These are
library resource guards, not game limits or deployment sizing. A checked SAX
DOM builder avoids rescanning arrays after each object while retaining the
duplicate-key, nesting, finite-number, and strict JSON checks. Schema checking
has a recursion-depth cap of 512 (`maxSchemaSteps`), not a total-work budget.
HTTP request threads need at least 1 MB of stack for these bounded recursive
checks (#52). The library has no wall-clock budget; the HTTP layer must enforce
the request time limit (#52). Draft schemas describe shape; the loader then
checks active catalogue references, grid coordinates, module IDs/nextId,
rotations, interfaces, carry depth, and limits.
C0 and DEL controls are rejected in labels/notes; no Unicode normalization
occurs. Blueprint names and ship/station defaults count extended grapheme
clusters under active `technicalLimits.maxBlueprintNameCharacters` (bundled 80),
including names in carried craft. Name counting is resolved by **Luna, under
owner delegation 2026-11-23**. Vendored utf8proc 2.12.0 / Unicode 18.0.0
supplies stateful UAX #29 segmentation. Generic JSON Schema `minLength` /
`maxLength`, deck names, and migration notes still count Unicode scalar values.
The design-name trim/fallback decision from
**Luna, under owner delegation 2026-11-23** (#81) applies before the grapheme
cap, to both v3/v4 blueprint names (including carried craft) and ship/station
blank-factory defaults.
Trim the surrounding ECMAScript whitespace scalars (space, NBSP, U+1680,
U+2000–U+200A, U+2028/U+2029, U+202F, U+205F, U+3000, U+FEFF);
C0 and DEL remain errors, not trimmable characters. Use the exact string
`Unnamed design` if trimming leaves an empty name. The resulting name must
fit the active grapheme cap, including when the fallback itself is too long.
All interior bytes and bytes outside trim margins are retained, and deck
names and migration notes are not trimmed. Name changes are reported at
their input paths. Same-rules canonical exports reimport without further
changes. Migration-note overflow is specified below (#82).
Integers accept mathematical integral JSON numbers, including
1.0, within active bounds and the interoperable exact range.

`SchemaSet::validate`, `import_definition`, `load_rules`, `validate`, `dock`, and `perf`
return at most 128 issues, including the truncation marker. On the 128th
attempted diagnostic for a returned list, collection stops with 127 ordinary
issues and one marker:
`code: "issues_truncated"`, `severity: "error"`, root `path: ""`, and
`details: {"limit": 128, "suppressedAtLeast": 1}`. Further issues are dropped
and remaining checks stop, so truncation makes the operation fail even if the
retained diagnostics were only warnings. `suppressedAtLeast` counts omitted
diagnostics as a lower bound; it does not count the unevaluated remainder or
claim a total issue count. Issues, including the marker, are sorted by path,
code, and severity. Diagnostics are bounded during collection rather
than accumulated in an unbounded temporary list. Internal schema-alternative
trials have the same bound; a truncated trial is a nonmatch, so another
alternative may still accept the input.
Structural issue collection, carried-craft diagnostics, performance formulas and
warning-only advisories, and docking's structural details use this same shared bound; no unbounded issue list is accumulated before
assembling the public result. A carried-craft failure summarizes its child
diagnostics without recursively copying their complete issue trees.
A truncated carried-craft report propagates its retained diagnostics and root
marker through the same cap. Truncation is terminal for `validate` and `dock`,
which return FAIL with `data: null`, as for top-level truncation.

All fifteen named formulas must exist. Numbers, per-formula variables, and
operator arrays form the entire expression format. Operators: add/mul take
2–64 operands, sub/div exactly 2, floor/ln exactly 1, min/max 1–64.
The 64-operand and 64-level formula guards are operational implementation bounds.
Unknown names/operators, wrong variables, malformed operands, and invalid arity
reject rules at load time (F10). Import evaluates structureMass, dryMass,
cargoMass, jumpFuelMass, and loadedMass for direct totals; `perf` evaluates
performance formulas with the same checked evaluator.
Missing operands, zero division, invalid logarithms, overflow, and nonfinite
intermediates fail with a formula path; no zero fallback exists.
Independent operands are checked even after another operand fails, so an F20
exclusion cannot hide an unrelated formula failure. Applicable blank and
engine-less cases return nonblocking `pending_F20` issues naming the excluded
evaluations. No excluded F20 value or numeric stand-in is emitted; blank imports
succeed with pending reports. See the performance contract below.

The local schema checker implements a bounded Draft 2020-12 vocabulary:
$schema, $id (root only), $ref (bundled documents and JSON Pointers), $defs,
type, properties, required, additionalProperties, propertyNames, items,
prefixItems, minItems/maxItems, minProperties/maxProperties, minLength/maxLength,
minimum/maximum/exclusiveMinimum/exclusiveMaximum, enum, const, uniqueItems,
anyOf/oneOf/allOf, not, if/then/else, pattern, and annotations title,
description, $comment, default, examples. Unsupported keywords and unresolved
references reject schema loading. Pattern support is intentionally limited to
the three bundled ASCII identifier, canonical coordinate, and lowercase SHA-256
patterns; matching is linear without recursive regular expressions. Nested
cache payloads are opaque informational data, discarded rather than executed.
This is not a general-purpose schema library.

## Migration and numbers

Migration accepts v3 blueprints/wrappers, validates source shape, fills only
missing optional metadata from active defaults, preserves geometry/IDs/order/
deck labels/budget/loads, normalizes design names as above, and recursively
migrates carried blueprints. v1/v2 return an actionable unsupported-version
error. Reports identify source/target
versions, rule-identity changes, and deterministic changes. The generated v3
conversion note includes `Normalized design names.` Export is always v4.

**Luna, under owner delegation 2026-11-23** resolved F22 migration-note overflow
(#82). After adding any generated notes, import applies the active
`maxMigrationNotes` count to each blueprint independently, including carried
craft. On overflow it keeps the newest `maxMigrationNotes - 1` ordinary notes
in their original order and reserves the first slot for a dropped-history
notice. A cap of one keeps only the notice. Ordinary input notes are checked
for type, controls, and the active `maxNoteLength` (Unicode scalars) before any
cull. Retained ordinary notes preserve their text and duplicates. Generated
conversion and rule-identity notes are appended unless an identical ordinary
note would survive the final retention.

The optional v4 blueprint field `migrationNotesDropped` accepts only `true`
and requires the first note to be `Older migration notes were dropped.` or `…`.
The field identifies that entry as the generated notice. The same text in
other entries or in a list without the field is ordinary note text. Import
uses the full notice when it fits the active text cap and the ellipsis
otherwise. Same-rules reimport preserves the retained list without another
cull or extra notice.

A changed history list produces a `migration_note_limit` warning with the
active `limit` and the `dropped` and `retained` counts of ordinary notes.
When a generated ordinary note exceeds the active text cap, import warns and
the migration report still records the associated change. These one-time
migration warnings remain in the import result rather than its exported
validation cache, so canonical export/reimport with identical rules is stable.

Import alone does not approve missing systems, overlaps, hull access, or
carried-fit legality; call `validate` for these checks. Migration never repairs
Rustbucket or other structural faults.

## Structural validation and docking (#50)

Direct import reports a `pending_docking` warning for F21 in the returned issues
and in the definition's `validation.issues`.

`validate(bytes, rules, schemas, ValidationOptions{}, InputLimits{})` accepts the
same v3/v4 blueprint or definition inputs as import. It returns the DESIGN.md
result envelope with active rules identity, sorted structured issues, and
`data.definition` plus migration details if normalization succeeds. Structural
errors retain the inspectable definition unless issue collection is truncated
or the hold-work budget is exceeded.
`data.structuralPass` and the envelope status describe the enabled structural
checks. Cached validation is discarded.
`validation.ready` is false on structural failure and null on structural pass;
`jumpReady` stays null in this structural operation; use `perf` for performance
and readiness.
Applicable `pending_F20` remains nonblocking and excluded values remain absent.
No performance warnings or affordability checks are introduced here.

CLI and HTTP always use default `ValidationOptions` and `DockOptions`; adapters
never map request fields onto these switches. The types remain in the public
library API because existing independent tests use them to exercise the real
checks without mocking. They are an explicit test seam, not adapter settings.
`ValidationOptions.crewRoutes` and `.approachClearance` default to true and are
reported in `data.checks`. Geometry uses active part footprints and cardinal
facing directions, four-neighbor floor/walk routes, and paired `verticalLink`
modules at matching coordinates on adjacent decks. Walkability follows the
active floor and part records. With production defaults, hull connectivity
matches v3: a structural flood starts at the first command module's origin,
crosses paired ladders, and reports any isolated floor cells, including a
separate floored deck with no ladder. Crew reach starts at one walkable service
cell beside that first command module, with the bottom edge considered first,
then left/right edges, then the top edge, matching v3 `bridgeStart`. The command
module does not connect otherwise separate crew routes. The explicit
`crewRoutes=false` test seam skips command-rooted cross-deck connectivity while
retaining local per-deck hull checks; adapters cannot select that seam. Missing floors,
overlap, out-of-grid footprints, duplicate unique systems, carried-fit
violations, and hold geometry faults retain specific issue codes and use the
`invalid_blueprint` severity family. All structural severities use the active
validation checks and their default severity; issue details identify the rule.
Carried blueprints use these same checks; their
occupied dimensions and deck counts are checked against carrier limits without
inventing docking rotations.

`dock(hostBytes, targetDeckIndex, targetModuleId, visitorBytes, rules, schemas,
DockOptions{}, InputLimits{})` requires a station host, ship visitor, and active
rule-defined target. `data.checks.a` through `.d` contain enabled flags, statuses,
and measured details. `DockOptions.structural`, `.portReachability`,
`.matchingAirlock`, and `.approachClearance` independently disable F18(a), (b),
(c), and (d). With defaults, (a) includes all host/visitor structural issues.
Disabling (b) also disables the selected target's crew-access finding inside
(a); disabling (d) likewise disables that target's approach finding inside (a).
Other modules retain their ordinary structural checks. Disabling (a) leaves
(b), (c), and (d) active.

With (a) and (c) enabled for a port and at least one aligned candidate, (a)
additionally requires at least one aligned visitor airlock to satisfy both
error-level crew access and clearance requirements, using the active
`unreachable_component` and `blocked_approach` severities (v3: error). If no aligned candidate meets all
error-level requirements, (a) supplements missing error diagnostics. Missing
warning-level diagnostics are added even when an aligned candidate meets all
error-level requirements. These supplemental findings are deduplicated against
ordinary structural findings by issue code and module path. A usable aligned
spare never removes an ordinary structural finding or changes its severity.
Disabling (c) suppresses only the alignment-specific supplemental findings
within (a), not the ordinary visitor structural checks. Disabling (a)
suppresses ordinary structural findings from the top-level issue list and
prevents supplemental ones; (c) does not duplicate them. This permits independent mutation
evidence for each check without mocking. Disabled checks are explicit in the
output.

**Resolved by Luna, under owner delegation 2026-11-23.** For ports, the
visitor airlock's deck index must equal the port's deck index. Measure between
the centres of the rotated footprints in grid cells. A qualifying offset has
zero displacement on at least one axis and an inclusive distance of at most
one cell along the other. Doubled integer centres preserve exact half-cell
offsets even on large sparse grids. The stock 2×2 port and 1×1 airlock differ
by half a cell on both axes at their nearest integer-grid placements, so they
fail the orthogonal test.

The optional `docking.alignment` policy requires `targetKind: port`,
`sameDeck: true`, `referencePoint: centres`, `distanceMetric: manhattan`,
`singleAxis: true`, and `maxDistanceCells: 1`. Docking reads the policy from the
loaded rules and uses the same values for older v4 snapshots without it. Port
check (c) details and the `dock_no_matching_airlock` issue details both report
these values, with the limit named `maximumDistanceCells` in the response.
Check (c) passes for any compatible exterior outward-facing airlock that
satisfies port alignment. Otherwise it fails with `dock_no_matching_airlock`.
The API reports candidate counts without selecting an airlock or transforming
the visitor. Visitor crew access and approach remain structural check (a)
requirements.

Ports have no size fields or envelope checks. For hangars, check (c) reports
`PENDING` with `pending_F21` if a compatible exterior outward-facing airlock
exists and reports `FAIL` with `dock_no_matching_airlock` otherwise. Hangars
report active width, length, and deck limits and enforce the exact deck limit.
F19 was resolved by
Luna, under owner delegation 2026-11-23: only the four right-angle facings are
allowed. The exact fit is `(w <= W && l <= L) || (l <= W && w <= L)`.
An over-limit visitor receives `dock_hangar_size_limit` with measured details;
no diagonal epsilon calculation or `pending_F19` is used.
No visitor rotation or airlock picker exists.

Multi-deck holds are accepted as optional blueprint `holds` records, including
within carried designs. [HOLDS.md](HOLDS.md) specifies the grid rectangle and
inclusive deck span, ladder access, catwalks, common open column, no hangar
overlap, direct cargo interfaces, span labels, and unchanged material totals.
These are the F11–F17 decisions of
Luna, under owner delegation 2026-11-23. Schema faults keep their ordinary
bounded diagnostics; no unsupported-feature copy or pending-hold parser runs.

Structural inspection allows up to 1,000,000 work units for hold records,
walkable-component construction for hold access, and hold geometry checks.
A blueprint and its entire carried-craft tree share this operational budget.
Docking gives the host and visitor separate budgets, including when F18(a) is
disabled. Exceeding the budget stops inspection with a
`structure_resource_limit` error and `details.limit: 1000000`. Its path points
to the hold list being checked, for example `/blueprint/holds` in standalone
validation or `/host/blueprint/holds` and `/visitor/blueprint/holds` in docking.
For a carried craft, the path includes the intervening deck, module, and
`craft` segments. `validate`, `perf`, and `dock` return FAIL with `data: null`.
`render` returns the same validation error with FAIL, `data: null`, and no
artifacts.

The independent tests session should exercise canonical structural outcomes,
rule-severity changes, ordinary ladders/crew routes, carried craft, each F18
switch with mutation evidence, multiple compatible airlocks, ports beyond former
size caps, cardinal hangar fits and deck limits under F19, and the remaining
pending gates.

## Performance (#51)

`perf(bytes, rules, schemas, LoadFractions{}, InputLimits{})` accepts the same
v3/v4 blueprint or definition inputs as import, normalizes with active rules,
and runs the existing structural checks. Imported `derived`, `validation`, and
embedded `rules` never supply calculation inputs. Optional `cargo`, `jumpFuel`,
and `sublightFuel` overrides must be finite fractions in [0, 1]; omitted fields
retain blueprint loads. Overrides are applied to the normalized root before
direct totals are calculated. Carried craft retain their own current loads.
The empty, half, and full scenario fractions come from the active rules.

Carried craft performance is evaluated recursively and exposed in
`performance.carriedCraft`. Nested issues retain active severities and identify
their blueprint/output locations; a child formula failure rejects the result.
This prevents a parent calculation from hiding a child-specific F10 failure.

The `apsis-shipyard-result-v1` envelope identifies operation `perf`, active rules,
and sorted issues. On successful calculation, `data.performance` and
`data.definition.derived.performance` contain current/empty/half/full mass,
thrust, acceleration, theoretical jump range, propellant, jump charges, endurance,
and idle/cruise/jump supply and demand. Space acceleration and theoretical jump
range use the design's dry mass, including carried craft dry mass. Cargo and fuel
fills change the reported loaded mass without changing either metric. The
definition retains recomputed direct costs. Reported jump-drive costs use active
part prices, including all five explicit range/price entries, without interpolation.

`data.ready` reflects structural and performance issues at active severities;
`data.jumpReady` additionally requires a drive, a currently loaded jump, and
sufficient jump power. Theoretical range alone does not establish either flag.
Performance checks read `validation.checks.<code>.severity`, defaulting to
`warning`; active `error` findings fail the result. Structural findings retain
their own active severities. Malformed input, invalid rules, and non-F20 formula
failures reject clearly; calculation failure returns null data.

Until Luna answers F20, omit exactly the excluded undefined results: blank
zero-mass ships/stations' acceleration and range division by `mass`, deltaV
division by `endMass` and ln(0), and fuel-to-dry-mass ratio division by `dryMass`;
engine-less designs' full/current burnSeconds and exhaustVelocity division by
zero `burnRate`. Each case returns structured `pending_F20` details. DeltaV
depending on omitted exhaustVelocity is also omitted with a pending dependency
issue. No zero, null metric, NaN, string placeholder, or successful unavailable
value substitutes for an excluded result. Other formula errors still reject,
including unrelated errors beside an excluded operand. Legitimate computed
zero-thrust/no-drive values remain numeric results.

`blank_blueprint(rules)` creates a ship using active defaults and minimum deck
count. `blank_blueprint(rules, BlankType::station)` creates a station explicitly.
Both throw `std::length_error` before allocating decks if generation would
exceed 4096 decks or 8 MiB of UTF-8 deck names in total. These operational
bounds apply only to blank generation.
Serialize either with `canonical_json` and pass it to `perf`; no prior editor
state is inherited. F20 does not reject these sources or Wayfarer Anchorage;
ordinary structural issues remain inspectable. Performance retains normalized
hold records through load overrides and uses the actual floor and catalogue
material described in [HOLDS.md](HOLDS.md).
Ports use the resolved F03/F21 same-deck orthogonal centre rule. Hangar alignment remains pending F21.

The five independent performance suites cover all four scenarios, load
overrides, carried loads and child-specific formula failures, all five explicit
drive prices, active severity changes, separate ready/jumpReady/range outcomes,
every F20 omission and dependency, and F10 rejection when an expression has
both F20 and non-F20 errors. They compare the rules-defined values of the five
preserved v3 goldens. F24 records v4 differences.

Computed comparisons use finite IEEE-754 binary64 values and absolute
`abs(a-b) <= numeric.epsilon` (currently 0.000001), without relative
tolerance. The `carried_fit` width/length checks reject only when
`actual > maximum + numeric.epsilon`. Hangar width and length in both cardinal
orientations and visitor deck limits use exact input-bound comparisons.
Input bounds, IDs, coordinates, versions, and counts are exact: epsilon never
admits an over-limit input. Computed masses are rounded at the
reference's direct-total boundaries to `numeric.precision` decimal places
(currently 6), nearest with ties toward positive infinity. Supported precision
is 0–15; overflow is an error. Other direct totals retain binary64 arithmetic.
Input numbers are not rounded on import.

`canonical_json` emits compact JSON, lexicographically ordered UTF-8 object
keys, original array/deck/module order and IDs, unescaped valid UTF-8, standard
JSON string escapes, and no trailing newline. Numbers use the pinned JSON
library's locale-independent shortest round-trip encoding; integer and floating
representations remain distinct (1 versus 1.0), floating negative zero becomes
0.0, and nonfinite programmatic values are rejected. Canonicalization is not
RFC 8785. No rounding or Unicode normalization occurs during serialization.
With the same rules bytes, export/reimport preserves the canonical definition
and adds no migration notes. Rule-file SHA-256 uses original bytes, never this
canonical form. Later independent tests should lock down the settled contracts.
F22 name-length counting, design-name trimming and fallback, and migration-note
overflow are resolved as specified above. The independent structural and
performance findings retain their existing scope.


## Headless rendering (#53)

The public `render` operation calls default production validation on the
normalized model and retains its issues. It emits no artifacts for invalid,
pending-feature, or over-limit input; successful rendering returns the standard
result envelope plus owned binary artifacts without writing files.
[RENDERING.md](RENDERING.md) specifies the fixed integer camera, rule-sourced
geometry, bundled font, zero allowed pixel variance, hashes, safe deck filenames,
fixed ZIP order/timestamps, and bounded operational options. Rendering assigns
no performance value or unresolved game rule.


## Historical hangar wording before final Argus r2

The following prior F19-related wording is retained verbatim as superseded
merge evidence. The current docking section above defines cardinal width and
length fit.

~~~text


Ports have no size fields or envelope checks. Hangars report active width,
length, and deck limits and enforce the deck limit. A visitor that fits without
rotation reports `widthLengthFit: true` without `pending_F19`. A visitor that
exceeds the envelope in both orientations reports `widthLengthFit: false` and
`dock_hangar_size_limit` at the active docking severity (v3: error), with measured
dimensions and limits, without `pending_F19`. Only a fit requiring rotation
remains uncertified with `pending_F19`; no dock can pass by ignoring that pending
fit. No visitor rotation or airlock picker exists.
~~~


<details>
<summary>Loader-stage snapshot at the main #62 squash</summary>

This snapshot is retained verbatim as historical merge evidence.
The current integrated contract and reviewed findings above govern.
No owner decisions are added and no FINDINGS IDs are renumbered.

~~~text
# Loader contract

## Input, formulas, and schemas

Strict UTF-8 JSON rejects duplicate keys after escape decoding, nonfinite
numbers, unknown versions/authoritative fields, invalid shapes, and excessive
nesting before totals. Defaults are operational parser bounds of 8 MiB per
document and 64 nested containers; callers can set `InputLimits`. These are
library resource guards, not game limits or deployment sizing. A checked SAX
DOM builder avoids rescanning arrays after each object while retaining the
duplicate-key, nesting, finite-number, and strict JSON checks. Schema checking
has a recursion-depth cap of 512 (`maxSchemaSteps`), not a total-work budget.
HTTP request threads need at least 1 MB of stack for these bounded recursive
checks (#52). The library has no wall-clock budget; the HTTP layer must enforce
the request time limit (#52). Draft schemas describe shape; the loader then
checks active catalogue references, grid coordinates, module IDs/nextId,
rotations, interfaces, carry depth, and limits.
C0 and DEL controls are rejected in labels/notes; no Unicode normalization
occurs. F22's name-length counting and label trimming/fallback choices are
**Open for Luna, not guessed**, with no value picked. The current loader's
Unicode scalar-value counting and preservation of empty or whitespace-only
labels without trimming or fallback are an **interim interpretation**. The
prototype instead uses JavaScript UTF-16 length units and trims labels with a
fallback. These differences are not a settled technical encoding contract.
Integers accept mathematical integral JSON numbers, including
1.0, within active bounds and the interoperable exact range.

`SchemaSet::validate`, `import_definition`, and `load_rules` return at most 128
issues, including the truncation marker. On the 128th attempted diagnostic for
a returned list, collection stops with 127 ordinary issues and one marker:
`code: "issues_truncated"`, `severity: "error"`, root `path: ""`, and
`details: {"limit": 128, "suppressedAtLeast": 1}`. Further issues are dropped
and remaining checks stop, so truncation makes the operation fail even if the
retained diagnostics were only warnings. `suppressedAtLeast` counts omitted
diagnostics as a lower bound; it does not count the unevaluated remainder or
claim a total issue count. Issues, including the marker, are sorted by path,
code, and severity. Diagnostics are bounded during collection rather
than accumulated in an unbounded temporary list. Internal schema-alternative
trials have the same bound; a truncated trial is a nonmatch, so another
alternative may still accept the input.

All fifteen named formulas must exist. Numbers, per-formula variables, and
operator arrays form the entire expression format. Operators: add/mul take
2–64 operands, sub/div exactly 2, floor/ln exactly 1, min/max 1–64.
The 64-operand and 64-level formula guards are operational implementation bounds.
Unknown names/operators, wrong variables, malformed operands, and invalid arity
reject rules at load time (F10). Only structureMass, dryMass, cargoMass,
jumpFuelMass, and loadedMass are internally evaluated for direct totals.
Missing operands, zero division, invalid logarithms, overflow, and nonfinite
intermediates fail with a formula path; no zero fallback exists.
There is no performance evaluation API here: acceleration/range/burnSeconds/
exhaustVelocity/deltaV/fuelToDryMassRatio remain for #51. Applicable blank and
engine-less cases return a nonblocking `pending_F20` issue naming the excluded
evaluations. No excluded F20 value or numeric stand-in is emitted, and blank
imports succeed with pending reports.

The local schema checker implements a bounded Draft 2020-12 vocabulary:
$schema, $id (root only), $ref (bundled documents and JSON Pointers), $defs,
type, properties, required, additionalProperties, propertyNames, items,
prefixItems, minItems/maxItems, minProperties/maxProperties, minLength/maxLength,
minimum/maximum/exclusiveMinimum/exclusiveMaximum, enum, const, uniqueItems,
anyOf/oneOf/allOf, not, if/then/else, pattern, and annotations title,
description, $comment, default, examples. Unsupported keywords and unresolved
references reject schema loading. Pattern support is intentionally limited to
the three bundled ASCII identifier, canonical coordinate, and lowercase SHA-256
patterns; matching is linear without recursive regular expressions. Nested
cache payloads are opaque informational data, discarded rather than executed.
This is not a general-purpose schema library.

## Migration and numbers

Migration accepts v3 blueprints/wrappers, validates source shape, fills only
missing optional metadata from active defaults, preserves geometry/IDs/order/
labels/budget/loads, and recursively migrates carried blueprints. v1/v2 return
an actionable unsupported-version error. Reports identify source/target
versions, rule-identity changes, and deterministic changes; notes are deduplicated
on reimport. Migration-note overflow handling (F22) is
**Open for Luna, not guessed**, with no value picked. As an
**interim interpretation**, the current loader preserves existing full note
lists and leaves extra changes in the report with a warning; the prototype
keeps the newest notes instead. This difference is not a settled technical
encoding contract. Export is always v4.
Missing systems, overlaps, hull access, and carried-fit legality remain for
#50; migration never repairs them.
Rustbucket remains available for later structural rejection.

Computed comparisons use finite IEEE-754 binary64 values and absolute
`abs(a-b) <= numeric.epsilon` (currently 0.000001), without relative
tolerance. Input bounds, IDs, coordinates, versions, and counts are exact:
epsilon never admits an over-limit input. Computed masses are rounded at the
reference's direct-total boundaries to `numeric.precision` decimal places
(currently 6), nearest with ties toward positive infinity. Supported precision
is 0–15; overflow is an error. Other direct totals retain binary64 arithmetic.
Input numbers are not rounded on import.

`canonical_json` emits compact JSON, lexicographically ordered UTF-8 object
keys, original array/deck/module order and IDs, unescaped valid UTF-8, standard
JSON string escapes, and no trailing newline. Numbers use the pinned JSON
library's locale-independent shortest round-trip encoding; integer and floating
representations remain distinct (1 versus 1.0), floating negative zero becomes
0.0, and nonfinite programmatic values are rejected. Canonicalization is not
RFC 8785. No rounding or Unicode normalization occurs during serialization.
With the same rules bytes, export/reimport preserves the canonical definition
and adds no migration notes. Rule-file SHA-256 uses original bytes, never this
canonical form. Later independent tests should lock down the settled contracts;
the three F22 prototype differences remain open and answer none of F11–F17 or
F19–F21.
~~~

</details>


## Historical numeric wording before Argus round 4

The following prior hangar and numeric-comparison paragraphs are preserved
verbatim as superseded merge evidence. The current structural validation and
docking section defines exact cardinal width and length fit and exact visitor
deck limits.

~~~text
Ports have no size fields or envelope checks. Hangars report active width,
length, and deck limits and enforce the deck limit. A visitor that fits without
rotation reports `widthLengthFit: true` without `pending_F19`. A definite size
error requires a rotation-proof bound: `min(w,l) > min(W,L)` or
`max(w,l) > hypot(W,L)`, where `w,l` are visitor dimensions and `W,L` are hangar
limits. Such a visitor reports `widthLengthFit: false` and
`dock_hangar_size_limit` at the active docking severity (v3: error), with measured
dimensions and limits, without `pending_F19`. Failure in both axis-aligned
orientations alone is insufficient. Every other case that does not fit unrotated
remains uncertified with `widthLengthFit: null` and `pending_F19`; no dock can
pass by ignoring that pending fit. No visitor rotation or airlock picker exists.

Computed comparisons use finite IEEE-754 binary64 values and absolute
`abs(a-b) <= numeric.epsilon` (currently 0.000001), without relative
tolerance. Input bounds, IDs, coordinates, versions, and counts are exact:
epsilon never admits an over-limit input. Computed masses are rounded at the
reference's direct-total boundaries to `numeric.precision` decimal places
(currently 6), nearest with ties toward positive infinity. Supported precision
is 0–15; overflow is an error. Other direct totals retain binary64 arithmetic.
Input numbers are not rounded on import.
~~~


## Main integration archive and required CI (#66)

The following complete main-side documentation is retained verbatim at this
plain merge. The current performance API described above remains active.
The required Mull exact-ratio and survivor-identity gate and C++ lint from
main apply to this integrated branch. Historical deferrals below stay
historical. No F finding was renumbered; repeated IDs retain their existing
meaning and text from the two parents.

<details>
<summary>Main-side documentation preserved at the #66 integration</summary>

# Loader contract

## Input, formulas, and schemas

Strict UTF-8 JSON rejects duplicate keys after escape decoding, nonfinite
numbers, unknown versions/authoritative fields, invalid shapes, and excessive
nesting before totals. Defaults are operational parser bounds of 8 MiB per
document and 64 nested containers; callers can set `InputLimits`. These are
library resource guards, not game limits or deployment sizing. A checked SAX
DOM builder avoids rescanning arrays after each object while retaining the
duplicate-key, nesting, finite-number, and strict JSON checks. Schema checking
has a recursion-depth cap of 512 (`maxSchemaSteps`), not a total-work budget.
HTTP request threads need at least 1 MB of stack for these bounded recursive
checks (#52). The library has no wall-clock budget; the HTTP layer must enforce
the request time limit (#52). Draft schemas describe shape; the loader then
checks active catalogue references, grid coordinates, module IDs/nextId,
rotations, interfaces, carry depth, and limits.
C0 and DEL controls are rejected in labels/notes; no Unicode normalization
occurs. F22's name-length counting and label trimming/fallback choices are
**Open for Luna, not guessed**, with no value picked. The current loader's
Unicode scalar-value counting and preservation of empty or whitespace-only
labels without trimming or fallback are an **interim interpretation**. The
prototype instead uses JavaScript UTF-16 length units and trims labels with a
fallback. These differences are not a settled technical encoding contract.
Integers accept mathematical integral JSON numbers, including
1.0, within active bounds and the interoperable exact range.

`SchemaSet::validate`, `import_definition`, `load_rules`, `validate`, and `dock`
return at most 128 issues, including the truncation marker. On the 128th
attempted diagnostic for a returned list, collection stops with 127 ordinary
issues and one marker:
`code: "issues_truncated"`, `severity: "error"`, root `path: ""`, and
`details: {"limit": 128, "suppressedAtLeast": 1}`. Further issues are dropped
and remaining checks stop, so truncation makes the operation fail even if the
retained diagnostics were only warnings. `suppressedAtLeast` counts omitted
diagnostics as a lower bound; it does not count the unevaluated remainder or
claim a total issue count. Issues, including the marker, are sorted by path,
code, and severity. Diagnostics are bounded during collection rather
than accumulated in an unbounded temporary list. Internal schema-alternative
trials have the same bound; a truncated trial is a nonmatch, so another
alternative may still accept the input.
Structural issue collection, carried-craft diagnostics, and docking's structural
details use this same shared bound; no unbounded issue list is accumulated before
assembling the public result. A carried-craft failure summarizes its child
diagnostics without recursively copying their complete issue trees.
A truncated carried-craft report propagates its retained diagnostics and root
marker through the same cap. Truncation is terminal for `validate` and `dock`,
which return FAIL with `data: null`, as for top-level truncation.

All fifteen named formulas must exist. Numbers, per-formula variables, and
operator arrays form the entire expression format. Operators: add/mul take
2–64 operands, sub/div exactly 2, floor/ln exactly 1, min/max 1–64.
The 64-operand and 64-level formula guards are operational implementation bounds.
Unknown names/operators, wrong variables, malformed operands, and invalid arity
reject rules at load time (F10). Only structureMass, dryMass, cargoMass,
jumpFuelMass, and loadedMass are internally evaluated for direct totals.
Missing operands, zero division, invalid logarithms, overflow, and nonfinite
intermediates fail with a formula path; no zero fallback exists.
There is no performance evaluation API here: acceleration/range/burnSeconds/
exhaustVelocity/deltaV/fuelToDryMassRatio remain for #51. Applicable blank and
engine-less cases return a nonblocking `pending_F20` issue naming the excluded
evaluations. No excluded F20 value or numeric stand-in is emitted, and blank
imports succeed with pending reports.

The local schema checker implements a bounded Draft 2020-12 vocabulary:
$schema, $id (root only), $ref (bundled documents and JSON Pointers), $defs,
type, properties, required, additionalProperties, propertyNames, items,
prefixItems, minItems/maxItems, minProperties/maxProperties, minLength/maxLength,
minimum/maximum/exclusiveMinimum/exclusiveMaximum, enum, const, uniqueItems,
anyOf/oneOf/allOf, not, if/then/else, pattern, and annotations title,
description, $comment, default, examples. Unsupported keywords and unresolved
references reject schema loading. Pattern support is intentionally limited to
the three bundled ASCII identifier, canonical coordinate, and lowercase SHA-256
patterns; matching is linear without recursive regular expressions. Nested
cache payloads are opaque informational data, discarded rather than executed.
This is not a general-purpose schema library.

## Migration and numbers

Migration accepts v3 blueprints/wrappers, validates source shape, fills only
missing optional metadata from active defaults, preserves geometry/IDs/order/
labels/budget/loads, and recursively migrates carried blueprints. v1/v2 return
an actionable unsupported-version error. Reports identify source/target
versions, rule-identity changes, and deterministic changes; notes are deduplicated
on reimport. Migration-note overflow handling (F22) is
**Open for Luna, not guessed**, with no value picked. As an
**interim interpretation**, the current loader preserves existing full note
lists and leaves extra changes in the report with a warning; the prototype
keeps the newest notes instead. This difference is not a settled technical
encoding contract. Export is always v4.
Import alone does not approve missing systems, overlaps, hull access, or
carried-fit legality; call `validate` for these checks. Migration never repairs
Rustbucket or other structural faults.

## Structural validation and docking (#50)

`validate(bytes, rules, schemas, ValidationOptions{}, InputLimits{})` accepts the
same v3/v4 blueprint or definition inputs as import. It returns the DESIGN.md
result envelope with active rules identity, sorted structured issues, and
`data.definition` plus migration details if normalization succeeds. Structural
errors retain the inspectable definition unless issue collection is truncated.
`data.structuralPass` and the envelope status describe the enabled structural
checks. Cached validation is discarded.
`validation.ready` is false on structural failure and null on structural pass;
`jumpReady` stays null until #51 evaluates rule-defined performance checks.
Applicable `pending_F20` remains nonblocking and excluded values remain absent.
No performance warnings or affordability checks are introduced here.

CLI and HTTP always use default `ValidationOptions` and `DockOptions`; adapters
never map request fields onto these switches. The types remain in the public
library API because existing independent tests use them to exercise the real
checks without mocking. They are an explicit test seam, not adapter settings.
`ValidationOptions.crewRoutes` and `.approachClearance` default to true and are
reported in `data.checks`. Geometry uses active part footprints and cardinal
facing directions, four-neighbor floor/walk routes, and paired `verticalLink`
modules at matching coordinates on adjacent decks. Walkability follows the
active floor and part records. With production defaults, hull connectivity
matches v3: a structural flood starts at the first command module's origin,
crosses paired ladders, and reports any isolated floor cells, including a
separate floored deck with no ladder. Crew reach starts at one walkable service
cell beside that first command module, with the bottom edge considered first,
then left/right edges, then the top edge, matching v3 `bridgeStart`. The command
module does not connect otherwise separate crew routes. The explicit
`crewRoutes=false` test seam skips command-rooted cross-deck connectivity while
retaining local per-deck hull checks; adapters cannot select that seam. Missing floors,
overlap, out-of-grid footprints, duplicate unique systems, and carried-fit
violations retain specific issue codes and use the `invalid_blueprint` severity
family. All structural severities use the active validation checks and their
default severity; issue details identify the rule. Carried blueprints use these same checks; their
occupied dimensions and deck counts are checked against carrier limits without
inventing docking rotations.

`dock(hostBytes, targetDeckIndex, targetModuleId, visitorBytes, rules, schemas,
DockOptions{}, InputLimits{})` requires a station host, ship visitor, and active
rule-defined target. `data.checks.a` through `.d` contain enabled flags, statuses,
and measured details. `DockOptions.structural`, `.portReachability`,
`.matchingAirlock`, and `.approachClearance` independently disable F18(a), (b),
(c), and (d). With defaults, (a) includes all host/visitor structural issues.
Disabling (b) also disables the selected target's crew-access finding inside
(a); disabling (d) likewise disables that target's approach finding inside (a).
Other modules retain their checks. Disabling (a) leaves (b) and (d) active.
Visitor-airlock crew access and clearance are structural findings under (a), at
the active `unreachable_component` and `blocked_approach` severities (v3: error).
They are not duplicated under (c). This permits independent mutation evidence
for each check without mocking. Disabled checks are explicit in the output.

Check (c) counts compatible, exterior, outward-facing airlocks without choosing
one. If a candidate exists, it returns `pending_F21` and status `PENDING` rather
than guessing visitor-deck mapping, a distance measure, reference point, or
inclusivity of the 1-cell bound. Overall docking is FAIL while certification is
pending (`data.pending=true`), even though the pending issue is a warning.
Ports have no size fields or envelope checks. Hangars report active width,
length, and deck limits and enforce the exact deck limit. Unrotated fit uses
exact input bounds, `w <= W && l <= L`, and reports `widthLengthFit: true`
without `pending_F19`. A definite size error requires a rotation-proof bound:
the exact input-bound comparison `min(w,l) > min(W,L)` or the computed diagonal
comparison `max(w,l) > hypot(W,L) + numeric.epsilon`, where `w,l` are visitor
dimensions and `W,L` are hangar limits. The diagonal uses the same absolute
epsilon convention as `carried_fit`; equality or excess within epsilon does not
establish a diagonal rejection. A visitor exceeding either bound reports
`widthLengthFit: false` and
`dock_hangar_size_limit` at the active docking severity (v3: error), with measured
dimensions and limits, without `pending_F19`. Failure in both axis-aligned
orientations alone is insufficient. Every other case that does not fit unrotated
remains uncertified with `widthLengthFit: null` and `pending_F19`; no dock can
pass by ignoring that pending fit. No visitor rotation or airlock picker exists.

Multi-deck hold behavior is unavailable pending F11–F17. The validator and dock
recognize a requested blueprint `holds` field (including nested carried craft).
They schema-check a bounded copy with only those unsupported fields removed
before emitting blocking `pending_F11` through `pending_F17` issues with null
data, once per finding kind rather than once per hold occurrence. Schema errors
take precedence over pending features. The original input is not normalized or
repaired by this probe.
They do not assign a hold schema, capacity, mass, access, or floor/traversal rule.
In particular they never misreport the intended opening as an ordinary missing
floor. The #49 importer and bundled schemas remain unchanged. Ordinary cargo
modules and adjacent-deck ladders continue to work normally.

The independent tests session should exercise canonical structural outcomes,
rule-severity changes, ordinary ladders/crew routes, carried craft, each F18
switch with mutation evidence, multiple compatible airlocks, ports beyond former
size caps, hangar limits subject to F19, and all pending gates. No new tests or
workflow steps are supplied by this implementation session.

Computed comparisons use finite IEEE-754 binary64 values and absolute
`abs(a-b) <= numeric.epsilon` (currently 0.000001), without relative
tolerance. The `carried_fit` width/length checks and hangar's computed diagonal
reject only when `actual > maximum + numeric.epsilon`. Hangar unrotated fit,
minimum-side rejection, and deck limits remain exact input-bound comparisons.
Input bounds, IDs, coordinates, versions, and counts are exact: epsilon never
admits an over-limit input. Computed masses are rounded at the
reference's direct-total boundaries to `numeric.precision` decimal places
(currently 6), nearest with ties toward positive infinity. Supported precision
is 0–15; overflow is an error. Other direct totals retain binary64 arithmetic.
Input numbers are not rounded on import.

`canonical_json` emits compact JSON, lexicographically ordered UTF-8 object
keys, original array/deck/module order and IDs, unescaped valid UTF-8, standard
JSON string escapes, and no trailing newline. Numbers use the pinned JSON
library's locale-independent shortest round-trip encoding; integer and floating
representations remain distinct (1 versus 1.0), floating negative zero becomes
0.0, and nonfinite programmatic values are rejected. Canonicalization is not
RFC 8785. No rounding or Unicode normalization occurs during serialization.
With the same rules bytes, export/reimport preserves the canonical definition
and adds no migration notes. Rule-file SHA-256 uses original bytes, never this
canonical form. Later independent tests should lock down the settled contracts;
the three F22 prototype differences remain open and answer none of F11–F17 or
F19–F21.

## Superseded original #66 contract text

The following verbatim original contract from `27b1e3b` is retained as history,
including the former F22 encoding choices and F18/F19 scope descriptions. The
reviewed current contract above is authoritative; the historical text does not
settle an open finding or override a correction. No F finding was renumbered.

<details>
<summary>Historical contract before the current #63 integration</summary>

# Loader contract

## Input, formulas, and schemas

Strict UTF-8 JSON rejects duplicate keys after escape decoding, nonfinite
numbers, unknown versions/authoritative fields, invalid shapes, and excessive
nesting before totals. Defaults are operational parser bounds of 8 MiB per
document and 64 nested containers; callers can set `InputLimits`. These are
library resource guards, not game limits or deployment sizing. Draft schemas
describe shape; the loader then checks active catalogue references, grid
coordinates, module IDs/nextId, rotations, interfaces, carry depth, and limits.
Text limits count Unicode scalar values, consistent with JSON Schema length
semantics; no Unicode normalization occurs. C0 and DEL controls are rejected
in labels/notes. Integers accept mathematical integral JSON numbers, including
1.0, within active bounds and the interoperable exact range.

All fifteen named formulas must exist. Numbers, per-formula variables, and
operator arrays form the entire expression format. Operators: add/mul take
2–64 operands, sub/div exactly 2, floor/ln exactly 1, min/max 1–64.
The 64-operand and 64-level formula guards are operational implementation bounds.
Unknown names/operators, wrong variables, malformed operands, and invalid arity
reject rules at load time (F10). Only structureMass, dryMass, cargoMass,
jumpFuelMass, and loadedMass are internally evaluated for direct totals.
Missing operands, zero division, invalid logarithms, overflow, and nonfinite
intermediates fail with a formula path; no zero fallback exists.
There is no performance evaluation API here: acceleration/range/burnSeconds/
exhaustVelocity/deltaV/fuelToDryMassRatio remain for #51. Applicable blank and
engine-less cases return a nonblocking `pending_F20` issue naming the excluded
evaluations. No excluded F20 value or numeric stand-in is emitted, and blank
imports succeed with pending reports.

The local schema checker implements a bounded Draft 2020-12 vocabulary:
$schema, $id (root only), $ref (bundled documents and JSON Pointers), $defs,
type, properties, required, additionalProperties, propertyNames, items,
prefixItems, minItems/maxItems, minProperties/maxProperties, minLength/maxLength,
minimum/maximum/exclusiveMinimum/exclusiveMaximum, enum, const, uniqueItems,
anyOf/oneOf/allOf, not, if/then/else, pattern, and annotations title,
description, $comment, default, examples. Unsupported keywords and unresolved
references reject schema loading. Pattern support is intentionally limited to
the three bundled ASCII identifier, canonical coordinate, and lowercase SHA-256
patterns; matching is linear without recursive regular expressions. Nested
cache payloads are opaque informational data, discarded rather than executed.
This is not a general-purpose schema library.

## Migration and numbers

Migration accepts v3 blueprints/wrappers, validates source shape, fills only
missing optional metadata from active defaults, preserves geometry/IDs/order/
labels/budget/loads, and recursively migrates carried blueprints. v1/v2 return
an actionable unsupported-version error. Reports identify source/target
versions, rule-identity changes, and deterministic changes; notes are deduplicated
on reimport. Existing full note lists are preserved; extra changes remain in
the report with a warning. Export is always v4. Import alone does not approve
missing systems, overlaps, hull access, or carried-fit legality; call `validate`
for these checks. Migration never repairs Rustbucket or other structural faults.

## Structural validation and docking (#50)

`validate(bytes, rules, schemas, ValidationOptions{}, InputLimits{})` accepts the
same v3/v4 blueprint or definition inputs as import. It returns the DESIGN.md
result envelope with active rules identity, sorted structured issues, and
`data.definition` plus migration details if normalization succeeds. Structural
errors retain the inspectable definition. `data.structuralPass` and the envelope
status describe the enabled structural checks. Cached validation is discarded.
`validation.ready` is false on structural failure and null on structural pass;
`jumpReady` stays null until #51 evaluates rule-defined performance checks.
Applicable `pending_F20` remains nonblocking and excluded values remain absent.
No performance warnings or affordability checks are introduced here.

`ValidationOptions.crewRoutes` and `.approachClearance` default to true and are
reported in `data.checks`. Geometry uses active part footprints and cardinal
facing directions, four-neighbor floor/walk routes, and paired `verticalLink`
modules at matching coordinates on adjacent decks. Walkability follows the
active floor and part records. Hull connectivity is checked within each deck;
crew connectivity between decks requires those ladder pairs. Missing floors,
overlap, out-of-grid footprints, duplicate unique systems, and carried-fit
violations retain specific issue codes and use the `invalid_blueprint` severity
family. All structural severities use the active validation checks and their
default severity; issue details identify the rule. Carried blueprints use these same checks; their
occupied dimensions and deck counts are checked against carrier limits without
inventing docking rotations.

`dock(hostBytes, targetDeckIndex, targetModuleId, visitorBytes, rules, schemas,
DockOptions{}, InputLimits{})` requires a station host, ship visitor, and active
rule-defined target. `data.checks.a` through `.d` contain enabled flags, statuses,
and measured details. `DockOptions.structural`, `.portReachability`,
`.matchingAirlock`, and `.approachClearance` independently disable F18(a), (b),
(c), and (d). With defaults, (a) includes all host/visitor structural issues.
Disabling (b) also disables the selected target's crew-access finding inside
(a); disabling (d) likewise disables that target's approach finding inside (a).
Other modules retain their checks. Disabling (a) leaves (b) and (d) active.
Visitor-airlock crew access and clearance are structural findings under (a), at
the active `unreachable_component` and `blocked_approach` severities (v3: error).
They are not duplicated under (c). This permits independent mutation evidence
for each check without mocking. Disabled checks are explicit in the output.

Check (c) counts compatible, exterior, outward-facing airlocks without choosing
one. If a candidate exists, it returns `pending_F21` and status `PENDING` rather
than guessing visitor-deck mapping, a distance measure, reference point, or
inclusivity of the 1-cell bound. Overall docking is FAIL while certification is
pending (`data.pending=true`), even though the pending issue is a warning.
Ports have no size fields or envelope checks. Hangars report active width,
length, and deck limits, enforce the deck limit, and leave width/length fit
uncertified with `pending_F19` until allowed rotations are settled. No dock can
pass by ignoring that pending fit. No visitor rotation or airlock picker exists.

Multi-deck hold behavior is unavailable pending F11–F17. The validator and dock
recognize a requested blueprint `holds` field (including nested carried craft)
and return blocking `pending_F11` through `pending_F17` issues with null data.
They do not assign a hold schema, capacity, mass, access, or floor/traversal rule.
In particular they never misreport the intended opening as an ordinary missing
floor. The #49 importer and bundled schemas remain unchanged. Ordinary cargo
modules and adjacent-deck ladders continue to work normally.

The independent tests session should exercise canonical structural outcomes,
rule-severity changes, ordinary ladders/crew routes, carried craft, each F18
switch with mutation evidence, multiple compatible airlocks, ports beyond former
size caps, hangar limits subject to F19, and all pending gates. No new tests or
workflow steps are supplied by this implementation session.

Computed comparisons use finite IEEE-754 binary64 values and absolute
`abs(a-b) <= numeric.epsilon` (currently 0.000001), without relative
tolerance. Input bounds, IDs, coordinates, versions, and counts are exact:
epsilon never admits an over-limit input. Computed masses are rounded at the
reference's direct-total boundaries to `numeric.precision` decimal places
(currently 6), nearest with ties toward positive infinity. Supported precision
is 0–15; overflow is an error. Other direct totals retain binary64 arithmetic.
Input numbers are not rounded on import.

`canonical_json` emits compact JSON, lexicographically ordered UTF-8 object
keys, original array/deck/module order and IDs, unescaped valid UTF-8, standard
JSON string escapes, and no trailing newline. Numbers use the pinned JSON
library's locale-independent shortest round-trip encoding; integer and floating
representations remain distinct (1 versus 1.0), floating negative zero becomes
0.0, and nonfinite programmatic values are rejected. Canonicalization is not
RFC 8785. No rounding or Unicode normalization occurs during serialization.
With the same rules bytes, export/reimport preserves the canonical definition
and adds no migration notes. Rule-file SHA-256 uses original bytes, never this
canonical form. Later independent tests should lock down these contracts.

</details>


<details>
<summary>Historical r1 text retained at the r2 integration</summary>

The following pre-r2 text is preserved verbatim from the Mull branch. It is
superseded by the current contract and reviewed F19/F23 rotation-proof bounds
and terminal-truncation behavior above; it assigns no current owner decision.
No FINDINGS IDs were renumbered.

```md
## Structural validation and docking (#50)

`validate(bytes, rules, schemas, ValidationOptions{}, InputLimits{})` accepts the
same v3/v4 blueprint or definition inputs as import. It returns the DESIGN.md
result envelope with active rules identity, sorted structured issues, and
`data.definition` plus migration details if normalization succeeds. Structural
errors retain the inspectable definition. `data.structuralPass` and the envelope
status describe the enabled structural checks. Cached validation is discarded.
`validation.ready` is false on structural failure and null on structural pass;
`jumpReady` stays null until #51 evaluates rule-defined performance checks.
Applicable `pending_F20` remains nonblocking and excluded values remain absent.
No performance warnings or affordability checks are introduced here.

CLI and HTTP always use default `ValidationOptions` and `DockOptions`; adapters
never map request fields onto these switches. The types remain in the public
library API because existing independent tests use them to exercise the real
checks without mocking. They are an explicit test seam, not adapter settings.
`ValidationOptions.crewRoutes` and `.approachClearance` default to true and are
reported in `data.checks`. Geometry uses active part footprints and cardinal
facing directions, four-neighbor floor/walk routes, and paired `verticalLink`
modules at matching coordinates on adjacent decks. Walkability follows the
active floor and part records. With production defaults, hull connectivity
matches v3: a structural flood starts at the first command module's origin,
crosses paired ladders, and reports any isolated floor cells, including a
separate floored deck with no ladder. Crew reach starts at one walkable service
cell beside that first command module, with the bottom edge considered first,
then left/right edges, then the top edge, matching v3 `bridgeStart`. The command
module does not connect otherwise separate crew routes. The explicit
`crewRoutes=false` test seam skips command-rooted cross-deck connectivity while
retaining local per-deck hull checks; adapters cannot select that seam. Missing floors,
overlap, out-of-grid footprints, duplicate unique systems, and carried-fit
violations retain specific issue codes and use the `invalid_blueprint` severity
family. All structural severities use the active validation checks and their
default severity; issue details identify the rule. Carried blueprints use these same checks; their
occupied dimensions and deck counts are checked against carrier limits without
inventing docking rotations.

`dock(hostBytes, targetDeckIndex, targetModuleId, visitorBytes, rules, schemas,
DockOptions{}, InputLimits{})` requires a station host, ship visitor, and active
rule-defined target. `data.checks.a` through `.d` contain enabled flags, statuses,
and measured details. `DockOptions.structural`, `.portReachability`,
`.matchingAirlock`, and `.approachClearance` independently disable F18(a), (b),
(c), and (d). With defaults, (a) includes all host/visitor structural issues.
Disabling (b) also disables the selected target's crew-access finding inside
(a); disabling (d) likewise disables that target's approach finding inside (a).
Other modules retain their checks. Disabling (a) leaves (b) and (d) active.
Visitor-airlock crew access and clearance are structural findings under (a), at
the active `unreachable_component` and `blocked_approach` severities (v3: error).
They are not duplicated under (c). This permits independent mutation evidence
for each check without mocking. Disabled checks are explicit in the output.

Check (c) counts compatible, exterior, outward-facing airlocks without choosing
one. If a candidate exists, it returns `pending_F21` and status `PENDING` rather
than guessing visitor-deck mapping, a distance measure, reference point, or
inclusivity of the 1-cell bound. Overall docking is FAIL while certification is
pending (`data.pending=true`), even though the pending issue is a warning.
Ports have no size fields or envelope checks. Hangars report active width,
length, and deck limits and enforce the deck limit. A visitor that fits without
rotation reports `widthLengthFit: true` without `pending_F19`. A visitor that
exceeds the envelope in both orientations reports `widthLengthFit: false` and
`dock_hangar_size_limit` at the active docking severity (v3: error), with measured
dimensions and limits, without `pending_F19`. Only a fit requiring rotation
remains uncertified with `pending_F19`; no dock can pass by ignoring that pending
fit. No visitor rotation or airlock picker exists.
~~~


Multi-deck hold behavior is unavailable pending F11–F17. The validator and dock
recognize a requested blueprint `holds` field (including nested carried craft).
They schema-check a bounded copy with only those unsupported fields removed
before emitting blocking `pending_F11` through `pending_F17` issues with null
data, once per finding kind rather than once per hold occurrence. Schema errors
take precedence over pending features. The original input is not normalized or
repaired by this probe.
They do not assign a hold schema, capacity, mass, access, or floor/traversal rule.
In particular they never misreport the intended opening as an ordinary missing
floor. The #49 importer and bundled schemas remain unchanged. Ordinary cargo
modules and adjacent-deck ladders continue to work normally.

The independent tests session should exercise canonical structural outcomes,
rule-severity changes, ordinary ladders/crew routes, carried craft, each F18
switch with mutation evidence, multiple compatible airlocks, ports beyond former
size caps, hangar limits subject to F19, and all pending gates. No new tests or
workflow steps are supplied by this implementation session.

Computed comparisons use finite IEEE-754 binary64 values and absolute
`abs(a-b) <= numeric.epsilon` (currently 0.000001), without relative
tolerance. Input bounds, IDs, coordinates, versions, and counts are exact:
epsilon never admits an over-limit input. Computed masses are rounded at the
reference's direct-total boundaries to `numeric.precision` decimal places
(currently 6), nearest with ties toward positive infinity. Supported precision
is 0–15; overflow is an error. Other direct totals retain binary64 arithmetic.
Input numbers are not rounded on import.

`canonical_json` emits compact JSON, lexicographically ordered UTF-8 object
keys, original array/deck/module order and IDs, unescaped valid UTF-8, standard
JSON string escapes, and no trailing newline. Numbers use the pinned JSON
library's locale-independent shortest round-trip encoding; integer and floating
representations remain distinct (1 versus 1.0), floating negative zero becomes
0.0, and nonfinite programmatic values are rejected. Canonicalization is not
RFC 8785. No rounding or Unicode normalization occurs during serialization.
With the same rules bytes, export/reimport preserves the canonical definition
and adds no migration notes. Rule-file SHA-256 uses original bytes, never this
canonical form. Later independent tests should lock down the settled contracts;
the three F22 prototype differences remain open and answer none of F11–F17 or
F19–F21.
```

</details>


<details>
<summary>Loader-stage snapshot at the main #62 squash</summary>

This snapshot is retained verbatim as historical merge evidence.
The current integrated contract and reviewed findings above govern.
No owner decisions are added and no FINDINGS IDs are renumbered.

~~~text
# Loader contract

## Input, formulas, and schemas

Strict UTF-8 JSON rejects duplicate keys after escape decoding, nonfinite
numbers, unknown versions/authoritative fields, invalid shapes, and excessive
nesting before totals. Defaults are operational parser bounds of 8 MiB per
document and 64 nested containers; callers can set `InputLimits`. These are
library resource guards, not game limits or deployment sizing. A checked SAX
DOM builder avoids rescanning arrays after each object while retaining the
duplicate-key, nesting, finite-number, and strict JSON checks. Schema checking
has a recursion-depth cap of 512 (`maxSchemaSteps`), not a total-work budget.
HTTP request threads need at least 1 MB of stack for these bounded recursive
checks (#52). The library has no wall-clock budget; the HTTP layer must enforce
the request time limit (#52). Draft schemas describe shape; the loader then
checks active catalogue references, grid coordinates, module IDs/nextId,
rotations, interfaces, carry depth, and limits.
C0 and DEL controls are rejected in labels/notes; no Unicode normalization
occurs. F22's name-length counting and label trimming/fallback choices are
**Open for Luna, not guessed**, with no value picked. The current loader's
Unicode scalar-value counting and preservation of empty or whitespace-only
labels without trimming or fallback are an **interim interpretation**. The
prototype instead uses JavaScript UTF-16 length units and trims labels with a
fallback. These differences are not a settled technical encoding contract.
Integers accept mathematical integral JSON numbers, including
1.0, within active bounds and the interoperable exact range.

`SchemaSet::validate`, `import_definition`, and `load_rules` return at most 128
issues, including the truncation marker. On the 128th attempted diagnostic for
a returned list, collection stops with 127 ordinary issues and one marker:
`code: "issues_truncated"`, `severity: "error"`, root `path: ""`, and
`details: {"limit": 128, "suppressedAtLeast": 1}`. Further issues are dropped
and remaining checks stop, so truncation makes the operation fail even if the
retained diagnostics were only warnings. `suppressedAtLeast` counts omitted
diagnostics as a lower bound; it does not count the unevaluated remainder or
claim a total issue count. Issues, including the marker, are sorted by path,
code, and severity. Diagnostics are bounded during collection rather
than accumulated in an unbounded temporary list. Internal schema-alternative
trials have the same bound; a truncated trial is a nonmatch, so another
alternative may still accept the input.

All fifteen named formulas must exist. Numbers, per-formula variables, and
operator arrays form the entire expression format. Operators: add/mul take
2–64 operands, sub/div exactly 2, floor/ln exactly 1, min/max 1–64.
The 64-operand and 64-level formula guards are operational implementation bounds.
Unknown names/operators, wrong variables, malformed operands, and invalid arity
reject rules at load time (F10). Only structureMass, dryMass, cargoMass,
jumpFuelMass, and loadedMass are internally evaluated for direct totals.
Missing operands, zero division, invalid logarithms, overflow, and nonfinite
intermediates fail with a formula path; no zero fallback exists.
There is no performance evaluation API here: acceleration/range/burnSeconds/
exhaustVelocity/deltaV/fuelToDryMassRatio remain for #51. Applicable blank and
engine-less cases return a nonblocking `pending_F20` issue naming the excluded
evaluations. No excluded F20 value or numeric stand-in is emitted, and blank
imports succeed with pending reports.

The local schema checker implements a bounded Draft 2020-12 vocabulary:
$schema, $id (root only), $ref (bundled documents and JSON Pointers), $defs,
type, properties, required, additionalProperties, propertyNames, items,
prefixItems, minItems/maxItems, minProperties/maxProperties, minLength/maxLength,
minimum/maximum/exclusiveMinimum/exclusiveMaximum, enum, const, uniqueItems,
anyOf/oneOf/allOf, not, if/then/else, pattern, and annotations title,
description, $comment, default, examples. Unsupported keywords and unresolved
references reject schema loading. Pattern support is intentionally limited to
the three bundled ASCII identifier, canonical coordinate, and lowercase SHA-256
patterns; matching is linear without recursive regular expressions. Nested
cache payloads are opaque informational data, discarded rather than executed.
This is not a general-purpose schema library.

## Migration and numbers

Migration accepts v3 blueprints/wrappers, validates source shape, fills only
missing optional metadata from active defaults, preserves geometry/IDs/order/
labels/budget/loads, and recursively migrates carried blueprints. v1/v2 return
an actionable unsupported-version error. Reports identify source/target
versions, rule-identity changes, and deterministic changes; notes are deduplicated
on reimport. Migration-note overflow handling (F22) is
**Open for Luna, not guessed**, with no value picked. As an
**interim interpretation**, the current loader preserves existing full note
lists and leaves extra changes in the report with a warning; the prototype
keeps the newest notes instead. This difference is not a settled technical
encoding contract. Export is always v4.
Missing systems, overlaps, hull access, and carried-fit legality remain for
#50; migration never repairs them.
Rustbucket remains available for later structural rejection.

Computed comparisons use finite IEEE-754 binary64 values and absolute
`abs(a-b) <= numeric.epsilon` (currently 0.000001), without relative
tolerance. Input bounds, IDs, coordinates, versions, and counts are exact:
epsilon never admits an over-limit input. Computed masses are rounded at the
reference's direct-total boundaries to `numeric.precision` decimal places
(currently 6), nearest with ties toward positive infinity. Supported precision
is 0–15; overflow is an error. Other direct totals retain binary64 arithmetic.
Input numbers are not rounded on import.

`canonical_json` emits compact JSON, lexicographically ordered UTF-8 object
keys, original array/deck/module order and IDs, unescaped valid UTF-8, standard
JSON string escapes, and no trailing newline. Numbers use the pinned JSON
library's locale-independent shortest round-trip encoding; integer and floating
representations remain distinct (1 versus 1.0), floating negative zero becomes
0.0, and nonfinite programmatic values are rejected. Canonicalization is not
RFC 8785. No rounding or Unicode normalization occurs during serialization.
With the same rules bytes, export/reimport preserves the canonical definition
and adds no migration notes. Rule-file SHA-256 uses original bytes, never this
canonical form. Later independent tests should lock down the settled contracts;
the three F22 prototype differences remain open and answer none of F11–F17 or
F19–F21.
~~~

</details>


## Historical numeric wording before Argus round 4

The following prior hangar and numeric-comparison paragraphs are preserved
verbatim as superseded merge evidence. The current structural validation and
docking section defines exact cardinal width and length fit and exact visitor
deck limits.

<details>
<summary>Historical r2 hangar and numeric wording before r4</summary>

This excerpt predates the cardinal-fit decision documented in the current
structural validation and docking section.

~~~text
Ports have no size fields or envelope checks. Hangars report active width,
length, and deck limits and enforce the deck limit. A visitor that fits without
rotation reports `widthLengthFit: true` without `pending_F19`. A definite size
error requires a rotation-proof bound: `min(w,l) > min(W,L)` or
`max(w,l) > hypot(W,L)`, where `w,l` are visitor dimensions and `W,L` are hangar
limits. Such a visitor reports `widthLengthFit: false` and
`dock_hangar_size_limit` at the active docking severity (v3: error), with measured
dimensions and limits, without `pending_F19`. Failure in both axis-aligned
orientations alone is insufficient. Every other case that does not fit unrotated
remains uncertified with `widthLengthFit: null` and `pending_F19`; no dock can
pass by ignoring that pending fit. No visitor rotation or airlock picker exists.

Computed comparisons use finite IEEE-754 binary64 values and absolute
`abs(a-b) <= numeric.epsilon` (currently 0.000001), without relative
tolerance. Input bounds, IDs, coordinates, versions, and counts are exact:
epsilon never admits an over-limit input. Computed masses are rounded at the
reference's direct-total boundaries to `numeric.precision` decimal places
(currently 6), nearest with ties toward positive infinity. Supported precision
is 0–15; overflow is an error. Other direct totals retain binary64 arithmetic.
Input numbers are not rounded on import.
~~~



</details>


</details>
