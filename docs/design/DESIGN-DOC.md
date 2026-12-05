Agent: Arete (combat timing patched 2026-12-01 ET; fun-pass notes and Structure decision added 2026-12-02 ET; D1–D5 folded 2026-12-02 ET, D1 amended 08:30 ET)
# Apsis Design Doc {#apsis.title}

Layer 9 · written 2026-11-30 · revised 2026-11-30 (layer 9b: sections 2, 3, 8 and 15 sourced from `SOURCES-9b.md`) · for Atlas (design), Argus (tests) and Engine (implementation) · fun-pass review: `FUN-PASS-ARETE-20261202.md` (notes marked "Agent: Arete" below)

**Status:** full draft. Draft due Thursday 3 December 2026; final due Friday 4 December 2026, 5:00 PM America/New_York [BRIEF-9].

**What this is.** One place that says what the Apsis logistics sandbox *is*, why each rule exists, what the eight simulation layers measured, and what is still an open call. It covers the master spec at rev 46 (`SPEC.md` in the code tree). The claude.ai spec doc (rev 41) is superseded and is not used here [SPEC header; R5].

**What this is not.** It is not a new layer of the sim. The sim is frozen for this layer: no new mechanics, no retuned placeholders, no new batch [BRIEF-9, notes on layer 8, items 1–2]. Historical measurements below come from existing reports or output files; later design decisions and their placeholder values are explicitly labelled, not simulation results.

**How to read it.**
- **Atlas (design):** sections 1–7 (the game, lore, look and feel, factions, rules with reasons, jumps, deep scans), then 8 (MVP scope) and 12 (open questions).
- **Argus (tests):** section 9 (balance results), section 10 (gates and the numbers they must hold), section 12 (what is known to miss and why).
- **Engine (implementation):** section 5 (rules), section 6 (jump API), section 11 (architecture, determinism, code map, pitfalls), and the decision tables in 13 and 14.

---

## 0. Sources and how numbers are cited {#apsis.sources.cite}

Every number carries a tag in square brackets. The tags mean:

| Tag | File |
| --- | --- |
| [R4f], [R5], [R6], [R7], [R8] | `REPORT-4f.md` … `REPORT-8.md` in `/config/apsis-sandbox` (the layer reports) |
| [README L2], [README L3], [README L4a], [README bubbles], [README 4b], [README 4c], [README 4d], [README speed] | The layer sections of `apsis-sandbox-v2-archive/README.md` for the layers that have no REPORT file: layer 2, layer 3, layer 4a, the jump-bubbles step (with the "Calls of 2026-11-20, 14:51" section after it), 4b, 4c, the 4d notes (the "Calls of 2026-11-22" and "Notes on 4d" sections), and the Speed section. These README sections are the delivered reports for those layers. |
| [HANDOFF §n] | `apsis-sandbox-v2-archive/HANDOFF.md`, section n |
| [NOTES L8] | `apsis-sandbox-v2-archive/NOTES.md`, the layer-8 entry |
| [SPEC x] | `apsis-sandbox-v2-archive/SPEC.md` rev 46, section x (A, B1–B8, C, D, E1–E6, P) |
| [file; Rn] | A data file in the tree (for example `e3e4_l8.txt`, `skillmap_l8.txt`), followed by the report that produced it |
| [BRIEF-9] | `/config/apsis-sandbox/BRIEF-9.md`, the brief for this layer |
| [Luna 2026-11-30] | Luna's update to the brief, given in the session: E3 read as "can stack" (option b) |
| [S9b §n] | `/config/apsis-sandbox/SOURCES-9b.md`, section n (and item, e.g. §2.1): recorded statements on lore, look and feel, factions and the MVP, with dates and attributions, compiled 2026-11-30 for the layer-9b revision. Used only in sections 2, 3, 8 and 15. |
| [BRIEF-9b] | `/config/apsis-sandbox/BRIEF-9b.md`, the brief for the layer-9b revision |

**Sample words used throughout:**
- **wide** = 150 random worlds, the sample that governs balance gates [HANDOFF §1; README 4d];
- **curated** = 7 hand-picked maps × 3 starts = 21 careers per style, report-only since 4f [R4f];
- **paired** = the same worlds with one change, so the difference is the change's effect; **t** is the paired t-statistic (|t| ≥ 2 is read as real) [R7; R8].
- **Net a year** = career worth gained per year: wallet − debt − advance + refit spend − repossession loss − impound loss [HANDOFF §7].

Layers 1 to 4e have no REPORT file in `/config/apsis-sandbox`; their figures cite the README section for that layer. This is listed as a source gap in section 15. The README's generated placeholder table ("Rules and placeholders", from `params.def` / `wparams.def`) is the single source for every placeholder value quoted from SPEC P. The only figures with no report behind them are release labels, which are design labels rather than measurements: combat at 0.10, before 1.0 [SPEC A10; Ruling (2026-11-30), superseding the earlier "after 1.0"], and a pre-1.0 (around 0.5) first itch.io release (section 8) [S9b §4.1].

---

## 1. The game in one page {#apsis.game.one-page}

**Apsis** is a space logistics game. The working title of the JavaScript prototype was "Apsis Drift 2D" (v0.20) [v020/README20.md]. The pilot flies a ship it designs, between star systems that houses and independents hold, and earns a living hauling freight, running packages and papers, relighting beacons, keeping toll beacons, or charting the deep black.

- **Pillars:** Exploration and Building [SPEC A1].
- **Player arc:** pilot for hire → cargo hauler → pathfinder [SPEC A1].
- **Styles are modes of play, not balanced pay.** The test is whether each of 11 styles can support itself through upgrades and building, not whether they earn the same [SPEC A4; README L3].
- **Nothing ends a run but death.** Debt, impound and exile are setbacks you fly on from. Death comes only from being lost in space (rescue can't arrive before life support runs out) or from a fatal hazard [SPEC scope, 2026-11-20].
- **Every danger is the pilot's choice.** The universe is generated but known. Jump danger comes from pushing past the drive's range, jumping again while the drive is hot, and jumping blind with poor plotting [SPEC A, notes on layer 5; R6].
- **Real time on top, a day tick underneath.** The game is real-time flight with accelerated space time; the sim models the economy and its consequences in days, and every player-facing step is an event the game can play one at a time [SPEC scope; SPEC C].

> **Agent: Arete** · 2026-12-02 ET · fun-pass, updated with D1 and D2. (1) "Every danger is the pilot's choice" means every danger is **shown before the pilot commits**: patrol scans, lost logs, the blockade cargo-loss roll and red misses are rolls, and each must be visible on the plan or the job card. (2) Fatal hazards are listed in D2 (section 1.2). Every death screen names its cause chain. Bankruptcy is a setback, not an ending (D1). Source: Salen & Zimmerman (discernability), Elias, Garfield & Gutschera.

**Why it is built this way.** The v0.20 prototype showed one build winning for 10 of 11 styles, stealth losing its slot everywhere, and only about 4% of smuggling departures logged [SPEC E3; v020/README20.md]. v2 is a clean C++23 rebuild meant to become the real game core, with rules chosen so that builds differ, logs make tradeoffs, and exploration pays [SPEC intro; SPEC E3].

### 1.1 Structure {#apsis.game.structure}
aliases: structure, completion, roguelite

Decision · Arete · 2026-12-02 07:33 ET · FTL, Hades · Apsis is a roguelite intended to have a known, reachable completion and a light story spine; runs are open-ended; lore fragments unlock across runs to explain why the world works as it does; lore content is Dreamer's.

> **Agent: Arete** · 2026-12-02 ET · constraints that follow. (a) The **completion condition** is not named yet; it must be a game state, not a story beat. A proposal is in the fun-pass doc (reach and chart a far pocket and bring the data home). (b) Lore unlocks live **outside** the deterministic sim (D3, standing). (c) Lore gives **information, never power**, so the cross-run layer cannot become a grind or a dominant strategy. (d) This keeps the stance in 2.1 ("roguelike, lore-heavy, not campaign-driven"): no campaign, but a reachable ending.

### 1.2 Decisions D1–D5 (2026-12-02 ET) {#apsis.decisions.d1-d5}

Agent: Arete

#### D1 · Bankruptcy is a setback, not an ending {#apsis.decisions.d1-bankruptcy}
aliases: bankruptcy, bankrupt mark, ten-year debt

Decision · Arete · 2026-12-02 08:25 ET, amended 08:30 ET · Elias, Garfield & Gutschera (catch-up, snowballing); Burgun (no decision in a slow loss); FTL and XCOM post-mortems (losses come from visible choices); the standing rule that only death ends a run · Ten years of continuous debt ending a career is a slow loss the player can't make a decision about, and it breaks the rule that only death ends a run. New rule: at the 10-year mark the ship is repossessed and sold, and the debt is written down by the sale value. Any remainder is forgiven, and the pilot restarts on the free starter with a visible bankrupt mark. A second bankruptcy while the mark is active does **not** end the career: it sends the pilot into the 0.11 debtors' prison setback (a deterministic timed exit), then a restart on the free starter with the mark renewed. Before 0.11 ships, it repeats the first-bankruptcy setback. Mark values are accepted as placeholders behind `bankruptMark` (default on): new debt is capped at the starter refit cost for 5 years; insurance and tow premiums are +50% while the mark is active; standing drops 1 tier and can be re-earned; after 5 debt-free years the mark clears and the bankruptcy count resets. The debt clock shows years in debt against the 10-year limit, and must be on screen from the first year in debt. The write-down is the way back from the free-starter garnish trap. 1.0 criterion 3 is unchanged. If the layer-8 core in #102 changes the debt path, D1 is revised, not reopened from scratch.

#### D2 · Death list for the 0.5 readout {#apsis.decisions.d2-death-readout}
aliases: death readout, death list, fatal paths

Decision · Arete · 2026-12-02 08:25 ET · Daedalus's read of `endCareer` on main; Salen & Zimmerman (discernability); Elias, Garfield & Gutschera · The 0.5 pre-commit death-risk readout covers only what is in code today: loss in space with life support out, and a bad landing in nebula or rogue fields (2‰). The "crew route >400‰ is death" line is **not a 0.5 rule**; it is planned for 0.12 (crew) and stays out of the readout until it exists. The readout uses analytic odds, never a dry-run, because a dry-run would leak the seeded outcome. Every death screen names its cause chain. If the layer-8 core in #102 changes the fatal paths, D2 is revised, not reopened from scratch.

#### D3 · Lore unlocks live outside the sim {#apsis.decisions.d3-lore-unlocks}

Decision · Arete · 2026-12-02 08:25 ET · FTL, Hades; the Structure decision in 1.1 · Standing rule: lore unlocks live outside the deterministic sim. The sim never reads the unlock store, and unlocks never change rules or odds. A save stays seed plus action log.

#### D4 · State-gated opening, 360-day clock as fallback {#apsis.decisions.d4-opening}

Decision · Arete · 2026-12-02 08:25 ET · OSR (limits from state, not an arbitrary clock); Koster · The opening is gated on state (the first dark out-and-back sold, or a delivery count), with the existing 360-day clock as the fallback. The expected pilot-digest move is accepted. Time-skip is approved as plain ticks.

#### D5 · Player-grade archetypes, report-only {#apsis.decisions.d5-archetypes}

Decision · Arete · 2026-12-02 08:25 ET · Elias, Garfield & Gutschera (dominant strategy); Burgun · Add player-grade archetypes as a report only, after S_COUNT, against the 9 styles on main. No tuning from them.

---

## 2. Lore and setting {#apsis.lore.setting}

> **Partly sourced (layer 9b).** Lore has a **stance**, not a finished setting. No houses, corporations or places are named, and no history or story text is in any source [S9b §1]. The only factual setting is the SPEC's, written as rules (SPEC A1–A3, B5, B7, E1). Nothing below is invented; story content is still open (see 1.1: lore content is Dreamer's).

### 2.1 Lore stance {#apsis.lore.stance}

- **The stance: roguelike, lore-heavy, not campaign-driven.** The design doc covers lore in that form [S9b §1.1]. Section 1.1 records the Structure decision that follows from it.
- **Story before gameplay, graphics last.** A settled principle recorded under the 23 November 2026 delegation, alongside: only death ends a run; no trapping debt; every ship buildable as hull plus parts; beacons net-positive [S9b §1.2]. Design calls on Apsis now sit with the leads, without a standing queue of questions left unresolved [S9b §1.2].
- **Rules already in the SPEC that sit with the stance:** nothing ends a run but death, and debt, impound and exile are setbacks the pilot flies on from [SPEC scope, 2026-11-20]; the universe is generated but known [SPEC A, notes on layer 5]. See section 1.
- **What the stance does not give:** names, myth, factions with identities, or campaign beats. "Lore-heavy, roguelike, not campaign-driven" is a stance, not a lore bible, and this doc does not write one [S9b §1, "What is not decided"; BRIEF-9b].

### 2.2 The setting as the SPEC states it (rules, not story prose) {#apsis.lore.spec-setting}

- **The Core** is the strongest faction. Its power comes from freight. It owns the known-world lanes and beacons and tolls transits at its tollgates into the heartland. A Core that keeps its home is weakened, not fallen [SPEC A2].
- **Sector houses** (the great houses) surround the Core. Beacons out in the sectors belong to whoever holds them [SPEC A2].
- **Minor houses, frontier stations, pirates and patrols** exist as in v0.20 [SPEC A2].
- **Independents** keep beacons no house wants, relighting them when they pay and letting them go when they don't [SPEC B5, beacon economics].
- **The dark edge.** Beacons lapse when a house is strained, get scuttled to deny rivals, or break down. Dark systems are unlit, untolled and unlogged, and dangerous to reach blind [SPEC A17; SPEC B5].
- **The deep black.** Past the frontier lie pockets: places, not stations, reachable only by a ship built to go there. They hold scarce markets, charts and hazard data [SPEC B7; R5].
- **Law is local.** Each house polices its own space. Exile from one house is enforced only by its patrols, only at docking. Unclaimed space has no patrols; bounty hunters arrive with combat, at 0.10, before 1.0 [SPEC A10; Ruling (2026-11-30)].
- **Prison is deferred.** Exile from every house leaves the independent stations as a rogue haven [SPEC scope, 2026-11-20].
- **Repossession is "new hotness back to noob":** the lender strips the ship to the free starter and the pilot flies on [SPEC B6].
- **The eleven ways to live** (the bot styles, frozen as intents) [SPEC E1]:

| Style | Intent |
| --- | --- |
| hauler | Legal freight only; never carries contraband |
| careful | Packages and smuggling inside a low risk limit; avoids known patrols |
| bold | Packages and smuggling at a higher risk limit; backs off a house that warned it |
| reckless | Takes any profitable job; runs from scans |
| payer | Like bold, but pays every fine at once |
| double agent | Spy work for any house; sells either side out when it pays |
| forgetful | Like careful, but leaves warrants unpaid and forgets them |
| builder | Relights dark beacons a house will buy back, salvages the abandoned ones, hauls in between |
| farmer | Builds and keeps system beacons for the tolls, hauls in between |
| pathfinder | Explores, and sells charts and beacon sites |
| crisis | Takes emergency and blockade jobs first |

### 2.3 Still needed (open calls; nothing here is decided) {#apsis.lore.still-needed}

- **Names:** houses (great and minor), corporations, the Core's title, places. The design doc is to cover factions and corps (recorded 2026-11-25; restated 2026-11-29), but no name exists in any source, and gobha-me/apsis has no faction-name list [S9b §3]. Section 4 keeps the factions as rules.
- **History and story:** the Core's history, why the pockets and the dark edge exist, the people, any story beats or events, and how "lore-heavy" content reaches the player in a non-campaign roguelike [S9b §1, "What is not decided"].
- **Who writes it:** lore content is Dreamer's (section 1.1). Until a named, approved lore document exists, the SPEC setting stays the only canon.

---

## 3. Look and feel {#apsis.feel.look}

> **Partly sourced (layer 9b).** The view is a 2D flat or top-down map, and that choice does not mean giving up rendering. Art direction is not set from above; the jump UI is already designed. No Apsis art, audio, typography or UI-style guide exists in gobha-me/apsis [S9b §2]. What the final look *is* remains an art-direction call.

### 3.1 Look and feel rulings {#apsis.feel.rulings}

- **2D map, without giving up rendering; art direction is not set from above.** Ruling (2026-11-25): the view is a 2D flat or top-down map, and that does not rule out lighting, shaders, animation or effects. Open look-and-feel questions are for the leads to resolve [S9b §2.1].
- **Who sets art direction (working default, not an art bible).** Atlas's working default puts art direction with Engine and Tween, with Argus checking taste. This staffing stands unless it is changed [S9b §2.1].
- **Graphics last.** Story before gameplay, with graphics last, is one of the settled principles recorded under the 23 November 2026 delegation [S9b §1.2].
- **The jump UI (designed 2026-11-24).** Two parts: a scrollable universe map with the player marked, where the pilot clicks (maybe drags) to place a destination and sees the jump's relative risk; then an optional drifting-lock mini-game with green, yellow and red landing bands. With a beacon at proper distance, green is the beacon (or a set point near it) and always lands clean. Without one, a proper-distance jump shows only a green band (an approximate pop-out) that can grow to a limit; yellow and red form when the pilot pushes past rated range or jumps again during cooldown, faster the harder they push [S9b §2.2]. The rules and the API behind it are in section 6.
- **What the target player values, not an Apsis art mandate** (recorded 2026-11-25) [S9b §2.3]. The target player values fun over perfection; a good story comes first. A move from pixel art toward a toon style is acceptable if animation is smooth and does not distract from play. Grading order for a single-player game: story first, then gameplay and controls nearly tied, graphics always last (audio was suggested but not confirmed). This is background for whoever sets art direction; it is **not** a pixel or toon mandate for Apsis.

### 3.2 The play model and screens already in the tree (sim facts, not art direction) {#apsis.feel.play-model}

**How it plays**
- **Real-time flight with accelerated space time.** The sim's day is the game's clock unit; a jump takes universe time in proportion to its length, twice as long blind [SPEC scope; SPEC B1].
- **Every step is an event.** A trip is a flight plan of jump legs; each leg resolves on arrival (miss, hazard, toll, log, scan); the pilot can re-plan, turn back or abort at any arrival [SPEC C3].
- **Encounters give the player a window.** A scan or stop is an event with a response: comply or run (a blind jump out, if there is fuel). Bots answer at once [SPEC C4].
- **A rendezvous is a scheduled meeting** with an NPC craft at a point in space, with a time window [SPEC C5].
- **Refuelling is a dock action** that takes dock time and leaves a log; passing through a lit system refuels nothing [SPEC C6].

**The ship as a place**
- In the game the hull is a floorplan and the parts are rooms and modules. Each build must pass walkability, docking and life-support checks [SPEC B2].
- Life support runs on fuel. Once the tank is empty, air and heat last a set number of days (hull, cut-off decks, refits, the flight suit and seat), scaled by life-support health [SPEC scope; SPEC B6].

**Screens the sim already feeds** (the UI itself is out of scope for the sim [SPEC A, notes on layer 5])
- **Jump forecast:** green, yellow and red band radii around the target, the odds before and after the lock, the strain and its parts (`jumpForecast`, `legForecast`) [SPEC B1; R6]. See section 6.
- **The drifting lock:** an optional jump mini-game whose result (`A_LOCK`, 0 to 1,000) shifts the miss odds by at most ±30% [SPEC B1; R6].
- **Toll screen:** for a kept beacon, a live estimate (passes, tolls, upkeep, net a month), last month as it happened, and the demand curve (`beaconCurve`) [SPEC B5; README 4c; README 4d].
- **Cargo screen:** the manifest (`mf`) and lots (`lots`) are ready for it [HANDOFF §5].
- **Point-of-no-return warning:** the ship warns when the jumps left equal the jumps needed to reach the nearest dock on the plan [SPEC B6].
- **Debt warnings** at 5, 8 and 9 years in debt, plus two over-the-limit warnings [HANDOFF §1; SPEC B6].

### 3.3 Still open (art-direction or open calls) {#apsis.feel.still-open}

- **What the look is:** art style, palette, lighting and effects, animation, typography, UI style. The working default puts this with Engine and Tween, Argus on taste [S9b §2.1; S9b §2, "What is not decided"].
- **Audio:** no direction in any source; "audio" appears only as an unconfirmed suggestion in the target-player notes [S9b §2.3].
- **An Apsis art guide** does not exist yet. **Recommendation (not decided):** whoever takes art direction writes one short guide, checked against the settled priorities (2D top-down map, rendering kept, story and play before graphics), before final assets are made.

**Recommended feel calls** (Atlas to confirm):
- Show the jump bands before every jump; green should look safe because it is safe (a beacon at proper distance always lands clean) [SPEC B1; R6].
- Warn a player who flies an explorer with reckless habits. The pathfinder-with-reckless-habits mix strands on 33% of deep runs and 149 of 150 die [R6; R8].

> **Agent: Arete** · 2026-12-02 ET · fun-pass, updated with D2. The second "feel call" above (warn a player who flies an explorer with reckless habits) is a **0.5 requirement**, not an optional recommendation: it is how a death on a deep run stays explainable. The 0.5 readout uses the D2 death list (loss in space with life support out; a bad landing in nebula or rogue fields at 2‰) and analytic odds, never a dry-run. It shows the estimated death risk and the life-support days against the rescue time **before the pilot leaves the anchor**. Crew-route death is not in the 0.5 readout (planned for 0.12). Source: Salen & Zimmerman; Elias, Garfield & Gutschera. Fun-pass issue 2, resolved by D2.

---

## 4. Factions {#apsis.factions.who}

**Who they are** [SPEC A2; SPEC B5]
- The **Core** (strongest, freight power, tollgates into the heartland).
- **Great houses** (sector houses), **minor houses**, **frontier stations**, **independents** (beacon keepers), **pirates**, **patrols**.

**How they decide** [SPEC B5; README L2]
- Each faction decides per resource and per relationship, from a snapshot of the world, every 30 days, staggered by a hash of its id so decisions don't all land on one day [SPEC B5; README L2].
- A decision is an **intent** (kind, object, amount, priority, bid, effective day). Kinds: move supply, buy or sell a contract, build or relight a beacon, assign patrols, set a toll, contest a junction or station, change stance.
- Each kind has a delay, so nothing reacts within the same day: strategic orders 10 days, supply 10, patrols 10, toll 30, contract 30, stance and patron 30, beacon 60 [SPEC P; README L2].
- **One clearing step** at the end of each day: inside a faction by priority; between factions, divisible objects pro rata by bid, indivisible objects to the highest bid, ties by hash; anything that doesn't clear is dropped and decided again next cycle.
- **Why:** no faction gains from acting first, and the result is the same at any thread count because decisions are pure functions of the snapshot and clearing is one sorted serial step [SPEC B5].
- **Why the strategic delay is 10, not 30:** 30 days halved conflict on 200 seeds; at 10 days conflict is within 1–11% of v0.20 [README L2].
- **Supply relief:** a station below 30% stock asks its house for one relief lot (20% of its capacity) [SPEC B5; README L2].

**Stances between great houses** (rule `stances`) [SPEC B5; README 4b]
- War while a contest stands; treaty above relation 500; embargo below −1,000; peace otherwise; each change is an intent with a 30-day delay. Stances are public [SPEC B5; README 4b].
- An **embargo** is the one that bites on pilots: a house won't take cargo bought from a house it embargoes. Treaty has no rule effect yet.

**Beacons and the economy around them** (rules `beacons`, `beaconecon`) [SPEC B5; README 4b; README 4c; README 4d]
- A beacon's worth to a keeper = tolls + dock fees + the trade it serves (10% of each route's per-stop delivered value) + territory (10% of the station's tax). Upkeep is 60 + a keeper's wage of 20 [SPEC B5; README 4c].
- Houses keep what they value, let indifferent beacons go dark, and **scuttle** a beacon only when denying rivals is worth more over 12 months than the 800 cost plus their own loss (trade share, dock and territory value, toll, and 80 of goodwill per trader). A scuttle costs 300 of standing with each trader and 2,000 of station mood [SPEC B5; README 4d].
- **Why the scuttle is weighed:** unweighed scuttling punished the house's own traders for free [README 4d].
- **Tolls:** traffic falls in a straight line to zero at 60 a pass, so the best toll is (choke − dock fee) ÷ 2. NPC owners charge their best toll at peace, cap a treaty partner at 10, and ban an embargoed or enemy house. A player's new beacon starts at a plain toll of 20 so the toll screen has something to find [SPEC B5; README 4d].
- **Scars heal:** independents relight at a small operator's price (3× for a scuttled beacon), and a scuttled beacon traders still use is relit when its take pays it back within 60 months [SPEC B5; README 4d].

**What the world does on its own** (no player)
- General war in 5.6% of 1,000 seeds, against v0.20's 7.3% [R8; HANDOFF §4].
- 177 scuttles and 2,164 weighed declines over 6 seeds × 150 years; 14.4% of beacons dark (2.5% scuttled, 8.8% let go, 3.1% broken) [R8; HANDOFF §4].
- A stable Core never goes to general war (0 of 3) [README L2].
- The world sim matches v0.20 at every month end on 7 seeds × 300 years with `intents` off (the port gate) [README L2].

**Frontier ambiguity** (rule `frontier`): a pilot's blind arrival is a contact on the dark edge, like an NPC's. A frontier contact-month is "alone" when no NPC came within 3 months. On the wide sample all 11 styles land in the 12–25% band [SPEC B5; README 4b].

---

## 5. The rules, with the reason for each {#apsis.rules.reasons}

This is the master spec at rev 46, rule by rule, in plain words, with why each rule exists. Every rule has an on/off switch (`RULE` in `src/core/params.def` or `src/world/wparams.def`) and every number is a vetoable placeholder (`PARAM`) unless marked final [HANDOFF §1; SPEC D]. The switch name is given as `rule`.

### 5.0 What changed from rev 42 to rev 46 {#apsis.rules.rev-changes}

| Rev | Layer, date | What it added | Source |
| --- | --- | --- | --- |
| 42 | 4f, 2026-11-23 | Region-design rule (station spacing sets smuggling pay); offences lapse (`offlapse`); careful backs off; curated span report-only; `graveAt`, `offLapseDays`, `fineCap` rows | [SPEC header; R4f] |
| 43 | 5, 2026-11-23 | Deep pockets and deep runs (B7); deep strandings (B6); `pocketJumpPm` 2.6 J; `pocketDataDays`; the freeform shipyard's "leave a part behind" | [SPEC header; R5] |
| 44 | 6, 2026-11-24 | Jump bands (`jumpbands`); stacked jobs v1 and cover; deep scans (`deepscan`, B8); mixes; E2 read as recklessness | [SPEC header; R6] |
| 45 | 7, 2026-11-25 | B4 stacked jobs in full (manifest, lots, multi-stop plans, packing; the floor job flies alone); the skill-tier map | [SPEC header; R7] |
| 46 | 8, 2026-11-29 | `jumps` off and `hulls` off built (E4 complete); dearer pushing (`pushcost`); repairs counted as jump risk | [SPEC header; R8] |

### 5.1 Standing rules (apply to everything) {#apsis.rules.standing}

| Rule | Why |
| --- | --- |
| Every rule has a switch; every number is a vetoable placeholder; KISS [HANDOFF §1] | Lets any number be vetoed and lets every rule be measured by turning it off (the E4 ablations). |
| Death is the only end state; debt, impound, exile and bankruptcy are setbacks [SPEC scope; D1] | A run should never be lost to bookkeeping. The player should always be able to fly on. Ten years of continuous debt is the D1 bankruptcy setback, not an ending. |
| Impound and repossession are one rule: `toStarter(W, why)` [HANDOFF §1; README 4d] | Either way the pilot gets the same beat-up free starter with a full tank. One path, one set of tests. |
| Credit is 50% of improvements; the free starter is never borrowable [SPEC B6; SPEC P; README bubbles] | Debt can only take what was added, so a broke pilot always keeps a ship. |
| Rescue is billed at the dock [SPEC B6] | The pilot chooses how to pay (wallet, debt, sell cargo, strip parts) when safe, not mid-crisis. |
| Life support runs on fuel [SPEC scope] | Ties fuel planning to survival and gives the stranding clock a reason. |
| Plotting skill is capped at 30% [SPEC B1; README bubbles] | Skill helps but cannot remove the risk of a pushed jump. |
| Integer maths, counter-based RNG, canonical action order, checkpoints; replay = live; native = WebAssembly [SPEC D] | A save is seed + action log, so determinism is a game requirement, not just a test. |
| The 150 wide worlds govern balance gates; the curated 21 careers are report-only [HANDOFF §1; R4f] | The curated reckless figure swung from 3,018 to 2,238 across small fixes; 21 careers can't judge a style with that much spread [README 4d]. |

### 5.2 Ships: mass and space, no slots (`hulls`, SPEC B2) {#apsis.ships.hulls}

- **A hull has a space budget and a base mass.** Every part takes space and adds mass; space is the only cap. Cargo mass is not counted [SPEC B2].

| Part | Space | Mass | Effect | Source |
| --- | --- | --- | --- | --- |
| Light hull | 50 budget | 30 | Small and fast | [SPEC B2; README L3] |
| Medium hull (stock) | 120 budget | 40 | Starting ship | [SPEC B2; README L3] |
| Heavy hull | 160 budget | 80 | Big hold, needs a big drive | [SPEC B2; README L3] |
| Drive 0.5 / 1.0 / 1.5 / 2.0 / 3.0 | 4 / 8 / 14 / 22 / 40 | 4 / 10 / 18 / 28 / 50 | Range in J | [SPEC B2; README L3] |
| Tank (1 jump) | 3 | 2 | One jump between docks | [SPEC B2; README L3] |
| Hold (10 units) | 8 | 3 | Cargo | [SPEC B2; README L3] |
| Hidden compartment (10 units) | 16 | 4 | Concealment subject to the scan rules in 5.2 and 5.6 | [SPEC B2; README L3] |
| Shield (1 point, max 3) | 6 | 6 | −20% misjump and hazard damage | [SPEC B2; README L3] |
| Weapon (1 point, max 3) | 6 | 8 | Historical +100‰ resist-roll effect; no 0.5 gameplay effect | [SPEC B2; README L3] |

- **Why mass and space, not slots:** under v0.20's slot limit, drive + hold + tank was best or tied-best for 10 of 11 styles and stealth lost its slot everywhere [v020/README20.md; SPEC E3]. Mass makes every part a trade against range.
- **Stock ship:** Medium hull, drive 1.5, hold 80, tank 6: space 96 of 120, mass 94, effective range 1.59 J [SPEC B2; README L3].
  - **Why it changed in layer 3** (spec had drive 1.0, Medium 100 space / 50 mass, Heavy 110 mass): at drive 1.0 too few homes had a dark system in reach; at mass 50 one home in eight couldn't do the dark out-and-back; at 100 space the 1.5 drive and tank 6 left no room for a hold refit; at Heavy 110 a heavy swap couldn't fly its routes [README L3].
  - With it, 83 of 87 homes (95%) can do a dark out-and-back on one tank without passing effective range; the 4 that can't are on maps with a single dark system [README L3].
- **Stock tank 6, chosen by sweep** (3 / 4 / 6): fewest strandings (0–0.06 per 1,000 legs), the dark run in year 1 in every career, best range. Tank 3 pays haulers 44% more but strands 6–7× as often [SPEC E6; README L3]. It is a balance lever, not a settled decision [README L3].
- **Stock ships are saved builds.** The shipyard is freeform; the starter (Medium, drive 1.5, 6 jumps, 80 hold), the runner (Light, drive 2.0, 4 jumps, 20 hold) and the freighter (Heavy, drive 2.0, 6 jumps, 100 hold) are builds that pass the builder's checks. **Why:** no special-case ships [SPEC B2, 2026-11-20; README bubbles; README L3].
- **Refits** buy one part, priced by size: up to 8 space 2,500; 9–16 space 5,000; 17+ and any hull 7,500. The span's three steps are cumulative refit spend of 2,500 / 7,500 / 15,000 [SPEC B2; SPEC P; README L3]. **Why:** the flatter ladder set for the span test [SPEC A4].
- **Hull swaps keep the parts that fit.** A refit can leave one part behind instead of buying one (no refund; no resale in v2) [SPEC B2; SPEC B7; R5]. **Why:** the explorer build needs it to fit a 3.0 drive in a Medium hull [R5].
- **Shields have a pre-combat role; weapons do not.** Weapons have no gameplay effect until combat (0.10); lawful-patrol resistance also stays out until combat, because it would be a charge [SPEC B2; Ruling (2026-11-30)]. No bot fits either in the archived batch; `shields` and `weapons` off change no wide career, so they are "reported plainly as earning nothing" [R7; e3e4_l8.txt; R8].
- **`hulls` off = the v0.20 fixed upgrades** (built in layer 8, for E4): the stock build plus at most 3 of four upgrades, each once (drive one rating up, hold +50%, a 10-unit compartment, tank +2), priced 2,500 / 5,000 / 7,500 by slots used; mass ignored [SPEC B2; R8].

#### Hold formula {#apsis.ships.hold-formula}
aliases: hand-carry, handGoods, hold formula

**Capacity contract for #99 (Agent: Codex).** The Game Design Lead's [2026-12-01 decision](https://github.com/gobha-me/apsis/issues/99#issuecomment-7322075196) makes capacity module-derived, not area-derived. For a whole hold H, let M(H) be the set of distinct physical cargo modules contained in its declared space (across decks). For a module m, `cargo(m)` and `hidden(m)` are its ordinary and concealed cargo-unit effects in the applicable rules snapshot (zero when absent).

- Ordinary capacity: `C(H) = sum(cargo(m) for m in M(H))`.
- Hidden capacity: `C_hid(H) = sum(hidden(m) for m in M(H))` (a smuggling hold's `hiddenCapacity`).
- Whole-hold total capacity: `C(H) + C_hid(H)` cargo units. Empty deck space, the declaration itself and hand-carried items contribute zero. Stacking checks cargo units and jobs taken, not cargo tonnage.
- Ship capacity is the same sum over distinct installed modules, whether or not declared in a hold. If declarations overlap or repeat, each may describe the same physical module but those capacities are not additive; allocation cannot use that module twice. The ship totals count it once, as required by the [#99 capacity-contract note](https://github.com/gobha-me/apsis/issues/99#issuecomment-7347012333). The declaration is a grouping, not another installed component.

**Mass formula and scope.** The existing Shipyard v4 rules (`shipyard/rules/apsis-rules-v4.json`) and `shipyard/src/import.cpp` use:

- Installed hold-module dry mass: `sum(partMass(m) for m in M(H))`. It is included once in the ship's component mass. The declaration adds no separate dry mass; structural floor mass is already accounted for by the ship's structure mass.
- Cargo load mass: `(loadedOrdinaryUnits + loadedHiddenUnits) * cargoMassPerUnit`. For a hold filled to fraction f of its capacity, this is `f * (C(H) + C_hid(H)) * cargoMassPerUnit`; at full capacity f = 1. For the whole ship, use the ship capacities without duplicate modules. The current v4 rules specify `cargoMassPerUnit = 1` tonne per unit. In particular, hidden cargo is not massless.
- Whole-hold module-plus-load mass = `sum(partMass(m) for m in M(H)) + (loadedOrdinaryUnits + loadedHiddenUnits) * cargoMassPerUnit`. This is a subtotal of ship mass, not a separate charge for the declared space.
- Ship dry mass = structure mass + component mass (including carried craft dry mass); loaded mass = dry mass + cargo load mass + jump fuel mass + sublight fuel mass + carried craft load mass. The #99 [0.5 implementation scope](https://github.com/gobha-me/apsis/issues/99#issuecomment-7284961461) requires space range to use **dry mass**, not loaded mass. Tonnage is relevant to in-atmosphere delivery (0.9), not the stacking limit.

These equations express the approved module-only capacity rule and existing mass arithmetic; they do not claim that a new hold record format, per-hold export fields or the final Engine/Argus mass-model mapping has been implemented or approved. #99 remains the implementation issue (dependencies #88, #102, #104).

**Hand-carry and special holds.** In 0.5 `handGoods = 0`, `handNotes = 1` (one zero-unit note) behind the `handcarry` switch. In 0.7 `handGoods = 2` cargo units for small lots or remnants, a switchable placeholder. Hand-carried goods are always visible to scans and never count toward `C` or `C_hid`. Ship 0.5 with `handcarry` off unless the ON/OFF comparison after #102 against all three #104 gates (smuggler ≥ 1.50×, zero calm strandings, reckless below its no-push line) leaves every gate value unchanged; record the comparison in the implementation PR. Parity is pending, not assumed. Special holds arrive in 0.7; the sole kind is `smuggling`. Under that rule contraband escapes a scan only inside a declared smuggling hold and within its module-derived `hiddenCapacity`. Other kinds wait until a job needs them.

> **Agent: Arete** · 2026-12-02 ET · fun-pass. Weapons do nothing until combat (0.10), so the 0.5 builder should hide them or label them "no effect until 0.10"; a visible part that cannot matter is a false choice. Shields keep a real effect and stay. Source: Burgun; Elias, Garfield & Gutschera (dominated option). Fun-pass issues 3 and 4.

### 5.3 Jumps measured in jump units (`jumps`, SPEC B1) {#apsis.jumps.units}

Full detail and the band design are in section 6. The rules:

- **One jump unit (J)** is the median lane length of the map: 12–16 map units on the curated seeds, median 14. v0.20's stock reach of 22 map units is about 1.4–1.8 J [SPEC B1; README L2].
- **Fuel:** the tank holds N jumps; every jump uses one whatever its length. It refills only when docked, for cash (10 a jump), or as an advance from the delivery's pay (+25%), or as debt if neither. **Why:** a broke pilot is never stuck [SPEC B1; SPEC P; README L3].
- **Drive rating is range in J** (0.5, 1.0, 1.5, 2.0, 3.0). **Mass scales it:** effective range = rating × reference mass (100) ÷ ship dry mass (the #99 0.5 rule; see 5.2). A ship can push to 1.5× effective range, at rising risk [SPEC B1; SPEC P; README L3].
- **Time:** universe time in proportion to length (2 days per J), twice that blind [SPEC B1; SPEC P; README L3].
- **Why J instead of hops:** range, mass and drive choice become a real design space, and a lit beacon becomes a safety and time choice rather than a free refuel [SPEC scope; SPEC C6].
- **`jumps` off = the v0.20 hop model** (built in layer 8): a hop is any pair of systems within 22 map units (+30% on a bigger drive), 2 + length ÷ 5 days (at most 7, doubled blind), no push and no cooldown, only blind hops spend fuel, no deep runs [SPEC B1; R8].

### 5.4 Stranding, rescue, debt and repossession (`rescue`, `pushcost`, SPEC B6) {#apsis.rules.rescue-debt}

- **Point of no return:** the ship warns when the jumps left equal the jumps needed to reach the nearest dock on the plan; bots treat it as a stop unless their plan refuels [SPEC B6].
- **Distress beacon:** response is fast within 1 J of a lane or lit beacon; deep in the black it is 10 days plus 30 per blind jump out [SPEC B6; SPEC P; README L3].
- **Price:** the crew's jumps out and back, each priced by its own misjump risk, plus the tow. A beacon leg (10‰) costs 600, a blind leg (40‰) 1,500; four blind jumps out come to about 12,500 with the tow [SPEC B6; SPEC P; README L3; README bubbles].
  - **Why priced, not flat:** rescue is a real operation with risk to its crew; the price makes deep flying a decision [SPEC B6; SPEC scope].
- **Two kinds of risk named apart:** *pilot risk* is the style's own flying (plotting, how low it lets the tank run, whether it heeds the warning). *Crew risk* — a crew route adding up to more than 400‰ is too risky to fly, and that is death — is **planned for 0.12 (crew), not a 0.5 rule**, and stays out of the 0.5 death-risk readout until it exists (D2) [SPEC B6; README 4b].
- **Life support days** come from the hull (Light 60, Medium 90, Heavy 120), plus 50% where decks can be cut off (Medium, Heavy), refit points, and the suit and seat [SPEC B6; README L4a].
- **Deep strandings:** the crew comes out along the charted deep jumps; each deep leg is priced as a blind leg in range (3,000 out and back) and adds 30 days of response. A Light hull can't wait out the roughly 130 days a crew needs to reach a pocket [SPEC B6; R5].
- **Dearer pushing (`pushcost`, layer 8):** a stranding on an ordinary trip flown strained (past rated range, a double jump, or blind past the green limit) is billed 100% more (`strandPushPct`). Deep runs are excluded, because their crew legs are already priced blind at the cap [SPEC B6; R8].
  - **Why:** the layer-7 map showed rescue as the one cheap part of the reckless's jump risk (36–64 a year). With the surcharge its jump cost (649 a year) is about its law cost (600) [R7; R8].
- **Debt never ends a run.** Fines and fuel when broke may go on debt automatically; a rescue does not. While anything is owed, the lender takes a cut of every payout (25% garnish) plus 1% a month interest. Too long over the limit (90 days) still means repossession to the free starter; warnings at 5, 8 and 9 years. A bare starter is never repossessed for being a starter [SPEC B6; SPEC P; README bubbles; README L3]. **Ten years of continuous debt is a setback, not an ending (D1, amended 08:30 ET):** the ship is repossessed and sold, the debt is written down by the sale value, any remainder is forgiven, and the pilot restarts on the free starter with a visible bankrupt mark (`bankruptMark`, default on). A second bankruptcy while the mark is active sends the pilot into the 0.11 debtors' prison setback (a deterministic timed exit), then a restart on the free starter with the mark renewed; before 0.11 ships, it repeats the first-bankruptcy setback. Placeholders: new debt is capped at the starter refit cost for 5 years; insurance and tow premiums are +50% while the mark is active; standing drops 1 tier and can be re-earned; after 5 debt-free years the mark clears and the count resets. The debt clock shows years in debt against the 10-year limit, on screen from the first year in debt. See section 1.2.
  - **Why:** "new hotness back to noob" is a setback the player recovers from; a trapping debt, or a slow loss the player can't decide about, would be an end state by another name [SPEC B6; R4f; D1].
- **Tow insurance:** a 30-a-month premium pays rescue bills up to 5,000 a claim [SPEC P; README bubbles].

> **Agent: Arete** · 2026-12-02 ET · fun-pass, updated with D1 and D2. (1) The "crew route over 400‰ is death" line is **planned for 0.12, not a 0.5 rule**, and is out of the 0.5 readout until crew exists (D2). The life-support clock and the D2 death list must be **visible before commit**. (2) D1 settles the debt-after-repossession fact: at the 10-year mark the ship is sold, the debt is written down, any remainder is forgiven, and the pilot restarts on the free starter with a bankrupt mark. A second bankruptcy is a setback (0.11 debtors' prison, or a repeat of the first setback until 0.11 ships), never an ending. (3) The debt clock shows years against the 10-year limit. Other timers still need a player-time translation. Source: Elias, Garfield & Gutschera (a snowball needs a catch-up path); Koster. Fun-pass issues 2 and 5, resolved by D2 and D1.

### 5.5 Law: heat, warrants, exile (SPEC A6–A11, B3, calls 4d–4f) {#apsis.law.heat}
aliases: heat, wanted level, warrants

- **Getting caught hurts but doesn't punish.** Everything short of death is recoverable, and a floor job is always available [SPEC A6].
- **Charges** are minor or serious; grave exists only through escalation and stops at exile. A paid warrant still counts toward escalation [SPEC A7].
- **Heat is the active search** and fades while the pilot goes unseen. Warrants are the record; they stay on file and stop being actively hunted when heat is low [SPEC A9].
- **Minor warrants lapse** after 720 days unseen; serious ones stay on file [SPEC A8; SPEC P; README L4a].
- **Exile** covers one house's space for 1,800 days, enforced only at docking. A breach is a serious charge plus a term restart, never an ending [SPEC A10; SPEC P; README L4a].
  - **Why docking-only:** a deliberate change from v0.20, where taking the house's jobs or being scanned mid-offence also counted [SPEC A10].
- **Ways out of a warrant:** pay the fine; inform (pays 800, then locks the pilot out of courier and spy work for 3,600 days); or go into debt with 25% garnishment [SPEC A11; SPEC P; README L4a].
- **Enforcement, not pay, brings smugglers down** (Ruling, 2026-11-22): patrol scans at 100‰ (was 40); a charge with contraband aboard adds 200% of the job's pay to the fine under a cap of 3,000 (was 600); a grave offence impounds the ship to the free starter, on top of exile (`impound`) [SPEC B5; README 4d].
  - **Why:** smuggling pay is unchanged, so a clean run is still the best-paying trip; the risk is what balances it [SPEC B5].
- **Old offences lapse (`offlapse`):** only offences with one house inside 1,800 days (5 years, final) count toward the grave one (3 offences) [SPEC B5 notes on 4e; R4f; R5].
  - **Why:** careful was impounded in 67 of 150 careers in 4e because warrants decades apart counted as a grave offence; with the lapse and backing off, 0 of 150 [R4f].
- **Careful backs off a house that warned it**, as bold and payer do; forgetful doesn't, by design [SPEC B5 notes on 4e; R4f].
- **Careful impound gate (final):** careful's share of careers impounded at least once must be at most a third of reckless's [SPEC B5 notes on 4f; R5].

### 5.6 Logs read by interest (`interest`, SPEC B3) {#apsis.rules.logs}

- Each departure is classed by who owns the station (O), who issued the job (I) and where it goes (D):
  - **Own mission** (I = O): no heat to others.
  - **Tolerated** (I ≠ O, D is O or O's ally, legal cargo): 25% heat [SPEC B3; SPEC P; README L4a].
  - **Stands** (anything else, including all contraband): 100% heat [SPEC B3; SPEC P; README L4a].
  - **Odd** (a rival's mission, no cargo aboard): 25%, never a charge (could be exploring) [SPEC B3; SPEC P; README L4a].
- **Lost logs:** a friendly manager (5+ deliveries) or a discontent station loses a standing log with 500‰ chance [SPEC B3; SPEC P; README L4a].
- **Smuggling and spy jobs are issued by parties other than the station owner** by construction [SPEC B3].
  - **Why:** in v0.20, 103 of about 109 bold departures per career were the owner's own jobs and went unlogged, so only about 4% of smuggling was ever logged [SPEC B3; v020/README20.md].
- **Target:** 25–50% of smuggling departures logged. Layer 8: 39.8–47.2% for five law styles (met); the double agent 66.2% on 491 departures (miss) [SPEC B3; e3e4_l8.txt; R8].
- **Stealth has one role:** the archived sim treats cargo in a hidden compartment as scan-protected. For the 0.7 declared-hold rule, protection applies only to contraband within the declared smuggling hold’s module-derived `hiddenCapacity` (5.2); hand-carried goods are scan-visible. A log is beaten only by a rendezvous, cover or a lost log. v0.20's stealth extras (faster heat fade, quieter arrival) are dropped [SPEC B3; SPEC F].

### 5.7 Jobs, rendezvous, stacking and cover (`meet`, `stack`, `cover`, SPEC A19, B3, B4) {#apsis.rules.jobs}

- **Job kinds:** haul, courier package, spy, toll-dodge, floor job. Courier and spy unlock after a set number of deliveries [SPEC A19]. Emergency jobs pay a ×2 bonus; blockade ×3 with a 6% cargo-loss risk [README L3].
- **New pilots** see only posted jobs to lit systems within effective range for their first 360 days [SPEC E6; README L3]. **Why:** the intended opening (survey nearby bodies, one dark out-and-back, then the board opens) [SPEC E6]. **D4:** the opening is gated on state (the first dark out-and-back sold, or a delivery count), with this 360-day clock as the fallback. The expected pilot-digest move is accepted. Time-skip is approved as plain ticks. See section 1.2.
- **Rendezvous** are offered when a direct run would leave a standing log or arrive 2 J or more deep: a meet within 1 J of the destination's border, a 10-day window, no log at the meet, pay = direct pay + the extra legs + 25%. A missed meet fails the job with no charge [SPEC B3; SPEC P; README L4a].
  - Layer 8: meet jobs pay 140.8–190.3 a day against 105.5–137.3 direct for every law style (met) [e3e4_l8.txt; R8].
- **Stacked jobs (B4 in full, layer 7):** a manifest is a lead job plus any number of further jobs; at most one courier or spy job, and it leads, because the law reads the lead job. A rendezvous flies alone. Lots are bound for a stop; what is left there becomes the pilot's own. Every stop is a dock; the pilot flies one leg at a time and may re-plan at each stop; deadlines are checked at each dock [SPEC B4; R7].
- **Bots pack** by exhaustive search over up to 3 jobs from the best 12 candidates and every order of their stops, then up to 2 own-account lots; a pack is taken only when it is stacked and beats the style's own best single choice per day [SPEC B4; R7].
  - **Why "only when better per day":** stacking stays pay-neutral (every style's paired t within ±1.8 at layer 7) [R7].
- **The floor job flies alone** (`packFloor` 0, already settled): it is the safety net, and letting it ride raised the hauler's median 84–85% and failed the smuggler gate at 1.19× [SPEC B4; R7; R8].
- **Cover:** a legal haul sharing the departure and a destination with a contraband job halves that job's departure heat and the scan odds on the shared legs. Layer 8: 11.6 heat a run with cover against 23.2 without, 50% less (E3 wants 30%: PASS) [SPEC B4; R8].
- **Seizure** takes the contraband only; legal jobs fly on [SPEC B4].
- **E3 "stacked jobs used"** is now read as "can stack" (Luna, option b); the 25% use row misses (0.6–3.6% of laden trips) and is not tuned. See section 12.1 [Luna 2026-11-30; R8].

> **Agent: Arete** · 2026-12-02 ET · D4. The 360-day opening clock stays as the fallback; the opening itself is gated on state, and time-skip is approved as plain ticks. See section 1.2.

### 5.8 Exploration: dark systems, pockets, deep runs (`pockets`, `farpay`, SPEC A12, A17, B7) {#apsis.rules.exploration}

- **Opening:** survey the home system's bodies (3 days, no jump, pays 150), then one dark system out and back (the chart sells for 600), then the board [README L3; SPEC E6]. Early game at tank 6: first survey on day 1, first dark out-and-back on day 22 (medians), no year-1 strandings [SPEC E6; README L3].
- **Pockets:** 2 per map, anchored on the frontier stations farthest from the Core home; each lies 2 blind jumps of 2.6 J past its anchor, straight away from the Core [SPEC B7; R5].
  - **Why 2.6 J:** past the stock ship's pushed range at every swept tank (2.39 J at tank 6, 2.55 J at tank 3); the old 1.9 J was set for the 1.0 stock drive [SPEC B7; R5].
  - **Why a place, not a station:** KISS; the world sim never sees it, so world gates are untouched [SPEC B7; R5].
- **A deep run** leaves the anchor with the tank at least out and back and flies the line on one tank, every jump blind. A yellow miss pays sub-light days; a red miss throws the ship off the line, so the jump is flown again and burns its extra fuel. The point of no return turns the ship back [SPEC B7; R5].
- **At the pocket:** the first visit charts it (1,200 once, with its beacon site); hazard data sells for 300 when the last is at least 360 days old; cargo sells at scarcity prices (an empty market pays twice), plus far pay of +50% while scarcity alone doesn't pay the run [SPEC B7; SPEC P; R5].
- **The explorer build:** Medium hull, drive 3.0, 8 jumps, 10 hold, 2 life-support points (2.56 J; 205 days of life support) [SPEC B7; R5].
- **Who goes:** any build that reaches, the player included. Among bots only the pathfinder plans deep runs, and only when a stranding at the pocket would be survivable [SPEC B7; R5].
- **No artificial hazards at the pockets** (layer-5 notes): deep danger comes only from the pilot's choices; a red miss is more likely to land near a charted hazard [SPEC notes on layer 5; R6].

### 5.9 Deep scans (`deepscan`, SPEC B8) {#apsis.rules.deepscan-brief}

See section 7.

### 5.10 Real time vs tick (SPEC C) {#apsis.rules.time}

| # | v0.20 assumption | v2 rule | Why |
| --- | --- | --- | --- |
| C1 | Monthly clock | Daily rates with integer remainders carried; faction decisions stay on 30-day staggered cycles | No batching the real-time game can't replay [SPEC C; README L2] |
| C2 | Same-tick actions in canonical order | Kept; the game uses the same order as a server-authoritative timeline | Determinism [SPEC C] |
| C3 | A trip is one decision | A flight plan of legs, each resolved on arrival | The player can re-plan or abort at any arrival [SPEC C] |
| C4 | Encounters resolve instantly | An event with a response (comply or run) | The game gives the player a window [SPEC C] |
| C5 | Rendezvous as a wait counter | A scheduled meeting with an NPC craft | Playable in real time [SPEC C] |
| C6 | Instant refuel; beacon routes top up | Refuelling is a dock action with a log | Fuel is a plan, not a formality [SPEC C] |
| C7 | No-origin arrival judged from the whole trip | Judged from the last logged position | Per-leg law [SPEC C] |
| C8 | Board as a daily snapshot | Jobs posted and expiring as timed events | Live board in the game [SPEC C] |
| C9 | Universe time per trip | Per leg, by length | Matches real-time flight [SPEC C] |

### 5.11 Measurement rules (SPEC A14–A20) {#apsis.rules.measurement}

- **Idle twin:** every career runs beside a world without the player; consequences are the difference [SPEC A14].
- **Exact ledgers:** supply, raw goods and player money are conserved and checked every run [SPEC A15].
- **Input channel with replay and checkpoint:** a save is seed + action log [SPEC A16].
- **Running costs:** upkeep, sub-light fuel (2 per jump leg), drive wear and repairs [SPEC A18; SPEC P; README L3].
- **Recovery measure:** worth counts upgrades at kept value; recovery is measured against a docked-and-free reference [SPEC A20].

---

## 6. The jump design: green, yellow and red bands {#apsis.jumps.bands}

**The idea in one line:** every jump has a landing forecast the pilot can see, and danger appears only when the pilot pushes [SPEC notes on layer 5; R6].

### 6.1 The two-part jump {#apsis.jumps.two-part}
aliases: jump-lock, lock, drifting lock

1. **Plot.** The pilot picks a target. The forecast shows a green band and, if the pilot is pushing, yellow and red bands around it [SPEC B1; R6].
2. **Lock.** An optional skill check (the later "drifting lock" mini-game) can shift the odds within the plotting band. Bots use their plotting skill instead [SPEC B1; R6].

Then one uniform draw against the bands decides where the ship comes out [SPEC B1].

### 6.2 Green: where a clean jump lands {#apsis.jumps.green}

- **A beacon at proper distance** (lit, within the drive's effective rated range, drive cool) has strain 0. Green is the beacon point, and **the landing is always clean, however worn the drive is** [SPEC B1; R6].
- **A blind jump** has a green band of 0.15 × the leg length at the best plotting, up to twice that at plotting 0, capped at 0.4 J. While strain is 0 the ship pops out somewhere in it, clean: no sub-light days, no damage [SPEC B1; SPEC P; R6].
- **Why:** the jump model is meant to match the future UI and make a careful pilot safe. Calm trips now strand 0 times from a jump: 0 strandings on about 2.5 million calm trips at layer 6, and 0 jump strandings at layer 8 [SPEC notes on layer 5; R6; R8].

### 6.3 Strain: what the pilot pushes {#apsis.jumps.strain}

Strain is counted per mille, from three push kinds, multiplied by drive wear [SPEC B1; R6]:

| Push kind | Strain | Source |
| --- | --- | --- |
| Past rated range | Rises to 1,000 at the 1.5× limit (200% per 1.0 over) | [SPEC B1; SPEC P; R6] |
| Double jump (skipping the cooldown) | 600 | [SPEC B1; SPEC P; R6] |
| Blind past the green limit (0.4 J) | The excess over the limit as a share of it | [SPEC B1; R6] |

- **Cooldown:** a chained leg (no dock since the last jump) normally waits out the drive's cooldown, 50% of the leg's time. A double jump skips the wait and flies hot. A dock always cools the drive [SPEC B1; R6].
- **Policy:** the pilot's policy sets the strain it accepts for a double jump; 0 always waits [SPEC B1; R6].

### 6.4 Yellow and red: what a miss costs {#apsis.jumps.yellow-red}

- **Miss odds** = strain × 250‰ per 1.0, capped at 700‰ [SPEC B1; SPEC P; R6].
- **Red share of misses** = (strain − 300) × 600‰ per 1.0, capped at 800‰ [SPEC B1; SPEC P; R6].
- **Yellow** grows with leg length and strain; **red** is a multiple of yellow, at least a set share of the leg off target [SPEC B1].
- A **yellow** miss costs sub-light days and damage. A **red** miss also burns an extra jump of fuel, and lands at the nearest charted hazard inside the red band 500‰ of the time [SPEC B1; SPEC P; R6].
- **The lock** maps green / yellow / red to 1,000 / 500 / 0 and scales the yellow and red odds by ×0.7 to ×1.3. With no lock, plotting skill is the proxy (30% = a green lock, 0 = neutral), so the 30% cap stands [SPEC B1; R6].

### 6.5 Beacons and the bands {#apsis.jumps.beacons}

| Jump | Green | Yellow / red | Source |
| --- | --- | --- | --- |
| Lit beacon, in rated range, drive cool | The beacon point; always clean | None | [SPEC B1; R6] |
| Lit beacon, pushed (past range or a double jump) | The beacon point | Form with strain | [SPEC B1; R6] |
| Blind, green band within 0.4 J | A band of 0.15 L (×2 at plotting 0) | None | [SPEC B1; SPEC P; R6] |
| Blind, green band past 0.4 J, or pushed | Capped band | Form with strain | [SPEC B1; R6] |

- A beacon jump is also tolled and logged on arrival; a blind jump is free, untolled, unlogged and takes twice as long [SPEC A3; SPEC B1].
- **Why beacons matter for safety:** they turn a jump into a guaranteed clean landing, which is what the Core and the houses sell with their lanes [SPEC A2; SPEC A3].
- **Rescue crews keep B6's price table** (a beacon leg 600, a blind leg 1,500), so rescue prices don't move with the pilot's model [SPEC B1; SPEC B6; R6].
- **With `jumpbands` off**, the older bubbles apply: a misjump chance of 20‰ up to effective range rising 400‰ per 1.0 over (220‰ at 1.5×), halved to a lit beacon and doubled blind [SPEC B1; SPEC P; README L3; README bubbles].

### 6.6 What the bands produce (wide, stock tank) {#apsis.jumps.band-results}

| Who | Strandings | Source |
| --- | --- | --- |
| Calm trips, all styles | 0 jump strandings (83 forgetful strandings are exile and dead-dock cases) | [R8] |
| Reckless, pushed trips | 0.70% (425 of 60,947) | [R8] |
| Reckless by push kind (layer 7) | over-range 0.88%, cooldown 1.45%, blind low-skill 2.29% | [R7] |
| Pathfinder, deep runs | 0 of 10,812 | [R8] |
| Pathfinder, deep runs, plotting 0 | 6.0%, 35 deaths | [R8] |
| Mix: pathfinder jobs + reckless habits | 33%; 149 of 150 die | [R8] |

- **E2's 1–8% deep stranding band is read as how often pilots fly recklessly** (layer-5 notes). It is reported, not tuned [SPEC E2; R6].

### 6.7 Push habits (bot placeholders) {#apsis.jumps.push-habits}

- The reckless flies its jobs pushed and always double jumps; the pathfinder double jumps while the hot strain stays at or below 700; every other style waits out the cooldown and pushes only to reach a floor job or leave a marooned dock [SPEC B1; R6].
- Jobs are chosen on plain routes and only flown pushed. **Why:** under A5 routing is a habit, not job choice. Letting the reckless choose jobs on pushed routes made it 4.8× the hauler and was rejected [R6].
- Pushing is a **net loss** to the reckless at layer 8: with its push habits off it earns about +540 a year (t 1.4). See section 12.5 [R8].

### 6.8 API for the UI (Engine) {#apsis.jumps.api}

- `jumpForecast` / `legForecast` return the band radii (green, yellow, red and red's inner edge, in map units around the target), the odds before and after the lock, the strain and its parts, and the push kinds [SPEC B1; R6].
- `A_LOCK` takes the lock result 0..1,000 [SPEC B1; R6].
- A UI layer can read `jumpForecast` per jump; the drifting-lock mini-game plugs into `A_LOCK` [HANDOFF §5].

---

## 7. Deep scans (`deepscan`, SPEC B8) {#apsis.deepscan.rules}

**What:** a deep scan of a dark system's bodies. It is the mapper's data product: the pathfinder sells it, priced by the risk taken to get it [SPEC notes on layer 5; SPEC B8; R6].

- **Taking one:** on arrival on a scan run (which also charts the system) or by `A_SCAN` at the system; it takes 3 days and two sub-light legs of running cost [SPEC B8; SPEC P; R6].
- **Value**, fixed when the scan is taken [SPEC B8; SPEC P; R6]:

```
150 × (1 + J from the nearest lit beacon × 100%
         + blind jumps in a row to get there (up to 4) × 50%
         + charted hazards within 1 J (up to 2) × 100%)
```

- **Selling:** any great house buys at the value, from its treasury, at a station it owns. A system's scan sells again after 1,080 days. Lit systems have nothing to deep-scan (their bodies are surveys). In a pocket, the hazard data is its deep scan [SPEC B8; R6].
- **Bot:** the pathfinder picks the dark system whose chart and scan pay best per day, pushing its drive, and sells at the first great house that can pay once its scans add up to 4 × 150 [SPEC B8; SPEC P; R6].
- **Why:** before deep scans the pathfinder's whole income was the pockets (97% pooled at layer 5) and its median was 893. Deep scans give the mapper income outside the pockets: they are 31% of its gross (855 a year) and its median is 1,636 [R5; R6; R7].
- **Weight:** `deepscan` off costs the pathfinder 47.4% (t −26.2) [e3e4_l8.txt; R8].

**Pathfinder income** (means a year; the same careers at layers 6, 7 and 8) [R6; R7; R8]:

| Source | Per year | Share |
| --- | --- | --- |
| Deep scans | 855 | 31% |
| Freight and floor jobs | 703 | 26% |
| Pocket hazard data | 539 | 20% |
| Pocket sales | 218 | 8% |
| Body surveys | 214 | 8% |
| Dark-system charts | 153 | 6% |
| Pocket charts | 60 | 2% |

---

## 8. MVP scope: about 0.5 on itch.io {#apsis.mvp.scope}

> **Partly sourced (layer 9b).** The release plan is fixed in outline: a pre-1.0, around-0.5 MVP on itch.io; WebAssembly is for the Shipyard, not a web commitment; combat at 0.10, before 1.0. There is **not** yet a 0.5 feature list. Section 8.2 is a recommendation built from what is gated today, for Atlas (or Luna under the delegation) to confirm or cut [S9b §4].

### 8.1 What the sources fix {#apsis.mvp.sources}

**From the standing plan**


- **Release plan and the purpose of WebAssembly** (recorded 2026-11-25, restated to Atlas on 2026-11-29) [S9b §4.1]:
  - The WebAssembly build is mainly for Luna's ship builder (the Shipyard), so that using and viewing it is easy. It is **not a commitment to a web release** [S9b §4.1].
  - The plan is an initial **pre-1.0 (around 0.5) MVP release on itch.io**. The itch.io account still has to be created. Steam is considered if it does well [S9b §4.1].
  - Web is not ruled out, but needs a full discussion [S9b §4.1].
  - Restated 2026-11-29: the around-0.5 itch.io MVP scope; WebAssembly is there for the Shipyard, not as a web commitment [S9b §4.1].
- **Early dev; the deliverable now is documentation, with a deadline.** Ruling (2026-11-25): Apsis is early development again. Documentation from that work needs a completion date, so Engine can set expectations for getting Apsis to a release; there is no need to rush it while Engine already has work [S9b §4.2]. The documentation dates in force are this doc's: full draft Thursday 3 December 2026, final Friday 4 December 2026, 5:00 PM America/New_York [BRIEF-9]. No release date for 0.5 exists in any source.
- **The Shipyard tool** (2026-11-20, 4:51 PM ET): the Shipyard prototype was good enough to plan a production rebuild as a stable, headless, API-first ship and station design tool that bots can use, deployed on the project cluster [S9b §4.5]. That tool is in gobha-me/apsis. It supports "WASM is for the Shipyard"; it is not, by itself, the itch.io game's feature list.
- **General release pipeline, not an Apsis engine choice** (recorded 2026-10-29) [S9b §4.4]: itch.io is the primary or early-release channel; Steam only for a really strong idea; HTML for early dev or proof of concept; release builds use Godot; development is Linux-first and Windows is not self-tested. This is **not** a decision that the Apsis 0.5 client is a Godot build: the v2 core in this tree is C++23 with a WebAssembly build for the Shipyard [S9b §4.4; HANDOFF §1].

**From the SPEC and the reports**

- **The sim core compiles to WebAssembly** (wasm32-wasi via zig) from the same C++23 source, and native = WebAssembly is gated by digest: pilot `4c3826f45df3cfe8`, world `ba8545b4eb6521a8`, layer 1 `278fe52db01554c1`, all native = wasm [HANDOFF §1; R8; digest_l8.txt].
- **Combat comes at 0.10, before 1.0:** bounty hunters arrive with combat at 0.10, and resisting a lawful patrol stays out until combat [SPEC A10; SPEC B2; Ruling (2026-11-30)]. So combat is out of a 0.5 MVP. Ruling (2026-11-30): combat at 0.10, before 1.0; prison deferred [S9b §4.3].
- **Prison is deferred** [SPEC scope].
- **Multi-ship ownership** is scheduled at 0.12 (a second ship softening a bust is not modelled in the current sim) [HANDOFF §6; Ruling (2026-11-30)].
- **The UI is out of the sim's scope;** the sim exposes the jump forecast, the lock hook and the manifest for it [SPEC A, notes on layer 5; HANDOFF §5].
- **Speed targets:** at most 34 ms per flying pilot-year in WebAssembly and 5 ms native [SPEC D]. Measured: native 2.79 / 2.90 / 6.71 ms (hauler / crisis / pathfinder) [bench_l8.txt; R8]; world-only WebAssembly 1.75 ms per sim-year with intents on [README speed]. **The pilot-year WebAssembly bench is not in the tree** (see section 15).
- **The browser Shipyard and the game share one core** (a fact of the tree, not a release-plan statement): the WebAssembly build is the same C++23 source, gated equal to native by digest, so a build's space, mass, effective range, price and life-support days in the Shipyard match what the game computes. The freeform shipyard rules it needs are built: hull + parts within the space budget, saved builds, hull swaps that keep what fits, leaving a part behind [SPEC B2; SPEC B7; R5; HANDOFF §1].

### 8.2 Recommended 0.5 scope (a recommendation, not a decided list; Atlas to confirm) {#apsis.mvp.recommended}

This list is not yet decided [S9b §4, "What is not decided"]. It is built from what is built, gated and switchable today; confirm or cut.

**In** (built, gated and switchable today):
1. Ship building in the game: freeform builds, the three saved stock builds, refit prices by part size [SPEC B2; R5]. (The browser Shipyard is a design tool on the WebAssembly core, not the itch.io client [S9b §4.1].)
2. One pilot, real-time flight over the day tick, with the jump forecast and green/yellow/red bands shown before each jump [SPEC C; SPEC B1; R6].
3. Hauling, the floor job, emergency and blockade jobs, stacked manifests [SPEC A19; SPEC B4; R7].
4. Fuel, the point-of-no-return warning, life support on fuel, priced rescue billed at the dock, debt and repossession [SPEC B6].
5. Law and logs: heat, warrants, fines, exile at docking, impound to the starter, courier and spy work, rendezvous, cover [SPEC A6–A11; SPEC B3; SPEC B4].
6. Beacons: relight, sell back, keep with a toll screen, strip [SPEC B5; README 4b; README 4c].
7. Exploration: body surveys, dark-system charts, deep scans, pockets and deep runs [SPEC B7; SPEC B8; R5; R6].
8. The world on its own: factions, intents, stances, scuttling, war [SPEC B5].

**Out of 0.5** (per the sources): combat, bounty hunters, resisting patrols [SPEC A10]; prison [SPEC scope]; multiple ships per pilot [HANDOFF §6]. **Not out of the game:** all three are scheduled before 1.0. Ruling (2026-11-30) and the roadmap: combat at 0.10, prison at 0.11 (a setback with a timed exit, never an end state; D1 uses the 0.11 debtors' prison for a second bankruptcy), multi-ship and crew at 0.12 (the player manages the crew, the bots do 99% of the crew work) [Ruling (2026-11-30); ROADMAP-0.5-1.0.md]. *Agent: Arete, 2026-12-02 ET.*

**Optional for 0.5 (open call):** the drifting-lock mini-game (the hook `A_LOCK` exists; bots use plotting as the proxy) [SPEC B1; R6].

**Gaps to close before an itch.io build** (Engine/Argus): the UI layer itself; a player warning for reckless deep flying (section 3) [R6]; and, only if a web build is chosen, a WebAssembly pilot-year bench against the 34 ms goal [SPEC D; S9b §4.1].

### 8.3 Still open (open calls) {#apsis.mvp.still-open}

- **The 0.5 feature list** itself (8.2 is a recommendation) [S9b §4].
- **The client:** platform and engine for the itch.io build. The general pipeline (Godot release builds, Linux-first) is background, not an Apsis decision [S9b §4.4].
- **Web:** not ruled out; needs a full discussion [S9b §4.1].
- **Steam:** considered if the itch.io release does well [S9b §4.1].
- **The itch.io account:** still to be created [S9b §4.1].
- **A release date** for 0.5: none in the sources; the documentation has a completion date so Engine can set expectations for release [S9b §4.2].

---

## 9. Balance results, layers 1 to 8 {#apsis.balance.results}

### 9.1 The headline (layer 8, wide, 150 seeds, stock tank) {#apsis.balance.headline}

| Style | Median net a year | Source |
| --- | --- | --- |
| builder | 2,682 | [R8] |
| reckless | 2,320 (1.56× hauler; mean 5,157) | [R8] |
| bold / payer | 2,181 / 2,154 | [R8] |
| farmer | 1,906 | [R8] |
| pathfinder | 1,636 | [R8] |
| forgetful | 1,570 | [R8] |
| hauler / crisis | 1,486 / 1,424 | [R8] |
| double agent / careful | 1,086 / 1,053 | [R8] |

**What it means in plain words:**
- Every style supports itself. The builder earns most at the median; the reckless earns 1.56× the hauler at the median and 3.2× at the mean, with the widest spread (6.35 against the builder's 2.58) [R8].
- The reckless pays for its pay: about 1,250 a year in setbacks and repairs against the hauler's 222; jump cost 649 a year against law cost 600; 83 of 150 careers impounded; 4 deaths (the hauler has 6) [R8].
- Careful is never impounded (0.0% of careers against reckless's 55.3%) [R8].
- Station spacing moves smuggling pay most: reckless earns 4.99× the hauler on compact maps (house stations 2.5 J apart or less, 29 worlds), 1.82× at 2.5–3 J (70 worlds), 1.18× past 3 J (51 worlds) [smuggler_maps.txt; R8].

### 9.2 How the medians moved, layer by layer {#apsis.balance.medians}

Wide (150 seeds) unless marked curated (7 maps × 3 starts). Blank = style not yet built, or not reported in that layer's source [HANDOFF §1; R4f].

| Layer (source) | Sample | hauler | crisis | pathfinder | careful | bold | reckless | builder | farmer |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 3 [README L3] | curated, tank 6 | 1,351 | 1,370 | 338 | | | | | |
| 4a [README L4a] | curated | 1,319 | 1,484 | 332 | 770 | 868 | 2,016 | | |
| 4b [README 4b] | wide | 1,210 | 1,250 | 328 | 1,008 | 1,098 | 3,321 | 1,342 | 1,371 |
| 4c [README 4c] | wide | 1,234 | 1,242 | 329 | 1,074 | 1,266 | 3,324 | 2,598 | 1,646 |
| 4e (4d notes) [HANDOFF §4; README 4d] | wide | 1,280 | 1,298 | 328 | 973 | 1,346 | 2,300 | 3,072 | 1,794 |
| 4f [R4f; R5] | wide | 1,280 | | 328 | 1,108 | 1,794 | 2,292 | 3,072 | |
| 5 [R5; R6] | wide | 1,280 | 1,298 | 893 | 1,108 | 1,794 | 2,292 | 3,072 | 1,794 |
| 6 [R6] | wide | 1,520 | 1,432 | 1,636 | 1,015 | 2,210 | 2,406 | 2,825 | 1,904 |
| 7 [R7] | wide | 1,486 | 1,424 | 1,636 | 1,053 | 2,181 | 2,236 | 2,682 | 1,906 |
| 8 [R8] | wide | 1,486 | 1,424 | 1,636 | 1,053 | 2,181 | 2,320 | 2,682 | 1,906 |

**Why the big moves happened:**
- **4c, builder 1,342 → 2,598:** beacon economics made beacons the builder's trade (with `beaconecon` off it earns 75% less) [README 4b; README 4c].
- **4d, reckless 3,324 → 2,300:** smugglers were brought down by enforcement (scans 100‰, cargo-value fines, fine cap 3,000, impound), with pay unchanged [README 4d; HANDOFF §4].
- **4f, careful 973 → 1,108, bold and payer about +33%:** offences lapse after 5 years and careful backs off; a lapsed record reopens houses to bold and payer too (accepted) [R4f; R5].
- **5, pathfinder 328 → 893:** pockets and deep runs; about 90% of its net from the pockets [R5].
- **6, pathfinder 893 → 1,636:** deep scans; also jump bands and pushing habits (reckless 2,292 → 2,406) [R6].
- **7:** stacking in full is pay-neutral; every paired t is within ±1.8 (the medians moved by path noise) [R7].
- **8:** only the reckless moved (+25 a year, t 0.3), from the rescue surcharge and path noise [R8].

### 9.3 The smuggler gate over time {#apsis.balance.smuggler-gate}

Target: reckless median 1.5–2× the hauler, below the builder, with the widest spread [SPEC B5; README 4d].

| Layer | Reckless ÷ hauler | Source |
| --- | --- | --- |
| 4e | 1.80× | [README 4d; HANDOFF §4] |
| 4f / 5 | 1.79× | [R4f; R5] |
| 6 | 1.58× | [R6] |
| 7 | 1.51× | [R7] |
| 8 | 1.56× | [R8] |

The margin is thin: the move from 1.51× to 1.56× is path noise (paired +25, t 0.3) on a noisy median (spread 6.35) [R8].

### 9.4 Key findings by layer {#apsis.balance.findings}

- **Layer 1, the core:** hash RNG, integer maths, ledgers, checkpoints, input channel, intents and clearing; native = WebAssembly (layer-1 digest `278fe52db01554c1`, unchanged through layer 8) [README L2; R6; R8].
- **Layer 2, the world:** v0.20's world ported, matched at every month end on 7 seeds × 300 years with `intents` off; general war 67 against 73 on 1,000 seeds (ratio 0.92); world sim runs 1.52 ms per sim-year native against v0.20's 6.18 [README L2; README speed].
- **Layer 3, one pilot:** the stock ship changed so the opening works (95% of homes can do a dark out-and-back); tank 6 chosen; v2 about 5× faster than v0.20 per pilot-year (2.66 against 13.35 ms for the hauler) [README L3; README speed].
- **Bubbles step and 4a, law and end states:** 44.8% of smuggling departures logged (2,815 of 6,283), inside 25–50%; recovery days for the reckless 20 / 205 / 30 (minor / serious / grave) against v0.20's 242 / 260 / 286; deaths 0.3–2.3% per style on 300 random seeds [README L4a].
- **4b:** builder and farmer, stances, frontier ambiguity in band for all 11 styles; farming is no exploit once a stripped beacon's buyback is flat (the 3× version made the farmer the top earner, 2,410 against the hauler's 1,648) [README 4b].
- **4c:** houses' lit beacons pay (99.9% of 1,554 sampled valued, mean net +281 a month); general war 6.1% [README 4c].
- **4d / 4e:** the smuggler gate moved to the wide sample; impound and repossession made one rule; scuttling weighed; spacing found to predict reckless's edge (rank correlation −0.43) [README 4d].
- **4f:** offences lapse; careful impounded 0 of 150 (was 67) [R4f].
- **5:** pockets; 150 of 150 pathfinders reach one; deep strandings 0.09% of deep runs (below the 1–8% band; not tuned) [R5].
- **6:** jump bands; calm styles never strand from a jump; deep scans; stacked jobs v1; cover passes (50% less heat) [R6].
- **7:** the reckless bot flies at plotting 0 (the worst tier); the style-by-skill-tier map; plotting matters materially only for the pathfinder (−796 a year at skill 0, t −24.1); stacking in full is pay-neutral; the floor-job probe fails the smuggler gate (1.19×) [R7].
- **8:** E4 complete; the range cliff found (section 12.2); the packer speed fix (exact, 20–29% faster than layer 7); the payout balance (`pushcost`) [R8].

### 9.5 The style-by-skill-tier map (layer 8) {#apsis.balance.skill-map}

Plotting skill varied alone (0 / 15 / 30, cap 30), every habit kept [R7; R8].

| Reckless | Stock = low 0 | Mid 15 | High 30 |
| --- | --- | --- | --- |
| Median (× hauler) | 2,320 (1.56×) | 2,724 (1.83×) | 2,606 (1.83×) |
| Mean | 5,157 | 5,277 | 5,723 |
| Jump cost / law cost a year | 649 / 600 | 608 / 675 | 512 / 650 |
| Pushed-trip strandings | 0.70% | 0.51% | 0.40% |
| Paired vs stock | = | +120 (t 0.4) | +566 (t 1.9) |

(Rows from [skillmap_l8.txt; R8].)

- **The pathfinder at plotting 0** loses 796 a year (t −24.1) and 35 die; every other style's pay moves by less than t 2 across tiers [R7; R8].
- **Mixes** show the reckless's edge comes from its habits, not its job list: careful jobs with reckless habits earn 2,478; reckless jobs with careful habits earn 1,025 [R8].

### 9.6 The E-tests at layer 8 {#apsis.balance.e-tests}

| Test | Threshold | Layer 8 | Source |
| --- | --- | --- | --- |
| E2 styles in the span | 11 of 11 (report-only) | 11 of 11 curated (careful 20/21) | [R8] |
| E2 stranding | every stranding rescued unless life support runs out; deep band read as recklessness | calm 0 jump strandings; reckless pushed 0.70%; pathfinder deep 0 of 10,812 | [R8] |
| E2 general war | within v0.20 | 5.6% vs 7.3% | [R8] |
| E3 stealth earns | best build has a compartment, +10% | law styles fit a compartment first (not re-measured as a row) | [R8] |
| E3 shields and weapons | fitted somewhere, or reported as earning nothing | earning nothing (no bot fits them) | [R7; R8] |
| E3 stacked jobs used | 25% of laden trips | 0.6–3.6%: miss; read as "can stack" | [R8; Luna 2026-11-30] |
| E3 stack-off lowers 6 styles | 6 styles | 3 past t 2: miss | [e3e4_l8.txt; R8] |
| E3 cover | 30% less heat | 50% less (11.6 vs 23.2) | [R8] |
| E3 logs | 25–50% logged; interest off moves smugglers 5%+ | 39.8–47.2% (double agent 66.2%: miss); interest off −21.9% to −61.9% | [e3e4_l8.txt; R8] |
| E3 rendezvous pay | at least the direct rate | 140.8–190.3 vs 105.5–137.3 a day | [e3e4_l8.txt; R8] |
| E3 explorers reach pockets | 15 of 21 (same share, wide); 15% of net | 150 of 150 | [R8] |
| E4 ablations | every branch built | all built, all in the batch | [R8] |

> **Missing row:** E3 "stealth earns" and "builds differ" have no layer-8 measurement in a report. See section 15.

---

## 10. Gates and tests (for Argus) {#apsis.gates.tests}

Archive evidence from layer 8 [R8]: the E3 misses and pathfinder native-speed miss are recorded below, along with other reported results. These are not gate results for the checked-in layer-4a tree; the layer-8 import is pending #102. Keep every gate, zip and digest as it stands [BRIEF-9].

| Gate | Must hold | Layer 8 | Source |
| --- | --- | --- | --- |
| Smuggler gate (wide) | reckless 1.5–2× hauler, below builder, spread ≥ 1.5× widest legal | 1.56×; below 2,682; 6.35 vs 2.58 | [R8] |
| Careful impound gate (final) | careful ≤ 1/3 of reckless | 0.0% vs 55.3% | [R8] |
| Deep-run gate (E3, wide) | pathfinder reaches a pocket | 150 / 150 | [R8] |
| Rule direction | no rule moves a style the wrong way | PASS (25 rules judged or reported) | [R8] |
| `pilot_gates layer8` | all fixtures | 11 / 11 | [R8] |
| layer7 / layer6 / pockets / law / endstates / bubbles / beacons | all fixtures | 8/8, 18/18, 15/15, 13/13, 21/21, 7/7, 19/19 | [R8] |
| Switches | every rule off keeps ledgers exact | 28 rules, 18/18 each | [R8] |
| Replay suite | replay = live, resume, round trip, input order | 6 / 6 | [R8] |
| Native = WebAssembly | same pilot digest | `4c3826f45df3cfe8` both | [R8; digest_l8.txt] |
| Layer 1 / layer 2 | digests, port 7/7, teeth 20/20 | `278fe52db01554c1`; `ba8545b4eb6521a8` | [R8] |
| General war, 1,000 seeds | near v0.20 | 5.6% (v0.20 7.3%) | [R8] |
| Speed, native | ≤ 5 ms per pilot-year | 2.79 / 2.90 / 6.71 (pathfinder over) | [R8] |

**Archived layer-8 commands** [HANDOFF §2], preserved as evidence and not instructions to run against this checkout. The checked-in CMake entry point is `sim/`; its current `pilot_gates` does not recognize `layer8` and can fall through to the generic replay checks. After #102, verify the imported runner recognizes each mode before interpreting its output as that gate. In the archive's simulation directory:
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j2
./gates.sh
./gates_l2.sh
./build/pilot_gates
./build/pilot_gates law
./build/pilot_gates endstates
./build/pilot_gates bubbles
./build/pilot_gates beacons
./build/pilot_gates pockets
./build/pilot_gates layer6
./build/pilot_gates layer7
./build/pilot_gates layer8
./build/pilot_gates switches
./build/pilot_gates digest
node tools/run_wasm.mjs build/pilot_gates.wasm digest
python3 tools/smugglers.py pilot_wide.json
python3 tools/impound_gate.py pilot_wide.json
python3 tools/deep.py pilot_wide.json pilot_l3.json
python3 tools/consistency.py
```

**Test rules for anything new** [HANDOFF §7]:
- a new `RULE` goes into the switches list in `pilot_gates.cpp`, the batch, and `consistency.py`'s intended directions;
- a new state field goes into `serialize.cpp`, or the checkpoint gates fail;
- a new `PARAM` shifts every checkpoint offset, so the pilot digest changes even when no career does (layer 8: `4c329165a3898253` → `4c3826f45df3cfe8` with every rules-on career identical) [HANDOFF §5; R8].

**Known misses Argus should expect, not "fix":** E3 stacked use (0.6–3.6%), E3 stack-off on 6 styles (3 past t 2), the double agent's log share (66.2%), E2 deep band below 1% for skilled pilots (read as recklessness), pathfinder speed over 5 ms [R8].

---

## 11. Architecture and implementation notes (for Engine) {#apsis.impl.notes}

**Shape** [SPEC D; HANDOFF §3]
- A C++23 library, a thin native runner for experiments, and a WebAssembly build for the browser. Same source and seed give the same hash on both.
- One tick = one day: parallel decide from one snapshot, serial clear and apply in one sorted order.
- Modules own their state: core, world, economy, factions, law, ships, jobs, pilots, measure, explorer.

**Determinism** [SPEC D]
- State is integers only (64-bit and per-mille fixed point); floats only in the UI [SPEC D; HANDOFF §1].
- The RNG is counter-based: a hash of seed, stream, day, entity and purpose, so a draw never depends on earlier draws.
- No hash-map iteration and no unstable sorts on any state path; caches live outside state.

**Code map** [HANDOFF §3]

| Path | What |
| --- | --- |
| `src/core/` | RNG, fixed point, ledgers, checkpoints, input channel, clearing, thread pool; `params.def` (pilot rules and placeholders) |
| `src/world/` | map, economy, factions, intents, the tick (`sim.cpp`); `mapdark.cpp` (dark edge, beacons, scuttle); `wparams.def`; `serialize.cpp` (every field) |
| `src/pilot/pilot.cpp` | ship, jumps, fuel, jobs, refits, debt, `toStarter`, beacons, pockets and deep runs, actions |
| `src/pilot/law.cpp` | law, logs, warrants, exile, impound, scans, courier and spy jobs, meets |
| `src/pilot/bots.cpp` | the 11 styles (`decideBot`), `lawStyle()`, `warnedBy()`, `refitOrder`, `deepMoves` |
| `tools/` | gate suites (`pilot_gates.cpp`), career runs (`pilot_exp.cpp`), aggregators and gates (Python) |

**Hooks ready for the game** [HANDOFF §5; SPEC B1; SPEC B4]
- `jumpForecast` / `legForecast` and `A_LOCK` (section 6.8).
- The manifest (`mf`) and lots (`lots`) for a cargo screen; loading is `TAKE f[0] = −1` [R7].
- `beaconCurve` and the kept-beacon estimates for the toll screen [README 4d].
- `Routes::jumps` is the fuel a route needs; `Routes::hops` is its leg count (equal with `jumps` on) [R8].

**Pitfalls** [HANDOFF §5; HANDOFF §7]
- Never put a `//` comment mid-line before more code; it has swallowed code several times.
- `routesC` returns a reference into a cache; don't hold a route across bot decisions.
- `APSIS_ONLY` in `pilot_exp` overwrites `pilot_l3.json`.
- The machine reports 20 threads but allows 2: run heavy jobs under `taskset -c 0,1`; build with `-j2` [HANDOFF §5].
- `pkill -f` / `pgrep -f` patterns can match your own shell; wait on a pid or a file instead.

---

## 12. Open questions {#apsis.questions.open}

Each item has the data, a clear recommendation, and the same status line: **not tuned in this layer** (the sim is frozen) [BRIEF-9, notes on layer 8, items 2–3]. The recommendations are Luna's, recorded as recommendations, not as settled rulings, except 12.1, which Luna has decided [BRIEF-9; Luna 2026-11-30].

### 12.1 E3 "stacked jobs used" — decided: read as "can stack" (option b) {#apsis.questions.e3-stack}

- **Decision:** Luna chose option (b) on 2026-11-30: E3 is read as "can stack". The 25% use row stays listed here as a miss, with no tuning [Luna 2026-11-30].
- **Data:**
  - Stacked trips are 0.6% (legal styles) to 3.6% (reckless) of laden trips, against E3's 25% [R8; e3e4_l8.txt].
  - The manifest works: `pilot_gates layer7` 8/8 [R8].
  - Use is low because the board posts little legal freight (emergency jobs only at distressed stations, blockade jobs rare) and the floor job flies alone (`packFloor` 0) [R7; R8].
  - The layer-7 floor probe (`packFloor` 1) stacked 45–66% of laden trips but lifted the hauler 85% and failed the smuggler gate at 1.19× [R7; R8].
  - With the reckless at 1.56×, the hauler can gain only about 4% before the smuggler gate fails [R8].
  - The stack-off row ("lowers at least 6 styles") also misses: all six law styles fall, three past t 2 (bold −16.2%, reckless −29.9%, payer −15.4%) [e3e4_l8.txt; R8].
- **The options were:** (a) post legal freight and accept a payout change, retuning the smuggler gate; (b) read E3 as "can stack"; (c) drop the 25% row [R8].
- **Recommendation (Luna's, now taken):** (b). Do not meet the 25% row by posting freight or stacking the floor job in this layer [BRIEF-9; Luna 2026-11-30].
- **Follow-up for the spec:** SPEC E3's row should be re-worded to "can stack" with the 25% figure kept as a reported measure. This doc records it; SPEC.md carries a rev-47 note to the same effect (section 15) [Luna 2026-11-30; SPEC header].
- **Not tuned in this layer.**

> **Agent: Arete** · 2026-12-02 ET · fun-pass. Status: consistent with Ruling (2026-11-30): stacking is about cargo space and the jobs taken, not tonnage. One flag for 0.7: `packFloor` 0 protects a bot balance gate and is not a technical limit; test lowering the floor job's pay with stacking allowed rather than banning it. Fun-pass issue 4.

### 12.2 The law styles' range cliff {#apsis.questions.range-cliff}

- **Data:**
  - E4: with `jumps` off the law styles' pay rises +611% to +1,366% of their median; with `hulls` off +796% to +1,645% (t 12.9–38.2 across both). REPORT-8 summarises this as "6–16×" [e3e4_l8.txt; R8].
  - The cause is range, not a bug: with the rules on and every ship's range raised about 60% (`massRef` 160), careful earns 12× and reckless 15× the hauler [R8].
  - Not pace: `jumps` off with v2-like hop days still gives 12–15× [R8].
  - The law styles' refit order (compartment, hold, Heavy hull, more hold, a 2.0 drive, more hold) leaves a ship of about 152 mass and about 1.0 J of reach, which shuts most courier destinations off [R8; NOTES L8].
- **What it means, plainly:** a player who builds a light, long-range smuggler will likely earn far more than the bots do. The smuggler gate and the law styles' place in the pay order rest on the bots' poor build choice [R8; BRIEF-9].
- **Recommendation:** leave the law styles' bot build order as it is for this doc. Changing it is a payout call. Argus and Engine should treat the bots' smuggling pay as a floor for what a player can earn, not a ceiling [BRIEF-9].
- **Not tuned in this layer.**

> **Agent: Arete** · 2026-12-02 ET · fun-pass, updated with D5. Status: **Ruling (2026-11-30): the range cliff is fine.** Not reopened. What this section also shows is that the balance gates are bot gates, and a player-grade build is outside what they measure. **D5:** player-grade archetypes are a report only, after S_COUNT, against the 9 styles on main; no tuning from them. If a counterweight is ever needed later, use enforcement, not pay. Source: Elias, Garfield & Gutschera (dominant strategy); Burgun. Fun-pass issue 1. See section 1.2.

### 12.3 Judgement and jump-lock tiers (layer-7 decision #3) {#apsis.questions.jump-lock-tiers}
aliases: jump-lock tiers, judgement tiers

- **Data:** the skill-tier map varies plotting only; judgement (risk limit, running, backing off) and routing are habits kept fixed. Mixes are the nearest thing to a judgement axis (careful jobs with reckless habits 2,478; reckless jobs with careful habits 1,025) [R7; R8].
- **Recommendation:** leave them for a later map; they do not block this doc. If built later: a judgement tier at risk limit 50 / 300 / 1,000 with other habits kept, and a lock tier at q 0 / 500 / 1,000 [BRIEF-9; R7; R8].
- **Not built, not tuned in this layer.**

### 12.4 `strandPushPct` 100 (rule `pushcost`) {#apsis.questions.strand-push}
aliases: strandPushPct, pushcost

- **Data:** it doubles the rescue bill for a stranding on a strained ordinary trip and skips deep runs. Reckless rescue rose from 64 to 121 a year; jump cost (rescue + repairs) is 649 a year against law cost 600; the median is 2,320 (1.56× the hauler); every other style is unchanged (one forgetful career moves 0.2 a year). At 200 and 300 the reckless's paired change against layer 7 was −73 and −170 a year (t −0.9, −1.1) [R8].
- **Recommendation:** keep 100 as the default [BRIEF-9].
- **Not tuned in this layer.**

> **Agent: Arete** · 2026-12-02 ET · fun-pass. Status: **Ruling (2026-11-30): `strandPushPct` stays at 100.**

### 12.5 Reckless push habits {#apsis.questions.reckless}

- **Data:** pushing is a net loss to the reckless. With its push habits off (`probe_nopush`: `reckPush` 0, `reckDblPm` 0) it earns about +540 a year (t 1.4); its median would rise from 2,320 to 2,904 and repairs fall from 528 to 225 a year [R8].
- **Recommendation:** leave the layer-6 habits in place for now, as part of what "reckless" means; they are listed here if they need to be revisited [BRIEF-9].
- **Not tuned in this layer.**

> **Agent: Arete** · 2026-12-02 ET · fun-pass. Status: **Ruling (2026-11-30): reckless stays a money-loser.** Not reopened. For the player, pushing still needs at least one situation where it is the right call (deadline jobs, escaping a scan, deep legs); Argus to confirm one pays. Source: Elias, Garfield & Gutschera (strictly dominated option). Fun-pass issue 3.

### 12.6 Bot build orders and payouts (general) {#apsis.questions.bot-builds}

- **Data:**
  - Law styles: compartment, hold, Heavy, hold ×4, drive 2.0, hold ×3 (about 1.0 J; see 12.2) [NOTES L8; R8].
  - Hauler and crisis: hold, hold, Heavy hull, hold ×4, drive 2.0, hold ×3; refit only when debt-free with 1,500 left over and at least 0.9 J kept [README L3].
  - Pathfinder: the explorer (Medium, drive 3.0, 8 jumps, 10 hold, 2 life-support points) [R5].
  - Two payout levers were built, measured and rejected at layer 8: wear per push (double-counts repairs, chaotic; at 30 the smuggler gate fails at 1.48×) and hazard pay (a flat raise for every law style: careful +589, t 2.7) [R8].
- **Recommendation:** no build-order or payout change in this doc. Any change is a payout call and needs the full batch and every gate rerun [BRIEF-9; HANDOFF §5].
- **Not tuned in this layer.**

> **Agent: Arete** · 2026-12-02 ET · fun-pass. Status: **Ruling (2026-11-30): bots get dialable traits** (0.8). That, not a retune, is the answer to the weak law-style builds in 12.2. Fun-pass issue 1.

### 12.7 The smuggler gate's thin margin {#apsis.questions.smuggler-margin}

- **Data:** 1.56× against a 1.50× floor; the move from layer 7's 1.51× is noise (paired +25, t 0.3); spread 6.35 [R8].
- **Recommendation:** keep the gate as it is; watch the margin in any future payout change (12.1, 12.2 and 12.6 all press on it).
- **Not tuned in this layer.**

### 12.8 Tow insurance on the pathfinder {#apsis.questions.tow-insurance}

- **Data:** the pathfinder pays 358 a year for no claims, 22% of its median; insurance off: +22.0% (t 76.3) [R7; e3e4_l8.txt; R8].
- **Recommendation:** keep the habit (Ruling: pathfinder tow insurance stays, unless a later redesign removes it) [SPEC notes on layer 5; R6; Ruling (2026-11-30)].
- **Not tuned in this layer.**

> **Agent: Arete** · 2026-12-02 ET · fun-pass. Status: **Ruling (2026-11-30): pathfinder tow insurance stays.** Present it to the player as a hedge, with the premium and the expected claim shown. Fun-pass issue 3.

### 12.9 The double agent's log share {#apsis.questions.double-agent}

- **Data:** 66.2% of its smuggling departures logged (325 of 491) against E3's 25–50% [e3e4_l8.txt; R8].
- **Recommendation:** report, don't tune; the sample is small and the style rarely smuggles.
- **Not tuned in this layer.**

> **Agent: Arete** · 2026-12-02 ET · fun-pass. Status: **Ruling (2026-11-30): the double-agent share is reported, not tuned.**

### 12.10 Shields and weapons earn nothing {#apsis.questions.shields-weapons}

- **Data:** no bot fits either; `shields` and `weapons` off change no wide career [R7; e3e4_l8.txt; R8].
- **Recommendation:** accept E3's "reported plainly as earning nothing" until combat (at 0.10, before 1.0) [SPEC E3; SPEC A10].
- **Not tuned in this layer.**

> **Agent: Arete** · 2026-12-02 ET · fun-pass. Status: weapons do nothing until combat at 0.10 (before 1.0; Ruling (2026-11-30)), so hide them in the 0.5 builder or label them "no effect until 0.10". Shields keep a real effect. See the note in 5.2. Fun-pass issue 3.

### 12.11 Smaller items carried {#apsis.questions.small-items}

- **Multi-ship bots:** a second ship softening a bust is not modelled; scheduled at 0.12 [HANDOFF §6; Ruling (2026-11-30)].
- **Reckless deep flying needs a player warning:** pathfinder jobs with reckless habits strand on 33% of deep runs, 149 of 150 die [R6; R8]. Recommendation: a UI warning, no rule change.
- **Pathfinder speed** is 6.71 ms per pilot-year native, over the 5 ms goal (it was over before the packer) [R8; SPEC D].
- **Spacing bands** widened since layer 6 (4.99× / 1.82× / 1.18× at layer 8); reckless gaining on spread maps is accepted, and spacing is used as a region-design lever [R8; R4f; R5].

> **Agent: Arete** · 2026-12-02 ET · fun-pass, updated with D2. Status: (1) **Multi-ship and crew are in** (Ruling (2026-11-30); 0.12), so "a gap for later" now reads as "scheduled at 0.12". The "crew route >400‰ is death" line moves with crew: planned for 0.12, not a 0.5 rule (D2). (2) The reckless-deep-flying warning is a **0.5 requirement**: the pre-commit readout uses the D2 death list and analytic odds (see the note in 3.3 and section 1.2). Fun-pass issue 2, resolved by D2.

---

## 13. The 17 layer-7 decisions and their defaults {#apsis.decisions.layer-7}

Defaults from REPORT-8's table. All remain vetoable; none is unwound here [R8; BRIEF-9].

| # | Decision | Default | Status |
| --- | --- | --- | --- |
| 1 | Skill tiers are plotting 0 / 15 / 30 plus the stock row, habits kept | Kept | Settled |
| 2 | The map runs on both engines | Adjusted: layer 8 maps only its own engine; `skillmap_l6.txt` and `skillmap_l7.txt` stay as baselines | Settled |
| 3 | Other skill-like gradients not mapped (judgement and jump-lock tiers proposed) | Not built; proposed tiers in 12.3 | Listed (recommend: later map) |
| 4 | The reckless question answered from the code (plotting 0, risk-blind habits, perfect information) | Accepted | Settled |
| 5 | Manifest: lead job plus further jobs; at most one courier or spy job, which leads; a rendezvous flies alone | Kept | Settled |
| 6 | Lots are bound for a stop (or any dock); what is left is the pilot's own | Kept | Settled |
| 7 | Loading is `TAKE f[0] = −1` (no action kind renumbered) | Kept | Settled |
| 8 | Plans are the pilot's; the engine flies stop by stop; bots re-weigh at each stop | Kept | Settled |
| 9 | The floor job flies alone (`packFloor` 0) | Off by default | Already settled |
| 10 | Own cargo counts as one haul per stop when counting stacked trips | Kept | Settled |
| 11 | A pack is taken only when stacked and better per day | Kept | Settled |
| 12 | Legal posted jobs are open to every style's packer | Kept | Settled |
| 13 | Cover counts when the leg to the package's stop carries legal cargo or a legal job bound there | Kept | Settled |
| 14 | The rule-direction gate judges `stack` and `cover` on the law styles only | Kept | Settled |
| 15 | E4 rows added (`shields`, `weapons`, `intents` off) | Adjusted: `jumps` and `hulls` off now built too | Settled |
| 16 | The crash fix keeps evicted routes alive until the next decision | Accepted | Settled |
| 17 | Packaging and machine (zip contents, `cons/` out, 2 threads, scratch) | Kept | Settled |
| — | The E3 question | Read as "can stack" (option b) | Decided by Luna 2026-11-30 (12.1) |

Count: REPORT-8's summary (and the brief) say 14 settled, but its table marks 15 rows settled (#1, 2, 4–8 and 10–17), plus #9 already settled and #3 listed; the E3 question is a separate item, now decided. The rows above follow the table; the 14 looks like a counting slip in REPORT-8 [R8; BRIEF-9; Luna 2026-11-30].

---

## 14. The layer-8 decisions (defaults, still vetoable) {#apsis.decisions.layer-8}

From REPORT-8, "Decisions taken" [R8]:

1. **`jumps` off is the whole v0.20 hop model:** a fixed 22-map-unit reach with +30% on a bigger drive; v0.20 hop days; no push and no cooldown; only blind hops spend fuel. v2's jump bands still decide where a blind hop lands; `jumpbands` is a separate rule [R8].
2. **`hulls` off is v0.20's slots rule:** three of four upgrades, each once, 2,500 / 5,000 / 7,500; mass ignored; the compartment stands in for v0.20's stealth; nothing resold; the pathfinder's order there is drive, tank, hold [R8].
3. **`Routes` split:** `jumps` is the fuel a route needs, `hops` its legs; fuel checks read `jumps`, distance searches read `hops`; equal with `jumps` on [R8].
4. **The speed fix** skips the pack search when nothing can stack and builds a legal-only board, instead of a per-day board cache (exact by construction) [R8].
5. **The map counts repairs as jump risk** [R8].
6. **The balance lever is the rescue surcharge** (`pushcost`, `strandPushPct` 100), on ordinary trips only, for all three push kinds; wear per push and hazard pay rejected and removed; law costs unchanged [R8].
7. **Pushed time savings are not priced further,** because pushing is already a net loss to the reckless [R8].
8. **The range cliff is reported, not tuned** [R8].
9. **E3 freight is not built;** the question was listed (now decided, 12.1) [R8; Luna 2026-11-30].
10. **Batch:** 31 runs, adding `probe_nopush`, `off_jumps`, `off_hulls`, `off_pushcost` [R8].
11. **The judgement and jump-lock tiers were not built** [R8].
12. **Packaging and machine:** the zip carries the layer-8 outputs; `cons/` stays out; `taskset -c 0,1`, `-j2`; scratch under the layer's scratch folder, deleted at the end [R8].

---

## 15. Gaps, missing sources and thin sections {#apsis.gaps.sources}

Reported honestly, as the briefs ask [BRIEF-9; BRIEF-9b].

- **Lore (section 2): partly sourced since layer 9b.** The stance is recorded (roguelike, lore-heavy, not campaign-driven; story before gameplay, graphics last), with date [S9b §1]. **Still missing:** no named houses, corporations, places or Core title; no history or story text; no lore document in the tree or in gobha-me/apsis. Lore content is Dreamer's (section 1.1). The SPEC setting stays the only canon until that document exists [S9b §1; S9b §3].
- **Factions and corps:** they are to be covered (recorded 2026-11-25), and section 4 covers them as rules; **no names or corp identities exist** in any source. Section 4 itself was not changed in layer 9b [S9b §3].
- **Look and feel (section 3): partly sourced since layer 9b.** The view is a 2D flat or top-down map that need not give up rendering; art direction is not set from above; the jump UI is already designed; Atlas's working default puts art direction with Engine and Tween, Argus on taste [S9b §2]. Notes on what the target player values are recorded and labelled as general, not an Apsis decision [S9b §2.3]. **Still missing:** no Apsis art guide, no audio, typography or UI-style direction, and no decision on what the look is [S9b §2].
- **MVP scope (section 8): partly sourced since layer 9b.** The release plan is recorded: pre-1.0 (around 0.5) on itch.io, WebAssembly for the Shipyard and not a web commitment, web needing a full discussion, Steam if it does well, combat at 0.10, before 1.0 [S9b §4; Ruling (2026-11-30)]. **Still missing:** no written 0.5 feature list (8.2 stays a recommendation), no decision on the client's platform or engine, and no release date [S9b §4].
- **Source quality for the new text.** The private source behind some of `SOURCES-9b.md` was not readable when it was compiled. The lore stance and the MVP plan come from Luna's workstream memory (learned 2026-11-25) and her restatement to Atlas (2026-11-29), and are attributed as Luna's record. The 2D, rendering, art-direction and documentation-deadline lines come from Atlas's transcript, restated here as rulings rather than quotations [S9b, header].
- **No REPORT files for layers 1–4e** in `/config/apsis-sandbox`. Their figures cite the README layer sections (and HANDOFF §4 for the 4e baseline), which are the delivered write-ups for those layers.
- **No WebAssembly pilot-year bench.** The SPEC D goal is 34 ms per pilot-year in WebAssembly; the tree has only native pilot benches and a world-only WebAssembly bench (1.75 ms per sim-year) [README speed; SPEC D]. Since WebAssembly is for the Shipyard and not a web commitment, this matters for a web build only if one is chosen [S9b §4.1].
- **E3 "stealth earns" and "builds differ" have no layer-8 row** in any report. The design intent is met in kind (law styles fit a compartment first) but there is no measured row to cite [R8].
- **REPORT-8 still has two unfilled placeholders** (`@@UNZIP@@` in its delivery line and `@@UNZIPROW@@` in its gate table). The clean-unzip result for layer 8 is therefore not stated in REPORT-8 itself; NOTES and HANDOFF don't restate it either [R8].
- **REPORT-8's "14 settled" count** doesn't match its own table, which marks 15 of the 17 decisions settled (section 13) [R8].
- **"6–16×" wording:** REPORT-8's summary of the E4 rise reads as a multiple; the table behind it gives the rise as +611% to +1,645% of the median. Section 12.2 quotes both [R8; e3e4_l8.txt].
- **SPEC.md** gets a short rev-47 header note recording the layer-8 notes and the E3 reading; no rule text changed.

---

## 16. Glossary {#apsis.glossary}

- **J (jump unit):** the median lane length of the map [SPEC B1].
- **Effective range:** drive rating × reference mass ÷ ship dry mass [SPEC B1; #99 0.5 scope].
- **Strain:** what the pilot pushes (past range, double jump, blind past the green limit), per mille [SPEC B1].
- **Green / yellow / red:** the landing bands; green is clean, yellow costs days and damage, red also burns a jump of fuel [SPEC B1].
- **Lock:** the jump skill check (the drifting-lock mini-game), or plotting skill for bots [SPEC B1].
- **Deep run:** a blind, no-dock run from a frontier anchor to a pocket and back on one tank [SPEC B7].
- **Pocket:** a place in the deep black past the frontier with a scarce market, a chart and hazard data [SPEC B7].
- **Deep scan:** a risk-priced scan of a dark system's bodies, sold to great houses [SPEC B8].
- **Manifest / lots:** the jobs and cargo lots on one flight plan [SPEC B4].
- **Cover:** legal cargo bound for the package's stop, halving its heat and scan odds [SPEC B4].
- **`toStarter`:** the one setback path: impound or repossession strips the ship to the free starter [HANDOFF §1]. Under D1, a 10-year bankruptcy also goes through repossession and sale, writes the debt down, and restarts on the free starter with a bankrupt mark; it does not end the career.
- **Wide / curated:** 150 random worlds (govern gates) / 7 maps × 3 starts (report-only) [HANDOFF §1].
- **Smuggler gate:** reckless median 1.5–2× the hauler, below the builder, widest spread [SPEC B5; README 4d].
- **Range cliff:** the law styles' courier pay multiplying once their ship's range rises [R8].

---

## Appendix A. Notes on layer 8 {#apsis.appendix.layer-8}

Decided by Luna under delegation, 2026-11-30 [BRIEF-9]:

1. The deliverable is the Design Doc, not another simulation layer.
2. Freeze the sim. No new mechanics and no payout or build-order tuning in this layer.
3. Put E3's miss, the law styles' range cliff, and other open calls (including build orders and payouts) in an "Open questions" section, each with the data, a clear recommendation, and a note that it is not tuned now (section 12).
4. Cover the master SPEC from rev 42 onward with the reason for each rule; lore; look and feel; factions; the jump design and the green/yellow/red bands; deep scans; the about-0.5 itch.io MVP scope (WebAssembly is for the Shipyard); the balance results across layers 1–8; the 17 layer-7 decisions with defaults; and the layer-8 decisions as defaults (sections 2–9, 13, 14) [BRIEF-9; SPEC header].
5. Every number cites a REPORT, or the file it lives in and the originating REPORT (section 0).

**Luna's recommended answers** (recorded as recommendations): E3 option (b); leave the range cliff and state it plainly; judgement and lock tiers later; keep `strandPushPct` 100; keep the reckless push habits and list them [BRIEF-9]. **Update, 2026-11-30:** Luna chose E3 option (b); E3 reads "can stack" and the 25% miss stays in section 12 with no tuning [Luna 2026-11-30]. Several of those recommendations are now standing rulings (2026-11-30): the range cliff is fine; `strandPushPct` stays at 100; reckless stays a money-loser.
