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
headlessly and fails if its digest differs from the native digest. The export
command also imports the project, exports a Linux executable with a separate
PCK, runs the exported executable headlessly and checks its digest. Build and
export output defaults to `spikes/godot-client/build/`. Set `GODOT_BIN=godot4`
if needed. Set `JOBS` to adjust the compile parallelism.

The spike uses the first fixture from the existing pilot gate. It creates four
major houses with seed `333860`, warms up to year 25, starts the pilot at station
0, then runs the core hauler for 360 ticks. It hashes the final full checkpoint,
including the pilot. This exercises the layer-4 source present before #102.
The standing `pilot_gates digest` covers five ten-year careers and reports
`115a90f447c9cda6` on the same source.

## Local results

The native executable, headless GDExtension and exported Linux executable
each printed digest `1f4fd5dcfd934388`. A clean build, headless run and export
took 51.6 seconds on the two-core author host. A subsequent build and
headless run took 24.7 seconds and regenerated the godot-cpp bindings.
The uncompressed Linux export
was 76,554,668 bytes (about 73.0 MiB), including the 73,519,416-byte engine,
3,032,752-byte extension and 2,500-byte PCK.

The existing pilot standing gates and both sim replay tests passed. The
native and Godot traces also agreed on the route preview and checkpoint
digest at both arrivals (`d257908b2af88d87` and `b95243f94ccfc933`).

The spike targets build with `-Werror`. The linked sim uses its existing CI
flags because the pre-import core has compiler warnings under g++-13.
GitHub CI has no Godot job, and the open PR cap blocked a separate deletion
run. The default-branch CI run passed at the base used for this spike.
Hosted digest and deletion proofs and the separate tester assertion remain
pending.

## Binding surface

| Method | Core operation |
| --- | --- |
| `start_pilot(seed)` | Validate a uint32 seed, create and warm up the world, then submit the start action. |
| `advance_day()` | Run one native day tick. |
| `plan_to(destination, push)` | Read the core route preview for a ready pilot. Return legs, days and risk per mille if the core found a plan. |
| `queue_flight(destination, push)` | Queue a cargo-free `A_FLY` action. The next tick applies the core's acceptance rules. |
| `snapshot()` | Return day, station and system IDs, station count, readiness, flight status and destination, next leg due, legs flown, wallet and fuel. |
| `state_digest()` | Hash the current native checkpoint. |
| `run_pilot_year()` | Run the core hauler for one year and return the resulting digest. |

The current core accepts a new flight when the pilot is ready at a station.
The event fixture flies from station 0 to station 4, re-plans on arrival once
the pilot is ready, and continues back to station 0 using a second
`A_FLY`. The tester session can compare the route preview and native
checkpoint at both arrivals. The existing standing gates and replay tests
require no updates for the isolated binding.

The only GDScript calls the binding, prints its returned digest and exits. A
search of that script for arithmetic operators, RNG calls and frame callbacks
returned no matches. Godot can interpolate presentation in a follow-up.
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
