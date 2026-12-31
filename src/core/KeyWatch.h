#pragma once
#include "Common.h"
#include <atomic>
#include <functional>

/** fermata 4.2.23: a key watched from a thread of its own, so that a press is seen at once however busy the main thread is (see SpacePresses.h
    for why, and for what is done with it; fermata watches the key that plays and stops - Space unless it was changed).

    The three things that are Windows' own are functions, defined beside the other Windows calls (CoreReservation.cpp, where the development
    check compiles them against stand-in headers). Everywhere else there is nothing to watch: keyIsDown is false, and the two clocks are JUCE's. */
namespace td
{
namespace keywatch
{
    /** Milliseconds on the clock a key message carries (Windows: the tick count). Any thread. */
    juce::uint32 tick() noexcept;
    /** When the message being handled now was made, on that clock (Windows; elsewhere: now). The main thread, while it handles a message. */
    juce::uint32 messageTick() noexcept;
    /** 4.13.1: a key message (a key gone down or up) waits in this thread's queue, not taken from it yet (Windows; elsewhere: no). The main
        thread. Nothing is taken from the queue, and nothing in it is run. */
    bool keyMessagesWaiting() noexcept;
    /** This program is in front and the key - a Windows virtual-key code - is down, with exactly these modifiers. Any thread. */
    bool keyIsDown (int virtualKey, bool ctrl, bool shift, bool alt) noexcept;
    /** The virtual-key code of a JUCE key code, for the keys whose two codes are known to agree: Space, the letters, the digits, and the keys JUCE
        marks as extended (the F keys, the arrows, the keypad ...). 0: not one of them - such a key is not watched (it still works as it always
        has, through the main thread). */
    inline int virtualKeyOf (int juceKeyCode) noexcept
    {
        if (juceKeyCode == 0x20 || (juceKeyCode >= '0' && juceKeyCode <= '9') || (juceKeyCode >= 'A' && juceKeyCode <= 'Z')) return juceKeyCode;
        if ((juceKeyCode & 0x10000) != 0 && (juceKeyCode & 0xffff) > 0 && (juceKeyCode & 0xffff) < 0x100) return juceKeyCode & 0xff;
        return 0;
    }
}

class KeyWatch final : private juce::Thread
{
public:
    KeyWatch() : juce::Thread ("Transport key watch") {}
    ~KeyWatch() override { stop(); }

    /** The key has just gone down (ON THE WATCHER'S THREAD; 'at': keywatch::tick() then). Set before start(). It must do very little. */
    std::function<void (juce::uint32 at)> onPress;
    /** 4.2.32 (optional; ON THE WATCHER'S THREAD, so it may only read what any thread may read): false while a press could do nothing - then
        the key is looked at every kRestMs instead of every kWatchMs. fermata's watcher silences what plays and does nothing else, so with
        nothing playing it used to wake 250 times a second for nothing, all day. Set before start(). */
    std::function<bool()> active;
    static constexpr int kWatchMs = 4, kRestMs = 40;
    /** How long to wait before the key is looked at again. */
    static constexpr int waitFor (bool activeNow) noexcept { return activeNow ? kWatchMs : kRestMs; }

    /** The key to watch (0: none) and its modifiers. Any thread, any time. */
    void setKey (int virtualKey, bool ctrl, bool shift, bool alt) noexcept
    {
        key.store (virtualKey, std::memory_order_relaxed);
        mods.store ((ctrl ? 1 : 0) | (shift ? 2 : 0) | (alt ? 4 : 0), std::memory_order_relaxed);
    }
    void start() { if (! isThreadRunning()) startThread (juce::Thread::Priority::high); }
    void stop()  { stopThread (2000); }

private:
    void run() override
    {
        bool was = true;                                                 // (a key already held when the watch begins is not a press)
        while (! threadShouldExit())
        {
            const int k = key.load (std::memory_order_relaxed), m = mods.load (std::memory_order_relaxed);
            const bool down = k > 0 && keywatch::keyIsDown (k, (m & 1) != 0, (m & 2) != 0, (m & 4) != 0);
            if (down && ! was && onPress) onPress (keywatch::tick());
            was = down;
            wait (waitFor (! active || active()));                       // (a few milliseconds while a press matters: a press is far longer)
        }
    }
    std::atomic<int> key { 0 }, mods { 0 };
};
} // namespace td
