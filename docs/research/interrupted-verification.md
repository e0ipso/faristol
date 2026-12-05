# Recovering verification after a launcher interruption

## Wave 20 incident

The verification launcher returned 143 while host CTest and the Arch package build
were active. Both `check-evidence.sh` invocations stopped before finalization. Each
retained `argv.nul`, `before.manifest`, and partial `raw.log`. Both receipt files
captured by the launcher were empty, and the evidence directories lacked
`evidence.md`. The gate recorded an interruption and a resume on the same live
attempt, `event.a6FINKvd6g` in `run.uA59abFxQC`. The interrupted spans still have
timing gaps.

- The host run had no trustworthy terminal result. The first detached recovery
  lacked the Wayland session stamp and validation returned
  `unavailable-environment` before tests ran. With the original session metadata,
  the gate revalidated configure and build evidence and reran the exact serial
  `ctest --preset dev --verbose` command. The new receipt validated against
  unchanged inputs. The log recorded 31 of 31 CTest entries passing, including
  `ApiCreateTest::scopedHttpsRoutes` for both sync folder and Web Clipper.
- The Arch build container kept running. A separate collector captured its
  identity, followed its logs, and collected container exit 0. The full log
  recorded 31 of 31 CTest entries passing and the package being built. After
  checking the source and image identities, the gate used the recovered package
  and original QML probe for the clean-target install, QML imports and offscreen
  launch. It also checked the versioned dependencies. Both recovery commands
  exited 0, and final validation returned `incomplete-declaration` for both.
  These are fresh command results with limited evidence for reuse. The original
  full packaging invocation still has no terminal receipt.

The retained local recovery record is `/tmp/f20.tltaJNhU/launcher-recovery.md`.
It indexes the original commands, partial logs, container result and recovery
commands. The final validation decisions are in the adjacent `check-results.tsv`.
CTest totals count test entries. An aggregate assertion count was not reported.

## Where supervision breaks

Wave 20 already ran capped checks in `systemd-run --user --scope` with
`CPUQuota=200%` and `MemoryMax=3G`. Keep those resource controls. The incident
shows that scope membership alone gave the returning coordinator no durable way
to retrieve the check's terminal status. The records establish launcher exit
143 and missing wrapper receipts. They do not establish the full signal path.

The wrapper saves arguments and the input snapshot before running the command
in the foreground with output redirected to `raw.log`. On return it takes the
after snapshot, hashes the artifacts, and atomically renames `evidence.pending`
to `evidence.md`. Timing and check events follow the rename. Termination before
the rename can leave diagnostics with no receipt. Failure after the rename can
leave a valid receipt and an event gap. [Check execution and finalization](../../.agents/skills/sift-drain/scripts/check-evidence.sh#L172-L226).

The package script runs image, build and clean-target stages. Its engine client
uses `--rm` and a generated name, and its exit trap can remove the container and
the source and probe directory. A surviving engine workload can therefore
outlive the launcher, while its result and fixtures still need an owner.
[Container lifecycle](../../packaging/scripts/container-check.sh#L61-L82).
[Build and clean-target stages](../../packaging/scripts/container-check.sh#L107-L153).

## Proposed supervision

Give each admitted check a named supervisor that survives disconnecting the
launcher. On this host a named transient user service is a candidate. It would
run the evidence wrapper, own its streams and wait for its result. Preserve the
existing CPU and memory caps and run with the recorded working directory and
required session environment. Check Linux desktop session dependencies up front.
Treat disconnect and explicit cancellation as distinct operations. A
disconnected check still owns its slot and fixtures until it exits or is stopped.

Before starting work, publish a private launch record outside both checkouts.
Include run, attempt, check, stage, scope and a unique execution ID, plus the
supervisor identity, worktree, logical cwd, exact NUL-delimited argv and output
location. Record the before manifest and the declared environment and platform
fingerprints without dumping ambient secrets. Make launch and reconnect resolve
the same execution ID under one owner so a lost launch reply cannot start a
duplicate. Stream output to the retained directory. Track the launcher outcome,
wrapper exit and command exit independently. The supervisor must retain an
authoritative wait result and distinguish a signal from a normal exit where its
runner exposes that distinction. Record unknown when status cannot be recovered.

Keep the current evidence validator as the gate for reuse. The owner writes one
terminal record after observing the command finish, draining its output and
taking the after snapshot. A reusable success requires a valid receipt, matching
artifact hashes and complete, stable manifests matching current inputs.
Retain the original producer when adopting a receipt. If a valid receipt exists
and event publication failed, revalidate and adopt it through normal reuse,
leaving the original timing gap visible. An incomplete receipt, a partial log,
or a launcher's exit is insufficient to pass a gate.
[Receipt validation](../../.agents/skills/sift-drain/scripts/check-evidence.sh#L81-L137).

## Recovery decisions

**Host command.** Reconnect to the recorded supervisor of a live execution and
wait there for completion. If it already exited, inspect the receipt first. If
the owner vanished without authoritative status and complete evidence, retain
the interrupted record and establish that the old process has stopped before
starting a linked replacement. Revalidate prerequisites against the current
inputs and restore the required session stamps. Use the same argv, test
membership and assertions. Avoid changing filters or combining partial counts
across invocations. If inputs changed, record the changed identity and run the
whole affected check on those inputs.

**Package container.** Record the engine context and immutable container and
image IDs when the stage starts. Keep the mounted source snapshot, output and
QML probe under the supervisor's ownership. Delay auto-removal or use an
independent collector that reliably saves the full log and engine wait status
before removal. On reconnect, verify the recorded container identity and inspect
or wait on that container. Retain the engine-reported container exit separately
from the wait client's exit. With a trusted build result, verify source, image,
package and probe provenance and run the remaining clean-target checks with
their own command records. If identity, terminal status, required assertions or
artifact provenance is missing, rerun the affected stage and downstream checks
in fresh disposable directories once the old execution releases its resources.
Only the recorded owner cleans up its containers and mounts after collection.

Before adopting this design, exercise the two interruption points with a
disposable runner. Disconnect after the first output and reconnect while the
child is live, checking for a single execution and the original arguments.
Then terminate the supervisor before receipt publication and confirm that the
partial artifacts survive, the gate stays outstanding, and a linked rerun
retains the same assertions. A mock engine can exercise a surviving build and
confirm that the clean-target result is recorded independently.
