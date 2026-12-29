#pragma once
#include "Uikit.h"
#include "../core/Mixer.h"

namespace td
{
/** 3.39.0: the meters of a surround bus - one thin meter per channel, in fermata's channel order (L R C LFE, the surrounds, the wides, the tops,
    the headphones), with a little more room between those groups so they can be told apart. They are drawn on the fader's scale, like the stereo
    meters they replace, so the markings beside the fader still line up. */
class SurroundMeterBank : public juce::Component, public juce::SettableTooltipClient
{
public:
    static constexpr int kMeterW = 4, kGap = 1, kGroupGap = 3;
    void setFormat (BusFormat f)
    {
        if (f == format && meters.size() == surround::channels (f)) return;
        format = f;
        meters.clear();
        for (int c = 0; c < surround::channels (f); ++c)
        {
            auto* m = meters.add (new LevelMeter());
            m->useFaderScale();
            m->setInterceptsMouseClicks (false, false);
            addAndMakeVisible (m);
        }
        juce::StringArray names;
        for (int c = 0; c < surround::channels (f); ++c) names.add (surround::channelLabel (f, c));
        setTooltip (surround::name (f) + " meters, left to right: " + names.joinIntoString (" ") + ". The fader's scale is on their left.");
        resized();
    }
    BusFormat getFormat() const noexcept { return format; }
    /** The width the meters of format f take. */
    static int widthFor (BusFormat f)
    {
        const int n = surround::channels (f);
        int w = n * kMeterW + (n - 1) * kGap;
        for (int c = 1; c < n; ++c) if (group (f, c) != group (f, c - 1)) w += kGroupGap - kGap;
        return w;
    }
    /** Meters placed 'top' to 'bottom' (the fader's travel, plus the clip light above it). */
    void resized() override
    {
        int x = 0;
        for (int c = 0; c < meters.size(); ++c)
        {
            if (c > 0) x += group (format, c) != group (format, c - 1) ? kGroupGap : kGap;
            meters[c]->setBounds (x, 0, kMeterW, getHeight());
            x += kMeterW;
        }
    }
    /** The peak (since the last look) and RMS of each channel, as linear levels. */
    void push (const float* peaks, const float* rms)
    {
        for (int c = 0; c < meters.size(); ++c) meters[c]->setLevel (peaks[c], rms[c]);
    }
    float maxHoldDb() const { float m = -100.0f; for (auto* x : meters) m = juce::jmax (m, x->getHoldDb()); return m; }
    bool anyLatched() const { for (auto* x : meters) if (x->isLatched()) return true; return false; }
    void resetPeaks() { for (auto* x : meters) x->resetPeak(); }
private:
    /** Which group a channel is in: 0 front (L R C LFE), 1 surrounds, 2 wides, 3 tops, 4 headphones. */
    static int group (BusFormat f, int c)
    {
        const auto& l = surround::layout (f);
        if (! juce::isPositiveAndBelow (c, l.count)) return 0;
        using S = surround::Spk;
        switch (l.spk[c])
        {
            case S::L: case S::R: case S::C: case S::LFE: return 0;
            case S::Ls: case S::Rs: case S::Lss: case S::Rss: case S::Lrs: case S::Rrs: return 1;
            case S::Lw: case S::Rw: return 2;
            case S::HpL: case S::HpR: return 4;
            default: return 3;
        }
    }
    BusFormat format = BusFormat::Stereo;
    juce::OwnedArray<LevelMeter> meters;
};

// (3.39.0's SurroundPanner - a top view of the room and four sliders - was here. 4.3.0: the 3D panner took its place everywhere it was used:
//  ImmersivePanner, in ImmersiveUi.h.)

/** 3.39.0: a little round button (a dot in a ring: the room seen from above) that opens a surround panner. */
class SurroundPanButton : public juce::Button
{
public:
    SurroundPanButton() : juce::Button ("Surround position") {}
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto b = getLocalBounds().toFloat().reduced (1.0f);
        const float d = juce::jmin (b.getWidth(), b.getHeight());
        auto c = b.withSizeKeepingCentre (d, d);
        g.setColour (down ? theme::accent.darker (0.3f) : over ? theme::accent.brighter (0.2f) : theme::accent);
        g.drawEllipse (c.reduced (1.0f), 1.5f);
        g.fillEllipse (c.withSizeKeepingCentre (d * 0.32f, d * 0.32f).translated (0.0f, -d * 0.14f));
    }
};
} // namespace td
