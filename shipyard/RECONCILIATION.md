# Shipyard reconciliation with the logistics sandbox

[#56](https://github.com/gobha-me/apsis/issues/56) compares the active
[v4 rules](rules/apsis-rules-v4.json) with the checked-in
[layer 4a sandbox](../sim/SOURCE.md) at `20a8b718b0ed`. The Shipyard rules
govern design values. The sandbox values below describe the imported
simulation. [#134](https://github.com/gobha-me/apsis/issues/134) owns sim
adoption. [F26](FINDINGS.md#f26--sandbox-mass-and-range-reconciliation-56)
records the questions for Luna.

## Hull and component mass

Map sandbox `hullMass` to Shipyard `derived.structureMass` from the chosen
hull blueprint. The v4 importer counts structural floor cells across decks
and applies `formulas.structureMass = floorCount × floor.mass`. A floor is
2 × 2 m and contributes 0.15 t. Map each fitted sandbox component to the
corresponding catalogue part and add the actual installed `parts[].mass`,
including carried craft dry mass once. The result is Shipyard
`derived.dryMass = structureMass + componentMass`. Count cargo, propellant,
jump charges, and carried-craft loads separately in `loadedMass`.
An empty declared hold adds zero capacity or dry mass by itself. Sources:
[v4 structure and mass formulas](rules/apsis-rules-v4.json#L230-L259),
[v4 importer](src/import.cpp#L254-L328), and
[sandbox hull and fitted mass calculation](../sim/src/pilot/pilot.cpp#L8-L18).

| Hull | Sandbox space budget | Sandbox hull base | Shipyard v4 structure mass |
| --- | ---: | ---: | --- |
| Light | 50 | 30 mass | 0.15 t per floor cell in the mapped blueprint. |
| Medium (stock) | 120 | **40 mass** | 0.15 t per floor cell. The active rules provide no named Medium layout. Flag a mapped structure value other than **40** for #134's stock assertions. |
| Heavy | 160 | 80 mass | 0.15 t per floor cell in the mapped blueprint. |

The sandbox classes and budgets come from
[`params.def`](../sim/src/core/params.def#L31-L37). The Medium **50** in the
[layer 3 comparison](../sim/README.md#L187-L200) is a historical trial.
The stock default in the checked-in sandbox is **40**. At 0.15 t per whole
floor cell, 266 floors give 39.90 t and 267 give 40.05 t. An exact 40 t
requires a mapping decision. The 120 equipment-space budget cannot supply a
floor count. For scale, the [canonical Wren](fixtures/v3/apsis-wren-definition-v3.json)
has 142 floor cells and recomputes to 21.30 t of structure. It has no
approved Medium assignment.

The fitted-mass comparison can be reproduced from these pairs:

| Sandbox unit | v4 part | Mass per unit | Abstract equipment space |
| --- | --- | --- | --- |
| Drives 0.5, 1.0, 1.5, 2.0, 3.0 J | `drive05`, `drive10`, `drive15`, `drive20`, `drive30` | 4, 10, 18, 28, 50 | 4, 8, 14, 22, 40 |
| One jump of installed tank capacity | `tank` | 2 | 3 |
| 10 units of fitted ordinary/concealed hold | `cargo` / `hidden` | 3 / 4 | 8 / 16 |
| One shield point / resist weapon point | `shield` / `weapon` | 6 / 8 | 6 / 6 |
| One optional life-support refit point | `lifeReserve` | 4 | 6 |

Mass numbers in this table agree. Shipyard expresses them in tonnes.
`space` is the shared equipment number. The geometric footprint uses each
v4 part's `w` × `h` and can differ from `space` (the 2.0 J drive has 22
equipment space and a 3 × 4 footprint). The weapon row maps the pulse cannon's
numbers. A v4 beam laser has 10 t and 10 space, and the sandbox generic
weapon point has no separate beam entry. The sandbox's three-point limits and
gameplay effects are tied to its pilot simulation. Sources:
[v4 catalogue](rules/apsis-rules-v4.json#L655-L900),
[`lifeReserve`](rules/apsis-rules-v4.json#L398-L418),
[sandbox part parameters](../sim/src/core/params.def#L38-L60), and
[life-support parameters](../sim/src/core/params.def#L139-L147).

## Conflicts and scope differences

| Topic | Shipyard v4 | Checked-in sandbox |
| --- | --- | --- |
| **#99 dry-mass range and stock reference** | Effective space range uses `rating × performance.massReference / dryMass` in each load scenario. The reference is 100. Real hull floors and actual components supply the denominator. [Rules](rules/apsis-rules-v4.json#L97-L104), [range calculation](src/perf_calculation.cpp#L146-L166), [#99 scope](https://github.com/gobha-me/apsis/issues/99#issuecomment-7284961461). | `rEffPm` uses rating in mJ × 100 divided by `max(1, shipMass)` with integer truncation. `shipMass` is the independent hull plus fitted parts proxy. The baseline calculation is `40 + 18 + 6×2 + 8×3 = 94` mass and `1500×100 / 94 = 1595` mJ in sim integer arithmetic. Cargo and fuel fill already have no effect on this proxy. [Sandbox range](../sim/src/pilot/pilot.cpp#L8-L18), [stock parameters](../sim/src/core/params.def#L61-L63), [stock setup](../sim/src/pilot/pilot.cpp#L191-L197). |
| Cargo and fuel load mass | Ordinary and concealed cargo each contribute 1 t per loaded unit. Loaded jump charges contribute 0.25 t per charge. Sublight propellant and carried loads also contribute to loaded mass, while the installed tank and hold masses are dry. [Rules](rules/apsis-rules-v4.json#L97-L104), [load formulas](rules/apsis-rules-v4.json#L240-L259). | The stock 80 cargo units and six jump charges describe capacity. `shipMass` charges 3 per 10 units of hold capacity and 2 per jump of tank capacity. It adds neither actual cargo nor fuel fill, and has no separate sublight or carried-craft load mass. [Ship mass](../sim/src/pilot/pilot.cpp#L14-L17), [sandbox B2](../sim/apsis-v2-layer4a-spec.md#b2-ships-as-mass-and-space-switch-hulls). |
| Jump-drive prices | Catalogue prices for 0.5 / 1.0 / 1.5 / 2.0 / 3.0 J are **1,500 / 2,500 / 3,750 / 5,000 / 7,500 cr**. [Drive catalogue](rules/apsis-rules-v4.json#L655-L773), [owner decision](FINDINGS.md#f01--jump-drive-pricing). | Size-banded refits for those ratings cost **2,500 / 2,500 / 5,000 / 7,500 / 7,500**. The 0.5, 1.5, and 2.0 J prices differ. [Price bands](../sim/src/core/params.def#L64-L68), [drive refit rule](../sim/src/pilot/pilot.cpp#L72-L78). |
| Other refit prices | Two tank modules cost 5,000 cr in total. A life-support reserve costs 2,500 cr. [Tank](rules/apsis-rules-v4.json#L775-L797), [reserve](rules/apsis-rules-v4.json#L398-L418). | A +2 jump refit costs 2,500. A life-support refit uses 6 space and also costs 2,500. Ordinary hold, concealed hold, shield and weapon refits share the corresponding v4 module price for the units mapped above. A hull swap costs 7,500, with no whole-hull purchase counterpart in the v4 floor catalogue. [Refit rules](../sim/src/pilot/pilot.cpp#L72-L78), [sandbox B2](../sim/apsis-v2-layer4a-spec.md#b2-ships-as-mass-and-space-switch-hulls). |
| Life-support endurance | With life support installed, endurance uses 60 base days + 10 suit days + 30 per installed reserve point. [Rules](rules/apsis-rules-v4.json#L102-L104), [calculation](src/perf_calculation.cpp#L181-L185). | Hulls supply 60 / 90 / 120 days for Light / Medium / Heavy, plus a 10-day suit and 30 per refit point. Medium and Heavy can stretch hull life support by 50% by cutting off decks. [Sandbox parameters](../sim/src/core/params.def#L139-L147). |

The **1595 mJ** figure is the sandbox stock assertion reference for #134.
At an equal 94 t dry-mass input, the v4 formula yields about 1.595745 J
before output precision is applied. The #99 conflict is the source and
meaning of the denominator. In the sandbox it is a separate approximated
model. In Shipyard it comes from the selected physical design. A real
mapped stock design can move the assertion, even though the legacy sandbox
formula already ignored fill levels. Record the chosen Medium blueprint,
its floor-derived mass, and the resulting stock mass and range before
changing any sim assertion. Send any threshold movement to Luna under the
[#134 adoption gate](https://github.com/gobha-me/apsis/issues/134).
