#pragma once
#include "Common.h"
#include <algorithm>
#include <vector>

/** fermata 4.2.21: the channels in a picture window's picture.

    Asked for on 15 December 2026, working on a recording of some 48 tracks: "in the harmonizer and retouch window (including the noise mode, or
    any spectrogram view) could we have a 'quick render' option that basically lets the user select one track (mono OR stereo) and it generates
    the spectrogram from that, rather than all of the audio files ... allow the user to select whatever channels they like to contribute to the
    spectrogram, meaning they can simply turn some off if they want to?" And of what a fix then does, on 16 December: "It should go to every
    track that was selected" - every track the window was opened on, whatever the picture is made from.

    Here: which tracks are in (a 0/1 list in the window's own order), the words for it, and how the choice is remembered - as the keys of the
    tracks LEFT OUT, in one line of text kept with the project (Project::windowBounds). A window opened on some of the project's tracks changes
    only what is remembered of those: the others keep theirs. Plain functions, no window: both programs' picture windows use them. */
namespace td
{
/** One entry per track, 1 = in the picture: the tracks named in 'off' are out. Never none of them (then all are in). */
inline std::vector<char> pictureChannels (size_t tracks, const std::vector<juce::Uuid>& ids, const std::vector<juce::Uuid>& off)
{
    std::vector<char> m (tracks, (char) 1);
    for (size_t i = 0; i < tracks && i < ids.size(); ++i) if (std::find (off.begin(), off.end(), ids[i]) != off.end()) m[i] = 0;
    if (std::none_of (m.begin(), m.end(), [] (char c) { return c != 0; })) std::fill (m.begin(), m.end(), (char) 1);
    return m;
}
inline int pictureChannelCount (const std::vector<char>& m) { return (int) std::count_if (m.begin(), m.end(), [] (char c) { return c != 0; }); }
/** "all 48 channels" / "3 of the 48 channels (Flute, Violin 1, Cello)" - up to four names, then how many more. */
inline juce::String pictureChannelsText (const std::vector<char>& m, const juce::StringArray& names)
{
    const int n = (int) m.size(), on = pictureChannelCount (m);
    if (on >= n) return "all " + juce::String (n) + (n == 1 ? " channel" : " channels");
    juce::StringArray shown; int more = 0;
    for (int i = 0; i < n; ++i)
        if (m[(size_t) i] != 0) { if (shown.size() < 4) shown.add (i < names.size() && names[i].isNotEmpty() ? names[i] : "Track " + juce::String (i + 1)); else ++more; }
    return juce::String (on) + " of the " + juce::String (n) + " channels (" + shown.joinIntoString (", ") + (more > 0 ? " and " + juce::String (more) + " more" : juce::String()) + ")";
}

namespace picchan
{
/** The remembered line as its keys (a track's id; for the ReHarmoniSer a track's id, a colon and the channel's number). */
inline juce::StringArray keys (const juce::String& text)
{
    juce::StringArray k; k.addTokens (text, " ", ""); k.removeEmptyStrings(); k.removeDuplicates (false);
    return k;
}
inline juce::StringArray keys (const std::vector<juce::Uuid>& ids) { juce::StringArray k; for (auto& id : ids) k.add (id.toString()); return k; }
inline std::vector<juce::Uuid> ids (const juce::String& text)
{
    std::vector<juce::Uuid> out;
    for (auto& k : keys (text))                                         // (a track's id as Uuid::toString writes it: 32 hex digits - anything else is not one)
        if (k.length() == 32 && k.containsOnly ("0123456789abcdefABCDEF")) { const juce::Uuid id (k); if (! id.isNull()) out.push_back (id); }
    return out;
}
/** A window opened on the channels 'here' now leaves 'off' out: what was remembered of the channels it was NOT opened on stays, what was
    remembered of its own is replaced. The new line ("" = nothing is left out anywhere). */
inline juce::String merged (const juce::String& before, const juce::StringArray& here, const juce::StringArray& off)
{
    juce::StringArray out;
    for (auto& k : keys (before)) if (! here.contains (k)) out.add (k);
    for (auto& k : off) if (here.contains (k) && ! out.contains (k)) out.add (k);
    return out.joinIntoString (" ");
}
} // namespace picchan
} // namespace td
