# #105 Godot 4 GDExtension spike

The Linux x86-64 spike builds separately from the release targets. Both the
headless client and the native reference link the C++23 `apsis_pilot` target
and its `apsis_world` dependency directly from `sim/`.

## Build and run

Use Godot 4.7.2, g++-13, CMake 3.25+, Ninja and Python 3. The first build fetches
godot-cpp 10.0.0-stable at commit `507ed9d840c01a3c5b2a39af8bb4000bfac30bf5`.
Install the matching official Linux x86-64 release template through Godot's
Manage Export Templates dialog before exporting.

```sh
spikes/godot-client/run.sh
spikes/godot-client/run.sh --export
```

The first command builds the native executable and extension, starts Godot
headlessly, and diffs its route previews, snapshots, and checkpoint digests
against the native trace. The export command also imports the project, exports
a Linux executable with a separate PCK, and runs the same comparison against
the exported executable. Build output, traces, and exports default to
`spikes/godot-client/build/`. Set `GODOT_BIN=godot4` if needed. Set `JOBS` to
adjust the compile parallelism.

The spike uses the first fixture from the existing pilot gate. It creates four
major houses with seed `333860`, warms up to year 25, starts the pilot at station
0, then runs the core hauler for 360 ticks. It hashes the final full checkpoint,
including the pilot. This exercises the layer-4 source present before #102.
The standing `pilot_gates digest` covers five ten-year careers and reports
`115a90f447c9cda6` on the same source.

## Local results

The native executable, headless GDExtension and exported Linux executable
each printed digest `1f4fd5dcfd934388` for the pilot year. For the original
pilot-year-only fixture, a clean build, headless run and export took 51.6
seconds on the two-core author host. A subsequent build and headless run
took 24.7 seconds and regenerated the godot-cpp bindings. With both fixtures,
the uncompressed Linux export was 76,557,148 bytes (about 73.0 MiB), including
the 73,519,416-byte engine, 3,032,752-byte extension and 4,980-byte PCK.

The existing pilot standing gates and both sim replay tests passed.
The committed fixture in `spikes/godot-client/native.cpp` and
`spikes/godot-client/project/pilot_year.gd` checks station 0 → 4 → 0. The
native, headless Godot, and exported Linux traces agree on both route previews,
every snapshot field after the first tick and once docking finishes, and the
two ready-on-arrival checkpoint digests (`d257908b2af88d87` and
`b95243f94ccfc933`). The fixture also compares the state after the core
rejects a flight to station 2 at normal range. It then retries with push
enabled and compares the active-flight and ready-on-arrival snapshots and
digests.

The spike targets build with `-Werror`. The linked sim uses its existing CI
flags because the pre-import core has compiler warnings under g++-13.
The Godot spike is unguarded in GitHub CI. Its build, headless parity, and
export parity checks run through the local script. The open PR cap blocked a
separate deletion run. The default-branch CI run passed at the base used for
this spike. Hosted digest and deletion proofs remain pending.

## Binding surface

| Method | Core operation |
| --- | --- |
| `start_pilot(seed)` | Validate a uint32 seed, create and warm up the world, then submit the start action. |
| `advance_day()` | Run one native day tick. Return `accepted` or `rejected` for a queued flight, `idle` for a tick without a queued flight, or `no_state` before start. |
| `plan_to(destination, push)` | Return a dictionary with `status`. A successful preview has status `ok` and includes `legs`, `days`, and `risk_per_mille`. Failure statuses are `no_state`, `invalid_destination`, `same_station`, `not_ready`, and `no_route`. |
| `queue_flight(destination, push)` | Queue one cargo-free `A_FLY` per tick and return `queued`. Input errors return `no_state`, `invalid_destination`, `same_station`, or `not_ready`. A second valid request before the tick returns `already_queued`. Read the core's decision from `advance_day()`. |
| `snapshot()` | Return day, station and system IDs, station count, readiness, flight status and destination, next leg due, legs flown, wallet and fuel. |
| `state_digest()` | Hash the current native checkpoint. |
| `run_pilot_year()` | Run the core hauler for one year and return the resulting digest. Before start or while a flight is queued, return an empty string without ticking. |

The event fixture waits for the pilot to be ready at station 4 before
re-planning and queuing the return flight to station 0. The GDScript drives
the binding, checks return statuses, prints the trace and exits. Godot can
interpolate presentation in a follow-up.
Commands still enter the core on explicit integer days and the core applies
them in canonical order. Keep elapsed frame time, floats and engine RNG away
from the tick, action log and checkpoint. Godot integers carry the core's
signed 64-bit values and strings carry the digest verbatim.

## Breakwater reuse and next steps

The spike follows Breakwater `412d9cb` for the scene-level GDExtension entry
point, godot-cpp pin and hidden shared-library symbols. It adapts
`tools/godot_smoke.sh` to register the extension before the first scan and fail
on engine and script errors. It follows `tools/export.sh` for the headless
Linux release export and post-export digest verification. The spike uses an
installed release template and a small godot-cpp class profile.

On a veto, remove `spikes/godot-client/` and retain this finding. Regular
targets and workflows have no dependency on the spike. Apply the issue's veto
window and follow-up requirement before making any code depend on it.

- N05a owns the core-facing contract for commands, observations, fixed day
  ticks and arrival checkpoints, with native and binding parity tests on the
  imported sim.
- N05b owns Godot presentation, arrival and re-plan controls, and the supported
  Linux export once that contract exists.
