Agent: Arete

# Apsis fun-pass: review of DESIGN-DOC.md (layer 9b working copy)

Written 2026-12-02 (ET) by Arete, Game Design Lead. Input: DESIGN-DOC.md (rev 46 rules, combat patched to "at 0.10, before 1.0"), ROADMAP-0.5-1.0.md, 0.5-ISSUES.md, HOLD-FORMULA-99.md, HOLD-FORMULA-99-ARETE-DRAFT.md, ROADMAP-SLOTS-ARETE-20261201.md.

## The standard I used

- Standard: Apsis follows the OSR spirit. A limit must be technical, not arbitrary. A limit that takes away fun gets cut. It is a roguelite/roguelike, so abrupt endings from player mistakes are expected, but no death may be unexplainable. Don't make rules too strict; tailor them to the genre.
- Rulings of 2026-11-30 are fixed and are **not** reopened here: stacking is cargo space and jobs taken (tonnage only for in-atmosphere delivery); a pilot hand-carries notes plus X goods; the range cliff is fine; `strandPushPct` = 100; reckless stays a money-loser; bots get dialable traits; the ship builder gets special holds; pathfinder tow insurance stays; the double-agent log share is reported, not tuned; combat at 0.10 before 1.0; multi-ship and crew are in (the player manages the crew, bots do 99%).
- Only **known failure modes** are flagged: dominant strategy, false choice (a dominated or dead option), grind without a decision, a snowballing loss with no way back, a counter that only works sometimes, an unexplainable fail state, complexity that adds no decision. "Unproven" is never a reason to flag. Unproven ideas stay in and get tested.
- Verdicts: **keep** (fine as is), **fix** (a small change, or a clarification, within rules design), **cut**, **flag** (a known bad combination or anti-pattern; needs a test or a decision from the right lead).
- I did not run the sim. Every number below is quoted from DESIGN-DOC.md and its cited reports. Where I say "the doc doesn't say", I checked the doc, not the SPEC.

## Top 5 issues

### 1. The balance evidence measures the bots, not a player (flag; the one that matters most)

Sections 9, 10, 12.2 and 12.6 gate balance on 11 bots, and the doc itself admits that the law styles' bots build badly (about 152 mass, about 1.0 J of reach) and that a light long-range smuggler "will likely earn far more than the bots do" (12 to 16 times the hauler with the range rules loosened). So "every style supports itself" and "reckless is 1.5 to 2 times the hauler" say nothing about what a good *player* earns. The risk is the exact failure the doc was built to escape: v0.20's "one build wins" (10 of 11 styles), only now hidden behind weak bots. Read the same data the other way and careful (1,053) and the double agent (1,086) sit below the plain hauler (1,486), with no legal exposure for the hauler: a dominated style for a bot, a dominant one for a player. Both can't be true, and the test suite can't tell which.
- **Ruling respected:** the range cliff is fine. I am not asking to remove it.
- **Fix (report-only, no tuning):** add two or three *player-grade* archetypes to the existing batch (a light long-range runner doing smuggling, an optimised builder, a careful-with-range build), run them under the existing gates, and report the result next to the bot numbers. Decide after seeing the numbers whether a counterweight is needed, and if so use **enforcement, not pay** (Ruling (2026-11-22): patrol scans, heat, impound), never a pay nerf. Until then the doc must say plainly that the gates are bot gates.
- **Sources:** Elias, Garfield & Gutschera (dominant strategies); Burgun (meaningful decisions need more than one viable option); Schell (Lens of Balance); Factorio Friday Facts (balance the optimal player, not the average one).
- **Needs from:** Argus (batch probe), Daedalus (feasibility: the batch already exists, this is new archetypes only). No milestone change.

### 2. Deaths the player can't see coming — resolved by D2

Section 1 said death comes "only from being lost in space or from a fatal hazard", and the list was undefined. Section 5.4 treated a crew route over 400 per mille as death, which would be invisible unless the UI showed it first. Section 12.11 recorded that pathfinder jobs flown with reckless habits strand on 33% of deep runs and 149 of 150 die.
- **Resolved by D2** (Decision · Arete · 2026-12-02 08:25 ET): the 0.5 pre-commit death-risk readout covers only what is in code: loss in space with life support out, and a bad landing in nebula or rogue fields (2‰). The "crew route >400‰ is death" line is **not a 0.5 rule**; it is planned for 0.12 (crew) and stays out of the readout until it exists. The readout uses analytic odds, never a dry-run. Every death screen names its cause chain. The deep-run warning remains a 0.5 requirement. If #102 changes the fatal paths, D2 is revised, not reopened from scratch.
- **Sources:** Salen & Zimmerman (meaningful play needs discernable outcomes and integrated consequences); Elias, Garfield & Gutschera (uncertainty from game state is fun, uncertainty about what the player was told is not); FTL (every death is traceable to a visible choice: fuel, jump, shield); Burgun; Daedalus's read of `endCareer` on main.
- **Needs from:** Argus (the warning is testable as a gate). The fatal-hazard list is settled for 0.5 by D2, subject to the #102 re-check.

### 3. Options that can only lose (flag four; each stays, per the rulings, but each needs an honest job)

A choice that is never right is a false choice. Four appear in the doc:
- **Pushing past range** is a net loss for the bot that always does it (+540 a year when it stops, 12.5; pushed time savings are "not priced further", 14.7). **Ruling:** reckless stays a money-loser, so this stays. The player-facing question is whether there is a moment where pushing is the *right* call. There are plausible ones already (deadline jobs at x2 and x3 pay, escaping a scan, the 2.6 J pocket legs, leaving a marooned dock). Keep them, and have Argus confirm at least one of them pays for a skilled player.
- **Tow insurance** costs the pathfinder 358 a year (22% of its median) with 0 claims in 10,812 deep runs (12.8). **Ruling:** it stays. Present it to the player as a hedge with the premium and the expected claim shown, not as free safety.
- **Weapons** do nothing until combat (12.10). A visible part that does nothing is a trap. Hide it from the 0.5 builder or label it "no effect until 0.10". Shields keep a real effect for pushers and deep runs, so they stay.
- **Informing** pays 800 and then locks out courier and spy work for 3,600 days (10 years), the work that pays most (5.5). That is a near-ruinous trade for anyone who would smuggle. It can stay as a deliberate career change, but the lockout needs to be shown on the choice screen.
- **Sources:** Elias, Garfield & Gutschera (strictly dominated options); Burgun; Schell (Lens of Meaningful Choices).
- **Needs from:** Argus (one pays-somewhere probe for push), Engine (builder labelling).

### 4. Limits that protect a bot target, or count in sim-years instead of player time (flag + fix)

- **The floor job flies alone** (`packFloor` 0, 5.7). Its reason is that letting it ride "raised the hauler's median 84 to 85% and failed the smuggler gate". That is a limit set to protect a *bot balance gate*, not a technical limit. It also implies the floor job pays nearly as well as real freight, which is odd for a "safety net". Stacking is then pay-neutral by construction and used on 0.6 to 3.6% of laden trips, so for the bots it is complexity that adds almost no decision. **Ruling respected** (stacking is cargo space and jobs taken). **Proposal:** keep `packFloor` off for 0.5 (ordinary stacked manifests remain proposed for 0.5 in Design Doc §8.2); at 0.7, test lowering the floor job's pay with it allowed to ride, rather than banning it. A player staring at empty hold space they can't fill is a limit that "takes away fun".
- **The 360-day opening gate** on posted jobs (5.7) is a clock, not a reason. The real technical limit already in the same sentence is effective range. **Proposal:** gate the opening on state (first dark out-and-back sold, or first N deliveries, as courier and spy already do), and show progress.
- **Long timers are in sim-days:** 720, 1,800, 3,600, 1,080 and 90 days, and debt over 10 years. The doc never says what a day costs a human at the keyboard. If waiting these out is real play time with nothing to decide, that is grind without a decision (Koster). **Proposal:** every timer gets a player-time translation, and idle days with no decision pending must be skippable. This must not change the sim.
- **Sources:** Burgun; Koster (grind is a learned pattern with nothing left to learn); OSR principle (limits come from the fiction or the technology, not from a balance sheet); Schell (Lens of Balance, Lens of Time).
- **Needs from:** Argus (the 0.7 floor-job test), Daedalus (feasibility of state gates and a time-skip), Atlas only if a milestone moves (it does not).

### 5. Setbacks with no decision in them, and one possible snowball — resolved by D1 (the 0.11 prison proposal remains)

- **Debt after repossession — resolved by D1** (Decision · Arete · 2026-12-02 08:25 ET, amended 08:30 ET). Ten years of continuous debt no longer ends a career. At the 10-year mark the ship is repossessed and sold, the debt is written down by the sale value, any remainder is forgiven, and the pilot restarts on the free starter with a visible bankrupt mark. A second bankruptcy while the mark is active does **not** end the career: it sends the pilot into the 0.11 debtors' prison setback (a deterministic timed exit), then a restart on the free starter with the mark renewed. Before 0.11 ships, it repeats the first-bankruptcy setback. Placeholders behind `bankruptMark` (default on): new debt capped at the starter refit cost for 5 years; insurance and tow premiums +50% while the mark is active; standing drops 1 tier and can be re-earned; after 5 debt-free years the mark clears and the count resets. The debt clock shows years in debt against the 10-year limit, on screen from the first year in debt. The write-down is the way back from the free-starter garnish trap. If #102 changes the debt path, D1 is revised, not reopened from scratch.
- **Waiting is not play.** A stranded pilot, a prisoner (0.11) and an exiled pilot all spend long stretches waiting. The doc has the right ingredients for the stranded case (cut-off decks, life support, billing choices) but must make sure they are *actions during the wait*, not just stats. **Rule for 0.11 prison:** a deterministic setback with a timed exit (decided 2026-12-01; D1 now routes a second bankruptcy through it), plus at least one real decision inside it (serve, pay, work it off), and a player-time length that is short. This remains a proposal for the 0.11 design, not a change to the slot.
- **Sources:** Burgun; Koster; XCOM and BATTLETECH (attrition is accepted when the player always has a recovery path and can see it); Elias, Garfield & Gutschera (a snowball needs a catch-up path).
- **Needs from:** Daedalus (cost and the #102 re-check of the debt path); Atlas none (1.0 criterion 3 is unchanged).

## Full table

Verdict key: keep / fix / cut / flag. "Applied" means I edited DESIGN-DOC.md; everything else is a proposal.

| Rule or section | Verdict | Reason | Source | Proposed fix |
| --- | --- | --- | --- | --- |
| 1. Game in one page: pillars (Exploration, Building), arc pilot, hauler, pathfinder | keep | A clear arc and two pillars that the rules serve. | MDA (aesthetics first); Schell (Lens of the Toy) | None. |
| 1. "Nothing ends a run but death" | keep | Right for a roguelite and fixes "trapping debt". | Hades (setback, not end); FTL | None. Prison at 0.11 must obey it. |
| 1. "Every danger is the pilot's choice" | fix | Overstated: patrol scans (100 per mille), lost logs, a 6% blockade cargo loss and red misses are rolls. Fine if each is shown first; false if not. | Salen & Zimmerman (discernability) | Read as "every danger is visible before the pilot commits". Proposal only, because it restates a standing line in section 1. |
| 1. "Fatal hazard" | fix | Was undefined. | Burgun; the explainable-death standard; D2 | Resolved by D2: loss in space with life support out, and a bad landing in nebula or rogue fields (2‰). |
| 2.1 Lore stance and 2.3 open items | fix | The stance ("lore-heavy, not campaign-driven") fits a light story spine. Missing a known completion. | FTL; Hades | Applied: Structure decision (section 1.1). Lore content stays Dreamer's. |
| 2.2 The setting as rules; eleven ways to live | keep | Setting is written as rules; each style is an intent, so it tests a decision. | Schell (Lens of Problem Solving) | None. |
| 3.1 and 3.2 Look, feel, play model | keep | Jump UI is already designed; player gets a window on encounters. | Salen & Zimmerman | Encounter window needs a stated minimum length or a pause, so reaction speed can't decide a result. Proposal for Engine. |
| 3.3 Recommended feel calls (warn deep reckless pilots) | fix | A "recommendation" for a death cause. | Elias, Garfield & Gutschera; Salen & Zimmerman | Applied: it is a 0.5 requirement (see 12.11 note). |
| 4. Factions: beacons, tolls, scuttling, scars | keep | Rich world pressure that the player can read and exploit. | Factorio (readable systems) | The best toll is (choke minus dock fee) / 2, and the toll screen shows the curve, so the player can read the answer off. A solved choice. Keep, and watch: if testing shows a pure lookup, add partial information. Not a flag. |
| 4. Beacon farming | keep | Fixed once the stripped-beacon buyback went flat. | Factorio | None. |
| 5.1 Standing rules (switches, death is the only end, one `toStarter` path, credit 50%, skill cap 30%) | keep | Every one is technical or protects the player from bookkeeping ends. The 30% skill cap is a deliberate "skill helps, never removes risk". | OSR; Burgun | None. |
| 5.2 Ships: mass and space, no slots | keep | Replaces v0.20's one-build-wins slots with real trade-offs (range against cargo). The arithmetic checks (stock 96 of 120 space, mass 94, range 1.59 J). | Burgun; Elias, Garfield & Gutschera | Applied note: rulings (tonnage atmosphere-only, special holds, hand-carry), and the 12-01 hold-formula decisions. |
| 5.2 Hidden compartment (double space, scan-proof) | keep | A real cost for a real benefit. | Burgun | Hand-carry stays visible to scans (Q1 draft). |
| 5.2 Shields | keep | A real effect for pushers and deep runs. | Burgun | None. |
| 5.2 Weapons | flag | Dead part until combat. | Elias, Garfield & Gutschera (dominated option) | Applied note: hide or label for 0.5; earns at 0.10. |
| 5.2 Refit prices, hull swaps that keep parts | keep | The explorer build needs it; prices are simple. | Schell | None. |
| 5.3 Jump units, fuel per jump, drive scaled by mass | keep | Range, mass and drive become one design space. The range cliff is fine by ruling. | Burgun | None. |
| 5.3 Fuel costs one per jump, whatever the length | keep | Long lanes cost the same fuel but take longer and need range; so range, not fuel, is the constraint. No dominant long-jump line. | Burgun | Argus to confirm there isn't one on the wide sample. |
| 5.4 Rescue priced by risk, billed at the dock | keep | Makes deep flying a decision and removes a mid-crisis chore. | Burgun; FTL | None. |
| 5.4 Crew-route over 400 per mille is death | fix | Not a 0.5 rule. | Salen & Zimmerman; D2 | Planned for 0.12 (crew); out of the 0.5 readout until it exists (D2). |
| 5.4 Deep strandings (light hull can't wait out 130 days) | keep | Technical: life support days against rescue time. Explainable if shown. | Elias, Garfield & Gutschera | Show life-support days against rescue ETA at the anchor. |
| 5.4 `strandPushPct` 100 | keep | Ruling (2026-11-30); 200 and 300 are not distinguishable (t -0.9, -1.1). | Ruling (2026-11-30) | Status note applied in 12.4. |
| 5.4 Debt: 25% garnish, 1% a month, 90-day and 10-year repossession | fix | Ten-year continuous debt was an ending, and a leftover debt on the starter would snowball. | Koster; Elias, Garfield & Gutschera (catch-up path); D1 | Resolved by D1 (amended 08:30 ET): write-down and forgive, restart with a bankrupt mark; a second bankruptcy is the 0.11 setback (or a repeat of the first until 0.11 ships), never an ending. |
| 5.4 Tow insurance | keep | Ruling (2026-11-30). | Ruling (2026-11-30) | Show premium and expected claim. |
| 5.5 Heat, warrants, exile, impound, offence lapse | keep | Everything short of death recovers; a floor job is always there. Offence lapse was a real fix (careful 67 of 150 impounded down to 0). | Burgun; XCOM (always a path back) | None. |
| 5.5 Exile 1,800 days, minor lapse 720, inform lockout 3,600 | fix | Fine as rules; unclear in player time. Informing is lopsided (800 against 10 years of the best work). | Koster | Player-time translation; show the lockout on the choice. |
| 5.5 Enforcement, not pay, brings smugglers down | keep | The right lever: pay stays honest, risk balances it. This is the lever for any player-grade fix (Top 1). | Burgun; Schell (Lens of Risk) | None. |
| 5.6 Logs read by interest | keep | Gives stealth one clear job and makes smuggling a real decision. | Burgun | None. |
| 5.6 Double agent log share 66.2% | keep | Ruling (2026-11-30): reported, not tuned. | Ruling (2026-11-30) | Status note applied in 12.9. |
| 5.7 New-pilot gate: 360 days | fix | A clock, not a reason. | OSR (technical limits); Koster; D4 | Resolved by D4: state-gated opening, 360-day clock as fallback; time-skip approved as plain ticks. |
| 5.7 Rendezvous, cover, seizure takes contraband only | keep | Rendezvous and cover are real alternatives to a log. Fail state ("missed meet fails the job, no charge") is gentle and clear. | Burgun | None. |
| 5.7 Stacked jobs: one courier or spy job, which leads | keep | Technical: the law reads the lead job. | OSR | None. |
| 5.7 `packFloor` 0 and pay-neutral stacking | flag | A limit that protects a bot gate; used on 0.6 to 3.6% of trips, so almost no decision for bots. | Burgun; Koster | Test lowering the floor job's pay instead of banning stacking it, at 0.7. |
| 5.7 Emergency x2, blockade x3 with 6% loss | keep | Risk-reward. Show the 6% on the job card. | Burgun | None. |
| 5.8 Opening: survey, one dark out-and-back, then the board | keep | A good teaching sequence. | Koster (the learning curve) | None. |
| 5.8 Pockets, deep runs, no artificial hazards | keep | The explorer's goal, with danger that only comes from the pilot's choices. | FTL (a known far goal) | None. |
| 5.8 "Far pay" of +50% while scarcity alone doesn't pay | keep | A floor on a risky run; fine. | Burgun | Watch it doesn't make deep runs risk-free in pay terms. |
| 5.9 and 7. Deep scans: value rises with beacon distance, blind jumps and hazards | keep | Pay scales with risk the player takes. | Burgun; Schell (Lens of Risk) | Scan resale after 1,080 days is a long timer; see Top 4. |
| 5.10 Real time on a day tick (C1 to C9) | keep | Each C-row turns an instant into a window or a plan. | Salen & Zimmerman | Encounter window: state its minimum. |
| 5.11 Measurement rules (idle twin, exact ledgers, replay) | keep | Good engineering; determinism is a requirement. | Factorio | None. |
| 6. Jump bands: green, yellow, red | keep | Clear, shown before the jump. A beacon at range is always clean, so the careful pilot is safe. | Salen & Zimmerman (discernability); FTL | None. |
| 6.3 to 6.4 Push strain, miss odds | keep | Pushing is the only road to danger, so deaths trace to a choice. | Elias, Garfield & Gutschera | None. |
| 6.4 The lock mini-game | keep | Optional, at most plus or minus 30% on miss odds, so skill helps but does not decide. | Schell (Lens of Skill) | Skill-based execution must never be the only counter; a calm pilot never needs it. |
| 6.6 to 6.7 Push habits | flag | See Top 3: pushing needs one situation where it is right. Mix of pathfinder jobs and reckless habits kills 149 of 150. | Elias, Garfield & Gutschera | Applied note on 12.11; Ruling (2026-11-30) keeps reckless a money-loser. |
| 8.1 and 8.2 MVP scope | fix | "Out" list reads as if prison, combat and multi-ship are not planned. | Rulings (2026-11-30); roadmap | Applied: slots added (combat 0.10, prison 0.11, multi-ship and crew 0.12). |
| 9. Balance results | flag | Bot-based; see Top 1. | Elias, Garfield & Gutschera; Schell | Add player-grade archetypes as a report. |
| 9.3 The smuggler gate (1.5 to 2 times the hauler) | keep | Fine as a bot gate, with a thin margin (1.56). | Burgun | Say so: it is a bot gate. |
| 10. Gates | keep | The gates stay as they are. | None | Add the player-grade report next to them (not as a gate). |
| 12.1 Stacking read as "can stack" | keep | Matches Ruling (2026-11-30): stacking is cargo space and jobs. | Ruling (2026-11-30) | Status note applied. |
| 12.2 Range cliff | keep | Ruling (2026-11-30): fine. The risk is hidden by bot builds. | Ruling (2026-11-30); see Top 1 | Status note applied; the probe is a proposal. |
| 12.3 Judgement and lock tiers | keep | Later; unproven ideas stay in. | None | None. |
| 12.5 Reckless push habits | keep | Ruling (2026-11-30): stays a money-loser. | Ruling (2026-11-30) | Status note applied. |
| 12.6 Bot build orders | keep | Ruling (2026-11-30): bots need dialable traits (0.8). | Ruling (2026-11-30) | Status note applied. Dialable traits are a better answer to Top 1's bad builds than a retune. |
| 12.10 Shields and weapons earn nothing | fix | True until 0.10; weapons must not look like a choice. | Elias, Garfield & Gutschera | Applied note. |
| 12.11 Multi-ship gap; reckless deep-flying warning | fix | Multi-ship is in (0.12). Warning must be a requirement. | Ruling (2026-11-30); Salen & Zimmerman | Applied note. |
| 13 and 14. Layer-7 and layer-8 decisions | keep | Settled defaults; no change. | None | None. |
| 15. Gaps | keep | Honest. | None | Add "fatal hazard list" and "completion condition" as open items (this note). |

## Other proposals (bigger than a rules edit; not applied)

1. **What "completion" is.** The Structure decision gives the game a known, reachable completion. Someone has to name the condition. A state-based option that reuses what is built: **reach and chart a named far pocket and bring the data home**, which is the FTL flagship idea (a known far goal, a long way through danger) on top of the deep-run rules. This is a proposal for Atlas to accept, with lore content from Dreamer. It needs no new sim rule.
2. **Cross-run state for lore fragments — resolved by D3.** Lore unlocks live outside the deterministic sim. The sim never reads the unlock store, and unlocks never change rules or odds. Lore still gives **information, never power**.
3. **Floor-job pay test at 0.7** (Top 4) and the **0.11 prison decision rule** (at least one real decision inside the timed exit) remain proposals. **Player-grade archetypes** are settled by D5 (report-only, after S_COUNT, against the 9 styles on main; no tuning). **Time-skip** is approved by D4 as plain ticks; a player-time translation of the other long timers is still open.
4. **Encounter window:** a stated minimum, or a pause, so input timing never decides a scan.
5. **Fatal hazard list** and the **debt-after-repossession fact** are settled by D2 and D1, subject to a #102 re-check.

## What I did not flag, on purpose

- The unproven pieces: the drifting lock, bot traits, special holds, multi-deck holds, crew, stations, planets. They are unproven, not known failures. Build them and test them.
- The reckless bot's pay and the stranded risk it takes: the ruling stands.
- The thin smuggler-gate margin: it is already a known, reported thing (12.7).
- Any tuning of a number: this pass changes no number.

## Needs from others

- **Daedalus (feasibility):** re-check the debt path and the fatal paths after #102 lands, and revise D1 or D2 if the layer-8 core differs, rather than reopening them from scratch. Cost estimate and scope stay with Daedalus. The #102 re-check is the remaining work on items that D1, D2, D3, D4 and D5 already decide.
- **Atlas (milestone or scope):** none required. 1.0 criterion 3 is unchanged. One optional call remains: accept the "completion" proposal above. The pre-commit death readout is a 0.5 requirement under D2, not an optional call.

Agent: Arete
