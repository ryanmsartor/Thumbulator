# Tetracheilostoma in-process execution investigation

This investigation concerns execution control and teardown, not an OS security
sandbox. Game code and native extensions remain trusted inputs. The production
core still uses a separate worker process; the experiments described here are
opt-in and do not change it.

## Findings

The existing in-process session can pause at display presentation and requests
cooperative stop through a VM hook. The hook schedules `KeyboardInterrupt`; it
is an exception delivered through the guest VM, not an unconditional host-owned
termination. The hook is reached at selected VM pending-exception checks, not
at every bytecode or during arbitrary native calls. The session cannot be
destroyed until its worker finishes.

The Unix MicroPython port creates detached native threads for `_thread`, sets
asynchronous pthread cancellation, and cancels those threads in `mp_thread_deinit`
without joining them before runtime teardown. It installs a process-wide signal
handler for garbage collection. Those choices are tolerable only within the
current worker's lifecycle; an in-process implementation needs to own and
quiesce every guest thread before releasing the VM heap, locks, callbacks, or
module state, and must coexist with the frontend's signal handling. BadApple's
local `audio.py` starts a guest thread, so simply disabling `_thread` loses a
verified game feature.

The in-process runtime is also currently single-instance: MicroPython state,
several adapters, and the VM hook use process-global state, with an explicit
busy guard. That is not necessarily a problem for one libretro core, but it is
not an independently restartable set of sandboxes while a previous session or
one of its threads is still alive.

On an AArch64 host, an opt-in stop probe waited until the guest had queued an
audio event, allowed 50 ms for it to enter the test body, then requested stop:

| Guest operation | Observation |
| --- | --- |
| Bytecode `while True` | Finished after 1 ms. |
| Loop catching `KeyboardInterrupt` | Finished after 1 ms in this run. |
| `time.sleep(5)` | Still running after 250 ms. |
| Native `sum(range(100000000))` | Still running after 250 ms. |

These are individual observations, not latency guarantees or benchmarks. In
particular, the catch case finishing does not establish that all exception
handlers can be forcibly stopped. `time.sleep` calls the Unix port's blocking
select path, and the pinned implementation of `sum` iterates in C without the
VM loop hook. Parsing, compilation, regex execution, file operations, locks and
other native paths also require an audit. The Unix `os.system` interface is
enabled today and can start a separate blocking command; an execution sandbox
would need to remove, replace or explicitly account for such operations.

The existing stackless suspension experiment builds again using a dedicated
single-threaded variant. Its tests passed for selected nested calls, exception
state, a display callback and a generator that defers suspension. It does not
prove bounded pause, cover active guest threads or blocking native operations,
or provide portable VM-heap save states. It also relies on live C/runtime
state. It is a feasibility signal, not a production sandbox.

## Production replay checkpoints

The process backend implements libretro checkpoints without serializing the
MicroPython heap or native stacks. A checkpoint records the content hash, an
initial random seed, frame-boundary controls, the mutable persistent filesystem
baseline, and hashes of the framebuffer, accepted audio samples, and final
storage state.

Loading validates the checkpoint before replacing the active worker. The core
then restores the recorded filesystem baseline and starts a fresh worker with
the recorded random seed and input journal. It resumes frame by frame and
checks the output and storage hashes at the checkpoint boundary. This makes a
restore reproducible for supported games while remaining independent of host
layout of MicroPython's live C and heap state.

Checkpoint creation is available only while the process is deterministically
replayable. Active guest `_thread` instances and active libretro Link sessions
are rejected. Host-clock-dependent behavior remains outside the replayed
state; if that affects guest-visible output or storage, the verification
hashes fail the restore rather than accepting a silently divergent state.
Checkpoint replay is therefore not instantaneous, and it does not cover
native or C-extension state that is not reproduced by the source plus replay.

The save directory, including both `Saves/` and a game's `Games/<name>/data/`
tree, is captured independently of the rest of the Thumby ROM library.
Directories and empty directories are preserved. Repeated restores begin from
the original checkpoint baseline instead of compounding changes from an
earlier replay.

## Candidate direction

Start with a separate, opt-in in-process prototype; retain the process backend
while its guarantees are unresolved. A viable design needs all of the following:

1. **Owned execution and safepoints.** Give the frontend a host-controlled
   pause and stop state that guest code cannot cancel by catching an exception.
   Define exactly where every VM thread may park, what state and locks it holds,
   and how the VM leaves execution without skipping native cleanup. A parked
   host thread can preserve its stack; stackless VM work is a possible way to
   return execution to a scheduler, but is not required for every design.
2. **Owned guest threads.** Replace or adapt detached asynchronous-cancel
   threads with tracked threads and a safe quiesce-and-join protocol. Include
   threads starting, exiting, blocked on locks, and running BadApple audio. Do
   not reclaim any heap, callbacks or shared state until all have stopped.
3. **Bounded native and blocking paths.** Inventory enabled builtins, adapters,
   imports, compilation, filesystem and timer operations. Add safe polling or
   replace blocking calls with cancellable equivalents; disable or isolate APIs
   for which that cannot be guaranteed. A fixed VM instruction budget alone
   does not cover C code. Bounds are conditional on the host and OS scheduling
   the relevant threads.
4. **Frontend integration.** Keep `retro_run` responsive, preserve frame/input
   and audio ordering, freeze guest time on pause, and avoid audio catch-up
   bursts. Define reset, failed startup, unload, and repeated launch semantics.
   Do not treat thread cancellation as a safe substitute for joining.
5. **Test and measure before choosing a default.** Test cancellation attempts,
   nested calls, native loops, sleeps and blocked I/O, allocation/GC, guest
   locks and thread exit, repeated reset/unload, and BadApple playback and
   menu resume. Run potentially stuck cases under an external test watchdog.
   Compare actual games on the Cube for aggregate CPU, achieved speed, pause and
   shutdown latency, and live memory (including proportional memory), with
   production-equivalent builds. Assess code removed as well as code added.

An in-process design cannot provide the same protection from a native memory
fault or an unexpected process-wide side effect: such failures can still take
down RetroArch. Whether that tradeoff is acceptable is a product decision after
the above evidence exists.

## Reproducing the probes

```sh
cmake -S . -B /tmp/tetra-sandbox-probe \
  -DTETRACHEILOSTOMA_BUILD_RUNTIME=ON -DTETRACHEILOSTOMA_BUILD_LIBRETRO=OFF \
  -DTHUMBULATOR_BUILD_HARDWARE=OFF -DTETRACHEILOSTOMA_CHECKPOINT_PROTOTYPE=ON \
  -DTETRACHEILOSTOMA_SANDBOX_PROBE=ON -DBUILD_TESTING=ON
cmake --build /tmp/tetra-sandbox-probe -j4 --target \
  checkpoint_suspension_tests tetracheilostoma_stop_probe
ctest --test-dir /tmp/tetra-sandbox-probe -R '^checkpoint_suspension$' --output-on-failure
for case_name in bytecode catch sleep native; do
  /tmp/tetra-sandbox-probe/tetracheilostoma_stop_probe "$case_name"
done
```

Each stop probe must run as its own process: it intentionally exits with the
session still active if the observation window expires.
