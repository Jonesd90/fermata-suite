#pragma once
#include "Common.h"

/** fermata 4.2.23: Space while the screen is busy.

    Reported on 18 December 2026, with the log of it: "I just had a hang, again, where I pressed spacebar and the program didn't stop or pause."
    The log showed the main thread redrawing the edit window and a take window over and over for twelve seconds, each redraw 0.2 to 0.9 s -
    so a press of Space waited its turn behind the drawing; and then: "It's great that the audio never cracks BUT, how can we make sure that the
    spacebar stop & start / play and stop button doesn't stop working mid editing?"

    A press reaches a window as a message, in its turn. Two things went wrong while the turn was long:
      - nothing happened, so the sound played on - now a thread of its own (KeyWatch) watches the key and silences what plays at once
        (AudioEngine::askQuickStop); the main thread finishes the stop when it is free;
      - nothing happened, so the key was pressed again - and when the turn came, both presses were carried out: stop, and start again. Now
        ONE PRESS IS ONE ACTION: a press made while an earlier one had not been answered yet is dropped.

    This is the bookkeeping of that rule, with no window and no thread in it (so it can be tested): times are milliseconds on one clock
    (Windows: the tick count a key message carries). 'answered' is the time up to which every press has been answered - carried out, where
    the user could hear or see it, or dropped. A press made at or before it was made before its predecessor's answer: dropped.

    4.13.1 - THE WATCHER'S OWN PRESS IS KNOWN BY ITS PLACE IN THE QUEUE, NOT BY ITS TIME. Reported on 31 December 2026, with a video and the
    log: "Each time I was pressing the spacebar once there, the program simply paused for a tiny moment and then resumed." Six presses in four
    seconds each stopped the edit and started it again about 0.2 s later. The press the watcher answers still comes to its window as a
    message, and that message was told apart from a NEW press by its time: at or before the watcher's reading (and 32 ms for the two clocks),
    it was the same press. But the time a press's message carries is not the time of the press. A window gets Space as a character message,
    which Windows makes when the key message is taken from the queue - with the time of THAT moment; and a plug-in's window passes Space on
    from a timer, with the timer's time. So whenever the main thread took more than those 32 ms to get to it (42 tracks being drawn, say),
    the press that had stopped the sound looked like a second press, made later - and was carried out: play.
    Now the first press of Space that comes to a window after the watcher's stop IS the watcher's press, however late it comes: messages
    come in the order the keys were pressed, and the watcher only answers a press while something plays - so nothing older can still be on
    its way. It is dropped once ('ownMessage'). Should it never come (a plug-in's window in front, and a tap so short that its timer never
    saw the key down), it stops being waited for when the stop is finished, the key is up and no key message waits in the queue, three looks
    running ('pollOwn') - so the user's next press is not taken for it. */
namespace td
{
struct SpacePresses
{
    using Ms = juce::uint32;
    /** a is later than b (the clock wraps after 49 days: by difference). */
    static bool later (Ms a, Ms b) noexcept { return (juce::int32) (a - b) > 0; }

    /** The watcher silenced what played, for a press it saw at 'at': every press up to then is answered (its own message included, when it
        comes - the stop is finished without it). */
    void watcherStopped (Ms at) noexcept { if (! any || later (at, answered)) { answered = at; any = true; } quick = true; quickAt = at; own = true; ownQuiet = 0; }
    /** The main thread finished a stop the watcher began. */
    void quickStopFinished() noexcept { quick = false; }
    bool quickStopUnfinished() const noexcept { return quick; }
    Ms quickStopAt() const noexcept { return quickAt; }

    /** A press of Space made at 'pressedAt' has come to the main thread: true = carry it out (then call done), false = drop it. */
    bool take (Ms pressedAt) const noexcept { return ! any || later (pressedAt, answered); }
    /** The press was carried out, at 'now': whatever was pressed before now had no answer to go by. */
    void done (Ms now) noexcept { if (! any || later (now, answered)) { answered = now; any = true; } }

    /** 4.13.1: a press of Space has come to a window (after 'finishQuickStop'): true = it is the press the watcher answered - drop it. Once. */
    bool ownMessage() noexcept { if (! own) return false; own = false; return true; }
    bool ownPending() const noexcept { return own; }
    /** 4.13.1: the main thread's look at the keyboard (many times a second): the watcher's press is no longer waited for once the stop is
        finished and, kOwnQuietLooks times running, the key is up and no key message waits in the queue - its message is not coming. */
    void pollOwn (bool keyDown, bool keyMessagesWaiting) noexcept
    {
        if (! own) return;
        if (quick || keyDown || keyMessagesWaiting) { ownQuiet = 0; return; }
        if (++ownQuiet >= kOwnQuietLooks) own = false;
    }
    static constexpr int kOwnQuietLooks = 3;

    /** Whether the watcher may silence what plays for a press it has just seen. Never while a take records (Space stops a recording through
        the main thread, as it always has - nothing new may end a take); not unless something has been playing for a moment (the press that
        STARTED the play is seen by the watcher too, a few milliseconds after the main thread started it); not while the user types, or
        another program or a Windows dialog is in front; not twice. */
    static bool watcherMayStop (bool playing, bool recording, int playedForMs, bool spaceIsTransport, bool alreadyAsked) noexcept
    {
        return playing && ! recording && playedForMs >= kPlayedAtLeastMs && spaceIsTransport && ! alreadyAsked;
    }
    static constexpr int kPlayedAtLeastMs = 250;

private:
    Ms answered = 0, quickAt = 0;
    bool any = false, quick = false;
    bool own = false;                        // 4.13.1: the watcher answered a press whose own message has not come to a window yet
    int ownQuiet = 0;
};
} // namespace td
