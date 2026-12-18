# Shipyard deploy request to Talos

**Status** Pending release evidence and Talos review. The container recipe and
local checks are associated with [issue #57](https://github.com/gobha-me/apsis/issues/57).
Talos owns the release, rollback, and access policy. Release by registry manifest
digest only. There is no automated deploy trigger.

## Proposed service

Shipyard gives approved bots the same build, validation, performance, docking,
render, and self-test operations available through the CLI. Run one replica
behind a ClusterIP Service on named TCP port `http` (8080). The container binds
`0.0.0.0:8080`. Use an ingress NetworkPolicy limited to the approved calling bot
namespaces and deny all egress, including DNS. The bot namespace list is pending
confirmation. Keep ingress and TLS off until Talos approves the access policy.

Use a dedicated namespace with ResourceQuota and LimitRange. Run as UID and GID
65532 with a read-only root filesystem, `allowPrivilegeEscalation: false`, all
capabilities dropped, `RuntimeDefault` seccomp, and service account token
automount off. Rules, schemas, stock designs, renderer assets, and the self-test
suite ship with the executable. Requests are synchronous and the service needs
no persistent storage or database. Use a single disk-backed `emptyDir` at `/tmp`,
with a provisional `256Mi` ceiling from the design. HTTP render artifacts are
encoded in memory. The scratch volume is ephemeral capacity for the pod and
should be sized using the release measurements.

| Setting | Initial proposal |
| --- | --- |
| CPU request / limit | `100m` / `500m` |
| Memory request / limit | `128Mi` / `512Mi` |
| In-flight operations | One. Busy responses are HTTP 503 with `Retry-After: 1`. |
| Request body / JSON nesting | 8 MiB / 64 containers |
| HTTP request deadline | 5 seconds from header receipt. Socket read and write inactivity limits are at most 2 seconds. |
| Render deck count | At most 5 under the installed rules and 16 under the independent renderer cap. |
| Render dimensions and pixels | Panels are 64–2048 pixels on each axis. Output images are at most 8192 pixels on either axis and 16,777,216 pixels total across the deck PNGs and stack. |
| ZIP and HTTP response | The ZIP shares a 64 MiB aggregate binary artifact budget. The complete JSON response, including base64, is capped at 16 MiB. |
| Drain / pod grace | Evaluate a 9-second service drain budget and a 12-second pod grace period. Verify under an in-flight request before setting either value. |

The CPU and memory proposals allow headroom above the native render measurement
below for the HTTP process, worker, transport buffers, and throttling. Use
`/healthz` for liveness and `/readyz` for SHA-verified asset readiness and
available capacity. On SIGTERM the service marks itself unready and stops the
listener. Verify the in-flight drain and shutdown bound on the candidate image.
Request logs record the request ID, operation, status, and duration.

## Candidate verification

Build from the exact candidate source revision and run the smoke test on the
local image from the repository root.

```sh
docker build \
  --build-arg VCS_REF="$(git rev-parse HEAD)" \
  --build-arg RULES_SHA256="$(sha256sum shipyard/rules/apsis-rules-v4.json | cut -d' ' -f1)" \
  --tag shipyard:local shipyard
python3 shipyard/tests/container_smoke.py shipyard:local
```

The builder runs the Shipyard CTest suite. The runtime checks its installed
assets through self-test as the numeric non-root user. The smoke test verifies
that suite and its rules identity, checks probes and a near-limit HTTP render
with a read-only root filesystem, and checks clean SIGTERM exit. Record CI for
the source revision and retain the build and smoke results with the same
registry manifest digest Talos would release. Report the platform, compressed
image size, manifest digest, and image revision and rules labels. Startup
verifies the installed schemas and stock assets against compiled hashes.

For sizing, profile the candidate at the proposed limits. Exercise the 8 MiB
body and near-limit raster together, a structurally valid design near the
renderer’s input entry limits, and artifact output pressure. Record the worst
peak RSS across the service and its workers, pod memory peak, CPU time, wall
time, ZIP and response bytes, and peak scratch bytes including failed requests.
Repeat shutdown with a request in flight and verify readiness and exit behavior.

Native lane reference (g++-13 Release, x86-64) passed all 33 CTest suites and
installed self-test `apsis-shipyard-v4-1` (five cases, including the expected
Rustbucket rejection). Rules SHA-256 was
`cb6e79c92723cf5c02a843ca17691b96ff67ef7a7e322315a43b698d2943ce1a`.
A CLI Wayfarer Anchorage render used an 8,388,608-byte request padded with JSON
whitespace, 2048 × 1365 panels and 16,773,120 combined pixels. It used
63,536 KiB peak RSS and 0.51 CPU seconds over 0.52 wall seconds, produced a
222,467-byte ZIP, and left the scratch directory empty. Increasing the panel
height to 1366 hit the pixel cap. These figures are for the native CLI process.

| Evidence required before release | Status |
| --- | --- |
| Candidate registry digest, size, CI and digest-specific self-test evidence | Pending. The keeper lane cannot access the Docker daemon. |
| Peak service RSS, CPU, scratch use and in-flight drain on the candidate | Pending candidate profiling. |
| Approved caller namespaces | Pending confirmation. |
| Previous deployed digest for rollback | Talos to confirm from the release inventory, or explicitly record a first release if none exists. |
