# Beta 2: pausing the game while the quick menu is open (design)

Chat, 27 Dec 2026, from reading PS2Recomp at the pinned commit (a25c97a) and our runtime patch (patches/all-runtime-changes.diff). **Not built or run.** Line numbers refer to the pinned files.

Decided 25 Dec: the quick menu **pauses the game** (game threads and audio), so the opponent doesn't keep attacking.

## How the runtime runs (what makes pausing feasible)

- **One executor thread runs all guest code.** `PS2Runtime::run()` (ps2_runtime.cpp:2486) starts `GameThread`, which runs `EeScheduler::run()` (EeScheduler.cpp:157). Guest threads are scheduled cooperatively on that one host thread.
- **Guest code reaches checkpoints regularly.** `checkpointDue()` (:364) returns true when `m_checkpointPending` is set, which is how `requestStop()` (:341) breaks in. A pause can use the same path.
- **The IOP and its sound mixing run from EE cycles.** `advanceGuestCycles` and `flushIopCycles` (:408–429) call `advanceIopEeCycles`. So when the EE stops, the IOP and sound production stop with it: there's no separate IOP thread to pause.
- **EE timers count EE cycles** (`advanceEeTimers`), so they stop too.
- **Vblanks are host-paced, and already re-anchor when late** (`processDueDeadlines`, :1879–1892). A vblank more than one period late is rescheduled from "now", so resuming doesn't trigger a burst of catch-up vblanks.
- **Alarms** (`setAlarm`, :1089) have host deadlines too. Without a fix they'd all fire immediately after a long pause; see step 1.
- **The main thread is the raylib render loop** (ps2_runtime.cpp:2507–2573). It keeps presenting the latest finished frame and calls the debug-UI draw hook (`setDebugUiCallbacks`), so the menu can be drawn over a frozen frame without the game running.
- **Our patch's freeze detector** (`[watch] FREEZE`) needs 5 s *and* 120 vblanks with no graphics. Vblanks stop while paused, so it won't false-alarm.
- **The VU1 thread** (ps2_vu1_thread_ring.h, added by our patch) drains its queue and then waits on an empty ring: a short spin, then `atomic::wait` with no timeout. So it simply idles while paused.
- **The Steam Deck pad thread** in our patch (ps2_pad.cpp, hidraw) keeps reading, so the menu can use the same pad state.

## The design

### 1. EeScheduler: pause at a checkpoint

```cpp
// ee_scheduler.h (members)
std::atomic<bool> m_pauseRequested{false};
std::atomic<bool> m_paused{false};
public:
void requestPause(bool pause);          // any thread
bool isPaused() const noexcept { return m_paused.load(std::memory_order_acquire); }

// EeScheduler.cpp
void EeScheduler::requestPause(bool pause)
{
    m_pauseRequested.store(pause, std::memory_order_release);
    m_checkpointPending.store(true, std::memory_order_release);
    m_eventCv.notify_all();
}

// Called on the executor, at the top of run()'s loop right after processPendingEvents().
void EeScheduler::waitWhilePaused()
{
    if (!m_pauseRequested.load(std::memory_order_acquire))
        return;
    const auto started = std::chrono::steady_clock::now();
    m_paused.store(true, std::memory_order_release);
    std::unique_lock lock(m_eventMutex);
    m_eventCv.wait(lock, [this] { return !m_pauseRequested.load(std::memory_order_acquire) ||
                                         m_stopRequested.load(std::memory_order_acquire); });
    // Keep timed events' spacing: alarms and the next vblank move by the time spent paused.
    const auto shift = std::chrono::steady_clock::now() - started;
    for (ScheduledEvent &item : m_deadlines)
        item.hostDeadline += shift;
    updateNextDeadline();
    lock.unlock();
    m_paused.store(false, std::memory_order_release);
}
```

Three more small edits:

- `processPendingEvents()` (:1797–1803): include `m_pauseRequested` in `pendingWork`. Otherwise the reset of `m_checkpointPending` can swallow the request.
- `waitForEvent()` (:2034) and the `wait_until` in `processDueDeadlines()` (:1833): add `m_pauseRequested` to the wake-up predicates, so a pause taken while the game is idle (waiting for vblank, which is most of the time) applies at once.
- Also the guest-side waits that go through `m_eventCv`. Check every `m_eventCv.wait*` call.

### 2. Sound

- `Spu2AudioOutput`: add `setPaused(bool)` that calls raylib's `PauseAudioStream(stream)` or `ResumeAudioStream(stream)`. The queued sound stays in the ring, so on resume it carries on with no gap and no refill wait.
- Without this, the ring would run dry while the game is stopped (an underrun) and then wait for refill on resume: a short silence and a catch-up wobble.

### 3. Rumble

- **Turn the motors off when pausing.** A rumble that was running at the moment of pausing would otherwise keep buzzing for the whole pause. On resume, the game re-sends its actuator values each frame anyway.

### 4. The menu (main thread)

- Open: `combo.open_panel` → `scheduler.requestPause(true)`, `audio.setPaused(true)`, rumble off, show the panel.
- While open: the game gets **no input**. It's paused anyway, but this guards the moments between request and checkpoint. The panel reads the pad itself.
- Close ("Back to game" or B): `audio.setPaused(false)` → `scheduler.requestPause(false)` → `combo.panel_closed()`, so the closing press doesn't reach the game.
- "Quit to the launcher": `requestStop()`. The pause wait already wakes on stop.
- Draw with the debug-UI hook (or a small raylib overlay in the same place), over the last frame. Settings that apply live: volume (`SetAudioStreamVolume`), FXAA, shade boost and CAS (they read `GSConfig` each frame). Others (resolution, widescreen, anisotropic filtering) say "applies next start".
- The perf log will show 0 vblanks/s while paused. Print `[perf] paused` instead, so logs aren't misread.

## Risks to test

1. **Guest code that spins without a checkpoint.** The pause waits until the next one (expected: milliseconds). Measure the request-to-paused delay in the log.
2. **Host-side waits outside the scheduler** (SIF RPC to the IOP, DMA waits) that might block or time out while the IOP is stopped. Pause during loading screens and memory-card saving to check.
3. **A partly drawn frame:** the main loop shows the latest *finished* frame (`latestFrame`), so it should be fine. Check by pausing mid-super and mid-beam-clash.
4. **Movies:** decoding runs on the EE, so it pauses too. Check the picture and sound resume in step.
5. **Long pauses:** 5 minutes, then resume. Vblank re-anchoring plus the deadline shift should mean no burst. Watch the first second's frame rate.
6. **Steam's own overlay or a Deck suspend while paused:** check it resumes cleanly.

## Test plan for the Deck (an automated part runs overnight)

1. Fight: open the menu mid-combo for 10 s. Check the opponent and the round timer didn't move, the sound picks up where it stopped (no underrun logged), and a tap of Select still opens the game's Help.
2. Pause in Dragon Universe flight, during a movie, on a loading screen, on a menu, and while saving.
3. Quit to the launcher from the menu.
4. 5-minute pause, then resume. Check the first second's frame rate and the alarms.
5. Overnight: drive.py opens and closes the menu at random moments, about 500 times across fights and the overworld. Check for no crash or freeze, and the VU1 diff checks stay clean.
6. xxDFWxx's checkpoint: the quick menu mid-fight (beta2-plan.md).

## Estimate

Steps 1–4 are about a day of Deck time, plus a day of testing. The rest of the quick menu (the panel and its settings) is on top of that. The unknown is risk 2: if a host-side wait breaks, it needs a specific fix, and the fallback is "the game gets no input while the menu is open" (no pause), which was the agreed backup.
