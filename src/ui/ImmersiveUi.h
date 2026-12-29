#pragma once
#include "Uikit.h"
#include "../core/Mixer.h"
#include "../core/Immersive.h"
#include "../core/Project.h"
#include "../core/AdmWriter.h"

namespace td
{
/** 4.3.0 (the immersive mix: docs/IMMERSIVE.md). Asked for on 29 December 2026: "I'd like the mono, stereo or multichannel tracks I already
    have to get 3D panners, all automatable like their stereo/mono counterparts. I'd like this panner to look really top rate and I'd also
    like there to be a sort of master visualiser on the master bus ... that shows where each of the tracks is sat".

    Two things, both drawn from the mixer's own settings (nothing here keeps a copy of the mix):
      ImmersivePanner  where ONE mono or stereo source lands in a surround bus - the panner of an output or of a send. It takes the place of
                       3.39.0's SurroundPanner (a top view and four sliders) wherever that was used.
      RoomView         every source that feeds an immersive mix's encoder bus, in the room, in three dimensions. */
namespace immersiveui
{
/** The colours of the two views (the same in both looks of the mixer: the room is a dark stage). */
inline juce::Colour stage()      { return juce::Colour (0xff0b1118); }
inline juce::Colour stageEdge()  { return juce::Colour (0xff2c3b4c); }
inline juce::Colour gridLine()   { return juce::Colour (0xff1c2835); }
inline juce::Colour speakerOff() { return juce::Colour (0xff46586c); }
inline juce::Colour speakerOn()  { return juce::Colour (0xff5fd0ff); }
inline juce::Colour sourceGold() { return juce::Colour (0xffffc040); }
inline juce::Colour bedViolet()  { return juce::Colour (0xffb48cff); }

/** A soft glow round a point (a radial fade to nothing). */
inline void glow (juce::Graphics& g, juce::Point<float> p, float radius, juce::Colour c, float strength)
{
    if (radius <= 0.5f || strength <= 0.0f) return;
    juce::ColourGradient grad (c.withAlpha (juce::jlimit (0.0f, 1.0f, strength)), p.x, p.y, c.withAlpha (0.0f), p.x + radius, p.y, true);
    g.setGradientFill (grad);
    g.fillEllipse (p.x - radius, p.y - radius, radius * 2.0f, radius * 2.0f);
}

/** How loud a linear level looks, 0 .. 1 (-60 dB and below: 0; 0 dB: 1). */
inline float lit (float linear) noexcept
{
    if (! (linear > 1.0e-3f)) return 0.0f;
    return juce::jlimit (0.0f, 1.0f, 1.0f + 20.0f * std::log10 (linear) / 60.0f);
}
}

struct ImmersivePannerOptions
{
    bool intoEncoder = false;                 // the destination is the encoder bus: the Object / Bed switch is shown
    std::function<void()> routingChanged;     // called when Object / Bed is switched (the engine's plan is rebuilt)
    juce::String sourceName;                  // for the title
};
/** The 3D panner of one output or send into a surround bus. Two views of the room side by side - from above (left-right, front-back) and from
    behind (left-right, height) - each with the bus's speakers, lit by how much of the sound each gets, and the sound as a glowing dot (two for a
    stereo source, joined); drag in either. Beside them: the position in numbers, Size (how far the sound is spread over the speakers), Centre,
    Width (a stereo source), whether left-right follows the channel's own pan, and - into the encoder bus of an immersive mix - whether the
    source is an OBJECT of its own in the Dolby Atmos mix or part of the BED. Everything is applied at once to the send's own settings
    (SendState::panX ...), which is also what an automation lane of the position moves: the dot follows a lane as it plays. */
class ImmersivePanner : public juce::Component, private juce::Timer
{
public:
    using Options = ImmersivePannerOptions;
    /** srcChannels 1 or 2. pans(): the channel's own pan - mono, left, right (-1 .. +1), followed while Follow is ticked.
        alive(): false once the mixer the send belongs to is gone: the panner closes itself without touching the send. */
    ImmersivePanner (SendState& s, BusFormat destFormat, int srcChannels, std::function<std::array<float, 3>()> pans, std::function<void()> changed,
                     std::function<bool()> alive = {}, Options o = {})
        : send (s), format (surround::speakersOf (destFormat)), channels (juce::jlimit (1, 2, srcChannels)), panOf (std::move (pans)), onChanged (std::move (changed)),
          stillThere (std::move (alive)), opt (std::move (o))
    {
        title.setText ((opt.sourceName.isNotEmpty() ? opt.sourceName + "  -  " : juce::String()) + "position in " + surround::name (format), juce::dontSendNotification);
        title.setFont (juce::FontOptions (12.5f, juce::Font::bold));
        title.setColour (juce::Label::textColourId, theme::text);
        addAndMakeVisible (title);

        for (auto* b : { &objectButton, &bedButton })
        {
            b->setClickingTogglesState (true); b->setRadioGroupId (4301);
            b->setColour (juce::TextButton::buttonOnColourId, b == &bedButton ? immersiveui::bedViolet() : immersiveui::sourceGold());
            b->setColour (juce::TextButton::textColourOnId, juce::Colour (0xff14181f));
            addChildComponent (*b);
        }
        objectButton.setButtonText ("Object"); bedButton.setButtonText ("Bed");
        objectButton.setConnectedEdges (juce::Button::ConnectedOnRight); bedButton.setConnectedEdges (juce::Button::ConnectedOnLeft);
        objectButton.setTooltip ("An object: this sound goes into the Dolby Atmos mix on its own, with its position, and every playback system places it for its own speakers.");
        bedButton.setTooltip ("In the bed: this sound is mixed into the bed's speaker channels (7.1.2: one pair of top speakers) here, and goes into the Dolby Atmos mix as part of them. "
                              "A sound high up at the front or the back is then heard between the top speakers, not from one of them.");
        objectButton.onClick = [this] { setBed (false); };
        bedButton.onClick = [this] { setBed (true); };
        objectButton.setVisible (opt.intoEncoder); bedButton.setVisible (opt.intoEncoder);

        follow.setButtonText (channels == 1 ? "Left-right follows the channel's pan" : "Left-right follows the channel's two pans");
        follow.setTooltip ("Ticked: the sound's place from left to right is the channel's own pan (so it lands where the stereo mix has it); drag the dot for front to back and height. "
                           "Not ticked: drag it anywhere. An automation lane of the left-right position unticks it.");
        follow.setColour (juce::ToggleButton::textColourId, theme::text);
        follow.onClick = [this] { send.panFollow.set (follow.getToggleState()); if (! follow.getToggleState()) send.panX.set (currentCentreX()); changedNow(); };
        addAndMakeVisible (follow);

        auto setupSlider = [this] (juce::Slider& sl, juce::Label& cap, juce::Label& val, const juce::String& text, const juce::String& tip)
        {
            sl.setSliderStyle (juce::Slider::LinearHorizontal);
            sl.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
            sl.setRange (0.0, 100.0, 1.0);
            sl.setScrollWheelEnabled (false);
            sl.setTooltip (tip);
            addAndMakeVisible (sl);
            cap.setText (text, juce::dontSendNotification);
            cap.setFont (juce::FontOptions (10.5f, juce::Font::bold));
            cap.setColour (juce::Label::textColourId, theme::dimText);
            addAndMakeVisible (cap);
            val.setFont (juce::FontOptions (10.5f)); val.setJustificationType (juce::Justification::centredRight);
            val.setColour (juce::Label::textColourId, theme::text); addAndMakeVisible (val);
        };
        setupSlider (size, sizeCap, sizeValue, "Size", "How big the sound is: 0 % a point (only the nearest speakers); 100 % everywhere (the same in every speaker)");
        setupSlider (centre, centreCap, centreValue, "Centre", "How much the centre speaker is used for a sound between left and right (0 %: never - left and right make a phantom centre)");
        setupSlider (width, widthCap, widthValue, "Width", "How far apart the two sides of the stereo channel are (100 %: full left and full right)");
        size.onValueChange   = [this] { send.panSpread.set ((float) size.getValue() / 100.0f); changedNow(); };
        centre.onValueChange = [this] { send.panCentre.set ((float) centre.getValue() / 100.0f); changedNow(); };
        width.onValueChange  = [this] { send.panWidth.set ((float) width.getValue() / 100.0f); changedNow(); };
        size.setDoubleClickReturnValue (true, 0.0); centre.setDoubleClickReturnValue (true, 100.0); width.setDoubleClickReturnValue (true, 100.0);
        width.setVisible (channels == 2); widthCap.setVisible (channels == 2); widthValue.setVisible (channels == 2);

        readout.setFont (juce::FontOptions (11.0f)); readout.setColour (juce::Label::textColourId, theme::text);
        readout.setJustificationType (juce::Justification::centredLeft);
        readout.setTooltip ("Where the sound is: left (-100) to right (+100), back (-100) to front (+100), and how high (0 at ear level, 100 overhead)");
        addAndMakeVisible (readout);
        reset.setButtonText ("Front");
        reset.setTooltip ("Back to the front, at ear level, a point, following the channel's pan (as a new output starts)");
        reset.onClick = [this] { const bool bed = send.bed.get(); send.setPanPos (surround::PanPos()); send.bed.set (bed); refresh(); changedNow(); };
        addAndMakeVisible (reset);
        refresh();
        startTimerHz (20);                     // (the channel's pan, or an automation lane, may move the sound while this is open: the dots follow)
        setSize (kTop + kSide + 28, kTop + 30 + 26 + 18);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::row);
        if (gone) return;
        float gains[kMaxBusChannels] = {};
        currentGains (gains);
        float xs[2] = {};
        sourceXs (xs);
        const float y = send.panY.get(), z = hasTop() ? send.panZ.get() : 0.0f, sz = send.panSpread.get();
        const auto dot = send.bed.get() && opt.intoEncoder ? immersiveui::bedViolet() : immersiveui::sourceGold();
        const auto& l = surround::layout (format);

        // ---- from above
        {
            const auto r = topRect();
            g.setColour (immersiveui::stage()); g.fillRoundedRectangle (r, 7.0f);
            g.setColour (immersiveui::stageEdge()); g.drawRoundedRectangle (r, 7.0f, 1.0f);
            const auto in = r.reduced (kPad);
            g.setColour (immersiveui::gridLine());
            for (int i = 1; i < 4; ++i)
            {
                const float t = (float) i / 4.0f;
                g.drawLine (in.getX() + in.getWidth() * t, in.getY(), in.getX() + in.getWidth() * t, in.getBottom(), 1.0f);
                g.drawLine (in.getX(), in.getY() + in.getHeight() * t, in.getRight(), in.getY() + in.getHeight() * t, 1.0f);
            }
            g.setColour (immersiveui::stageEdge()); g.drawRect (in, 1.0f);
            if (hasTop()) { g.setColour (immersiveui::stageEdge().withAlpha (0.7f)); g.drawRect (ceiling (in), 1.0f); }
            g.setColour (theme::dimText.withAlpha (0.75f)); g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
            g.drawText ("FRONT", r.withHeight (13.0f).translated (0.0f, 1.0f), juce::Justification::centred, false);
            g.drawText ("from above", r.withTrimmedTop (r.getHeight() - 13.0f), juce::Justification::centred, false);
            // the listener, in the middle
            g.setColour (immersiveui::stageEdge().brighter (0.4f));
            g.drawEllipse (in.getCentreX() - 4.0f, in.getCentreY() - 4.0f, 8.0f, 8.0f, 1.2f);
            g.fillEllipse (in.getCentreX() - 1.5f, in.getCentreY() - 7.5f, 3.0f, 3.0f);
            for (int c = 0; c < l.count; ++c)
            {
                const auto& s = surround::info (l.spk[c]);
                if (s.lfe || s.phones) continue;
                speaker (g, topPoint (in, s.x, s.y, s.z > 0.5f ? 1.0f : 0.0f), s, gains[c], s.z > 0.5f);
            }
            juce::Point<float> p[2];
            for (int c = 0; c < channels; ++c) p[c] = topPoint (in, xs[c], y, z);
            source (g, p, sz, dot, in.getWidth() * 0.5f);
        }
        // ---- from behind
        {
            const auto r = rearRect();
            g.setColour (immersiveui::stage()); g.fillRoundedRectangle (r, 7.0f);
            g.setColour (immersiveui::stageEdge()); g.drawRoundedRectangle (r, 7.0f, 1.0f);
            const auto in = rearInner();
            g.setColour (immersiveui::gridLine());
            for (int i = 1; i < 4; ++i) g.drawLine (in.getX() + in.getWidth() * (float) i / 4.0f, in.getY(), in.getX() + in.getWidth() * (float) i / 4.0f, in.getBottom(), 1.0f);
            g.drawLine (in.getX(), in.getCentreY(), in.getRight(), in.getCentreY(), 1.0f);
            g.setColour (immersiveui::stageEdge()); g.drawRect (in, 1.0f);
            g.setColour (theme::dimText.withAlpha (0.75f)); g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
            g.drawText (hasTop() ? "from behind  (height)" : "from behind  (no top speakers here)", r.withTrimmedTop (r.getHeight() - 13.0f), juce::Justification::centred, false);
            for (int c = 0; c < l.count; ++c)
            {
                const auto& s = surround::info (l.spk[c]);
                if (s.lfe || s.phones) continue;
                // the speakers of a row share a place from behind: the front ones are drawn (the others light the same spot)
                float lit = gains[c];
                for (int k = 0; k < l.count; ++k)
                {
                    const auto& o = surround::info (l.spk[k]);
                    if (k != c && ! o.lfe && ! o.phones && std::abs (o.x - s.x) < 1.0e-4f && (o.z > 0.5f) == (s.z > 0.5f)) lit = juce::jmax (lit, gains[k]);
                }
                bool first = true;
                for (int k = 0; k < c; ++k)
                {
                    const auto& o = surround::info (l.spk[k]);
                    if (! o.lfe && ! o.phones && std::abs (o.x - s.x) < 1.0e-4f && (o.z > 0.5f) == (s.z > 0.5f)) first = false;
                }
                if (first) speaker (g, rearPoint (in, s.x, s.z > 0.5f ? 1.0f : 0.0f), s, lit, s.z > 0.5f, false);
            }
            juce::Point<float> p[2];
            for (int c = 0; c < channels; ++c) p[c] = rearPoint (in, xs[c], z);
            source (g, p, sz, dot, in.getWidth() * 0.5f);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        auto head = r.removeFromTop (22);
        if (opt.intoEncoder)
        {
            auto sw = head.removeFromRight (124);
            objectButton.setBounds (sw.removeFromLeft (62)); bedButton.setBounds (sw);
            head.removeFromRight (6);
        }
        title.setBounds (head);
        r.removeFromTop (6);
        auto views = r.removeFromTop (kTop);
        topArea = views.removeFromLeft (kTop);
        views.removeFromLeft (10);
        rearArea = views.removeFromTop (kRear);
        views.removeFromTop (6);
        readout.setBounds (views.removeFromTop (18));
        views.removeFromTop (2);
        auto row = [&] (juce::Slider& s, juce::Label& cap, juce::Label& val)
        {
            if (! s.isVisible()) return;
            auto line = views.removeFromTop (21);
            cap.setBounds (line.removeFromLeft (46));
            val.setBounds (line.removeFromRight (38));
            s.setBounds (line);
        };
        row (size, sizeCap, sizeValue);
        row (centre, centreCap, centreValue);
        row (width, widthCap, widthValue);
        r.removeFromTop (6);
        auto foot = r.removeFromTop (22);
        reset.setBounds (foot.removeFromRight (64));
        foot.removeFromRight (6);
        follow.setBounds (foot);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (gone) return;
        dragIn = topRect().contains (e.position) ? 1 : rearRect().contains (e.position) ? 2 : 0;
        if (dragIn != 0) moveTo (e.position);
    }
    void mouseDrag (const juce::MouseEvent& e) override { if (! gone && dragIn != 0) moveTo (e.position); }
    void mouseUp (const juce::MouseEvent&) override { dragIn = 0; }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (gone) return;
        if (topRect().contains (e.position)) { send.panX.set (0.0f); send.panY.set (1.0f); refresh(); changedNow(); }      // back to the front (height and the rest are kept)
        else if (rearRect().contains (e.position)) { send.panZ.set (0.0f); refresh(); changedNow(); }                        // back to ear level
    }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        if (gone || ! hasTop() || ! (topRect().contains (e.position) || rearRect().contains (e.position))) { juce::Component::mouseWheelMove (e, w); return; }
        send.panZ.set (juce::jlimit (0.0f, 1.0f, send.panZ.get() + (w.deltaY > 0.0f ? 0.05f : w.deltaY < 0.0f ? -0.05f : 0.0f)));     // the wheel: higher / lower
        changedNow();
    }

    /** For tools/fit-check: the two views (for a picture of the panner with the sound somewhere telling). */
    juce::Rectangle<int> viewsBounds() const { return topArea.getUnion (rearArea); }

private:
    static constexpr int kTop = 250, kRear = 118, kSide = 190;
    static constexpr float kPad = 20.0f;
    bool hasTop() const { return surround::layout (format).hasTop(); }
    juce::Rectangle<float> topRect() const { return topArea.toFloat(); }
    juce::Rectangle<float> rearRect() const { return rearArea.toFloat(); }
    juce::Rectangle<float> rearInner() const { auto r = rearRect().reduced (kPad, 12.0f); r.removeFromBottom (8.0f); return r; }
    static juce::Rectangle<float> ceiling (juce::Rectangle<float> in) { return in.reduced (in.getWidth() * 0.2f); }
    /** From above: the floor is the outer square, the ceiling an inner one; a sound between them by its height (as it would look from above a room
        whose walls lean in a little). */
    static juce::Point<float> topPoint (juce::Rectangle<float> in, float x, float y, float z)
    {
        const auto c = ceiling (in);
        const juce::Rectangle<float> box (in.getX() + (c.getX() - in.getX()) * z, in.getY() + (c.getY() - in.getY()) * z,
                                          in.getWidth() + (c.getWidth() - in.getWidth()) * z, in.getHeight() + (c.getHeight() - in.getHeight()) * z);
        return { box.getCentreX() + x * box.getWidth() * 0.5f, box.getCentreY() - y * box.getHeight() * 0.5f };
    }
    static juce::Point<float> rearPoint (juce::Rectangle<float> in, float x, float z)
    {
        return { in.getCentreX() + x * in.getWidth() * 0.5f, in.getBottom() - z * in.getHeight() };
    }
    static void speaker (juce::Graphics& g, juce::Point<float> p, const surround::SpeakerInfo& s, float gain, bool top, bool label = true)
    {
        const float on = juce::jlimit (0.0f, 1.0f, gain);
        const auto col = immersiveui::speakerOff().interpolatedWith (immersiveui::speakerOn(), on);
        if (on > 0.02f) immersiveui::glow (g, p, 9.0f + 9.0f * on, immersiveui::speakerOn(), 0.45f * on);
        const juce::Rectangle<float> box (p.x - 5.0f, p.y - 5.0f, 10.0f, 10.0f);
        g.setColour (col);
        if (top) g.drawRoundedRectangle (box, 2.5f, 1.8f); else g.fillRoundedRectangle (box, 2.5f);
        if (! label) return;
        g.setColour (theme::dimText.withAlpha (0.55f + 0.45f * on)); g.setFont (juce::FontOptions (8.0f));
        g.drawText (s.shortName, juce::Rectangle<float> (p.x - 14.0f, p.y + 5.0f, 28.0f, 10.0f), juce::Justification::centred, false);
    }
    void source (juce::Graphics& g, const juce::Point<float>* p, float sz, juce::Colour col, float fullRadius) const
    {
        for (int c = 0; c < channels; ++c)
        {
            if (sz > 0.01f) { g.setColour (col.withAlpha (0.10f + 0.08f * sz)); const float r = 8.0f + fullRadius * sz; g.fillEllipse (p[c].x - r, p[c].y - r, 2 * r, 2 * r); }
            immersiveui::glow (g, p[c], 20.0f, col, 0.55f);
        }
        g.setColour (col);
        if (channels == 2) g.drawLine (juce::Line<float> (p[0], p[1]), 1.5f);
        for (int c = 0; c < channels; ++c)
        {
            g.setColour (col); g.fillEllipse (p[c].x - 6.5f, p[c].y - 6.5f, 13.0f, 13.0f);
            g.setColour (juce::Colours::white.withAlpha (0.85f)); g.drawEllipse (p[c].x - 6.5f, p[c].y - 6.5f, 13.0f, 13.0f, 1.0f);
            if (channels == 2)
            {
                g.setColour (juce::Colour (0xff14181f)); g.setFont (juce::FontOptions (8.5f, juce::Font::bold));
                g.drawText (c == 0 ? "L" : "R", juce::Rectangle<float> (p[c].x - 6.5f, p[c].y - 6.5f, 13.0f, 13.0f), juce::Justification::centred, false);
            }
        }
    }
    void moveTo (juce::Point<float> pt)
    {
        if (dragIn == 1)
        {
            // (the drag is read on the square the sound's height puts it on, so the dot stays under the mouse)
            const auto in = topRect().reduced (kPad);
            const float z = hasTop() ? send.panZ.get() : 0.0f;
            const auto c = ceiling (in);
            const juce::Rectangle<float> box (in.getX() + (c.getX() - in.getX()) * z, in.getY() + (c.getY() - in.getY()) * z,
                                              in.getWidth() + (c.getWidth() - in.getWidth()) * z, in.getHeight() + (c.getHeight() - in.getHeight()) * z);
            send.panY.set (juce::jlimit (-1.0f, 1.0f, (box.getCentreY() - pt.y) / (box.getHeight() * 0.5f)));
            if (! send.panFollow.get()) send.panX.set (juce::jlimit (-1.0f, 1.0f, (pt.x - box.getCentreX()) / (box.getWidth() * 0.5f)));     // (following the pan: only front to back moves)
        }
        else if (dragIn == 2)
        {
            const auto in = rearInner();
            if (hasTop()) send.panZ.set (juce::jlimit (0.0f, 1.0f, (in.getBottom() - pt.y) / in.getHeight()));
            if (! send.panFollow.get()) send.panX.set (juce::jlimit (-1.0f, 1.0f, (pt.x - in.getCentreX()) / (in.getWidth() * 0.5f)));
        }
        changedNow();
    }
    void setBed (bool bed)
    {
        if (send.bed.get() == bed) return;
        send.bed.set (bed);
        refresh();
        if (onChanged) onChanged();
        if (opt.routingChanged) opt.routingChanged();
    }
    std::array<float, 3> pans() const { return panOf ? panOf() : std::array<float, 3> { 0.0f, -1.0f, 1.0f }; }
    void sourceXs (float* xs) const
    {
        const auto p = pans();
        surround::sourceXs (send.panPos(), channels, p[0], p[1], p[2], xs);
    }
    float currentCentreX() const { float xs[2] = {}; sourceXs (xs); return channels == 2 ? 0.5f * (xs[0] + xs[1]) : xs[0]; }
    /** How much of the sound each speaker of the bus gets (a stereo source: its two sides together). A bed source: through the bed. */
    void currentGains (float* out) const
    {
        float xs[2] = {}, m[2 * kMaxBusChannels] = {};
        sourceXs (xs);
        const int n = surround::channels (format);
        const bool bed = opt.intoEncoder && send.bed.get();
        if (! bed) surround::sourceMatrix (format, channels, xs, send.panPos(), m);
        else
        {
            const auto path = immersive::panPath (format, format, true);
            float mb[2 * kMaxBusChannels] = {};
            surround::sourceMatrix (path.panFormat, channels, xs, send.panPos(), mb);
            immersive::multiply (mb, channels, surround::channels (path.panFormat), path.post.data(), n, m);
        }
        for (int j = 0; j < n; ++j)
        {
            float pw = 0.0f;
            for (int c = 0; c < channels; ++c) pw += m[c * n + j] * m[c * n + j];
            out[j] = std::sqrt (pw / (float) channels);
        }
    }
    void refresh()
    {
        follow.setToggleState (send.panFollow.get(), juce::dontSendNotification);
        size.setValue (send.panSpread.get() * 100.0, juce::dontSendNotification);
        centre.setValue (send.panCentre.get() * 100.0, juce::dontSendNotification);
        width.setValue (send.panWidth.get() * 100.0, juce::dontSendNotification);
        width.setEnabled (! send.panFollow.get());
        sizeValue.setText (juce::String (juce::roundToInt (send.panSpread.get() * 100.0f)) + " %", juce::dontSendNotification);
        centreValue.setText (juce::String (juce::roundToInt (send.panCentre.get() * 100.0f)) + " %", juce::dontSendNotification);
        widthValue.setText (juce::String (juce::roundToInt (send.panWidth.get() * 100.0f)) + " %", juce::dontSendNotification);
        objectButton.setToggleState (! send.bed.get(), juce::dontSendNotification); bedButton.setToggleState (send.bed.get(), juce::dontSendNotification);
        auto pc = [] (float v) { const int n = juce::roundToInt (v * 100.0f); return juce::String (n > 0 ? "+" : "") + juce::String (n); };
        readout.setText ("L-R " + pc (currentCentreX()) + "    back-front " + pc (send.panY.get()) + "    height " + juce::String (juce::roundToInt (send.panZ.get() * 100.0f)), juce::dontSendNotification);
        lastShown = shownNow();
        repaint();
    }
    void changedNow() { refresh(); if (onChanged) onChanged(); }
    /** Everything the views show, to see when something else moved it (the channel's pan, an automation lane, the other mix loaded). */
    std::array<float, 10> shownNow() const
    {
        const auto p = pans();
        return { p[0], p[1], p[2], send.panX.get(), send.panY.get(), send.panZ.get(), send.panSpread.get(), send.panCentre.get(), send.panWidth.get(),
                 (send.panFollow.get() ? 1.0f : 0.0f) + (send.bed.get() ? 2.0f : 0.0f) };
    }
    void timerCallback() override
    {
        if (stillThere && ! stillThere())
        {
            gone = true; stopTimer();
            for (auto* c : getChildren()) c->setEnabled (false);
            if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss();
            return;
        }
        if (dragIn == 0 && shownNow() != lastShown) refresh();
    }
    SendState& send; BusFormat format; int channels;
    std::function<std::array<float, 3>()> panOf; std::function<void()> onChanged; std::function<bool()> stillThere;
    Options opt;
    bool gone = false;
    std::array<float, 10> lastShown {};
    juce::Label title, sizeCap, centreCap, widthCap, sizeValue, centreValue, widthValue, readout;
    juce::ToggleButton follow;
    juce::Slider size, centre, width;
    juce::TextButton reset, objectButton, bedButton;
    juce::Rectangle<int> topArea, rearArea;
    int dragIn = 0;
};

/** The room view of an immersive mix: everything that feeds its encoder bus, in the room, in three dimensions - what the Dolby Atmos file will
    hold. The room is a box seen from behind and above the listener (drag to turn it, double-click to put it back); its speakers light with the
    level each is playing; every source is there under its own name and colour: an object as a ball where its panner has it (two for a stereo
    source), glowing with its level; a bed source the same as a diamond; a surround bus as rings on the speakers it plays through. Beside the
    room: the list of sources (object / bed / bus) with their levels, how many objects and bed channels that makes, and the layout the mix is
    heard in. It shows; it changes nothing but that layout. */
class RoomView : public juce::Component, private juce::Timer
{
public:
    /** mixerOf(): the mixer (null once it is gone, or holds no immersive mix any more). setMonitor (format): the layout chosen in the box. */
    RoomView (Project& p, std::function<MixerState*()> mixerOf, std::function<void (BusFormat)> setMonitor)
        : project (p), mixer (std::move (mixerOf)), onMonitor (std::move (setMonitor))
    {
        heardCap.setText ("Heard as", juce::dontSendNotification);
        heardCap.setFont (juce::FontOptions (11.0f, juce::Font::bold)); heardCap.setColour (juce::Label::textColourId, theme::dimText);
        addAndMakeVisible (heardCap);
        heard.setTooltip ("The speaker layout this mix is heard in. An object is placed for that layout (as a player with those speakers would place it); "
                          "a bed and a surround bus are folded down to it. The room's own layout is what the mix is made on.");
        heard.onChange = [this] { if (filling) return; const int i = heard.getSelectedId() - 1; if (juce::isPositiveAndBelow (i, (int) choices.size()) && onMonitor) onMonitor (choices[(size_t) i]); };
        addAndMakeVisible (heard);
        summary.setFont (juce::FontOptions (11.0f)); summary.setColour (juce::Label::textColourId, theme::text);
        summary.setJustificationType (juce::Justification::centredRight);
        addAndMakeVisible (summary);
        setSize (860, 560);
        startTimerHz (20);
        timerCallback();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::row);
        const auto r = roomRect();
        g.setColour (immersiveui::stage()); g.fillRoundedRectangle (r, 8.0f);
        g.setColour (immersiveui::stageEdge()); g.drawRoundedRectangle (r, 8.0f, 1.0f);
        auto* m = mixer ? mixer() : nullptr;
        auto* enc = m != nullptr ? project.encoderBus (*m) : nullptr;
        if (enc == nullptr)
        {
            g.setColour (theme::dimText); g.setFont (juce::FontOptions (13.0f));
            g.drawText ("This mixer holds no immersive mix now.", r, juce::Justification::centred, false);
            return;
        }
        g.saveState();
        g.reduceClipRegion (r.toNearestInt());
        fitRoom();
        const auto room = project.busFormat (*m, enc->busId);
        const auto& l = surround::layout (surround::speakersOf (room));
        // the floor, the walls, the ceiling
        const int kGrid = 8;
        g.setColour (immersiveui::gridLine());
        for (int i = 0; i <= kGrid; ++i)
        {
            const float t = -1.0f + 2.0f * (float) i / (float) kGrid;
            g.drawLine (juce::Line<float> (project3 (t, -1.0f, 0.0f), project3 (t, 1.0f, 0.0f)), 1.0f);
            g.drawLine (juce::Line<float> (project3 (-1.0f, t, 0.0f), project3 (1.0f, t, 0.0f)), 1.0f);
        }
        g.setColour (immersiveui::stageEdge());
        const float cx[4] = { -1.0f, 1.0f, 1.0f, -1.0f }, cy[4] = { 1.0f, 1.0f, -1.0f, -1.0f };
        for (int i = 0; i < 4; ++i)
        {
            const int j = (i + 1) % 4;
            g.drawLine (juce::Line<float> (project3 (cx[i], cy[i], 0.0f), project3 (cx[j], cy[j], 0.0f)), 1.3f);
            g.drawLine (juce::Line<float> (project3 (cx[i], cy[i], 1.0f), project3 (cx[j], cy[j], 1.0f)), 1.0f);
            g.drawLine (juce::Line<float> (project3 (cx[i], cy[i], 0.0f), project3 (cx[i], cy[i], 1.0f)), 1.0f);
        }
        {   // the front wall, a little lighter, with its name; the listener in the middle of the floor
            juce::Path wall;
            wall.startNewSubPath (project3 (-1.0f, 1.0f, 0.0f)); wall.lineTo (project3 (1.0f, 1.0f, 0.0f)); wall.lineTo (project3 (1.0f, 1.0f, 1.0f)); wall.lineTo (project3 (-1.0f, 1.0f, 1.0f)); wall.closeSubPath();
            g.setColour (immersiveui::stageEdge().withAlpha (0.18f)); g.fillPath (wall);
            const auto mid = project3 (0.0f, 1.0f, 0.5f);
            g.setColour (theme::dimText.withAlpha (0.5f)); g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
            g.drawText ("FRONT", juce::Rectangle<float> (mid.x - 40.0f, mid.y - 8.0f, 80.0f, 16.0f), juce::Justification::centred, false);
            const auto head = project3 (0.0f, 0.0f, 0.0f), nose = project3 (0.0f, 0.12f, 0.0f);
            g.setColour (immersiveui::stageEdge().brighter (0.5f));
            g.drawEllipse (head.x - 5.0f, head.y - 5.0f, 10.0f, 10.0f, 1.3f);
            g.drawLine (juce::Line<float> (head, nose), 1.3f);
        }
        // the speakers of the room, lit by what each plays
        for (int c = 0; c < l.count; ++c)
        {
            const auto& s = surround::info (l.spk[c]);
            if (s.phones) continue;
            const float on = immersiveui::lit (enc->chRms[c].get() * 1.4142f);
            const auto p = s.lfe ? project3 (0.45f, 1.0f, 0.0f) : project3 (s.x, s.y, s.z > 0.5f ? 1.0f : 0.0f);
            const auto col = immersiveui::speakerOff().interpolatedWith (immersiveui::speakerOn(), on);
            if (on > 0.02f) immersiveui::glow (g, p, 12.0f + 14.0f * on, immersiveui::speakerOn(), 0.5f * on);
            const juce::Rectangle<float> box (p.x - 6.0f, p.y - 6.0f, 12.0f, 12.0f);
            g.setColour (col);
            if (s.z > 0.5f) g.drawRoundedRectangle (box, 3.0f, 2.0f); else g.fillRoundedRectangle (box, 3.0f);
            g.setColour (theme::dimText.withAlpha (0.6f + 0.4f * on)); g.setFont (juce::FontOptions (9.0f));
            g.drawText (s.shortName, juce::Rectangle<float> (p.x - 16.0f, p.y + 6.0f, 32.0f, 11.0f), juce::Justification::centred, false);
        }
        // the sources: the far ones first, so a near one is drawn over them
        struct Ball { juce::Point<float> at, floor; float depth, level, size; juce::Colour col; juce::String name; bool bed; };
        std::vector<Ball> balls;
        for (auto& s : sources)
        {
            if (s.kind == Shown::Kind::Bus)
            {
                const auto& bl = surround::layout (s.format);
                for (int c = 0; c < bl.count; ++c)
                {
                    const auto& sp = surround::info (bl.spk[c]);
                    if (sp.lfe || sp.phones) continue;
                    const float on = immersiveui::lit (s.chLevel[c] * 1.4142f);
                    const auto p = project3 (sp.x, sp.y, sp.z > 0.5f ? 1.0f : 0.0f);
                    g.setColour (s.colour.withAlpha (0.35f + 0.65f * on));
                    g.drawEllipse (p.x - 10.0f, p.y - 10.0f, 20.0f, 20.0f, 1.5f + 1.5f * on);
                }
                continue;
            }
            for (int c = 0; c < s.channels; ++c)
            {
                Ball b; b.at = project3 (s.x[c], s.y, s.z, &b.depth); b.floor = project3 (s.x[c], s.y, 0.0f);
                b.level = s.level; b.size = s.size; b.col = s.colour; b.bed = s.kind == Shown::Kind::Bed;
                b.name = s.channels == 2 ? s.name + (c == 0 ? " L" : " R") : s.name;
                balls.push_back (b);
            }
        }
        std::stable_sort (balls.begin(), balls.end(), [] (const Ball& a, const Ball& b) { return a.depth > b.depth; });
        for (auto& b : balls)
        {
            g.setColour (b.col.withAlpha (0.35f)); g.drawLine (juce::Line<float> (b.at, b.floor), 1.0f);                // down to the floor: how high it is
            g.setColour (juce::Colours::black.withAlpha (0.45f)); g.fillEllipse (b.floor.x - 6.0f, b.floor.y - 2.5f, 12.0f, 5.0f);
            const float closeness = juce::jlimit (0.75f, 1.3f, kEye / juce::jmax (0.6f, b.depth));
            const float rad = 8.0f * closeness;
            if (b.size > 0.01f) { g.setColour (b.col.withAlpha (0.10f + 0.10f * b.size)); const float hr = rad + fitScale * 0.9f * b.size * closeness; g.fillEllipse (b.at.x - hr, b.at.y - hr, 2 * hr, 2 * hr); }
            immersiveui::glow (g, b.at, rad * (2.0f + 2.5f * b.level), b.col, 0.25f + 0.6f * b.level);
            if (b.bed)
            {
                juce::Path d; d.addQuadrilateral (b.at.x, b.at.y - rad, b.at.x + rad, b.at.y, b.at.x, b.at.y + rad, b.at.x - rad, b.at.y);
                g.setColour (b.col); g.fillPath (d);
                g.setColour (juce::Colours::white.withAlpha (0.8f)); g.strokePath (d, juce::PathStrokeType (1.0f));
            }
            else
            {
                juce::ColourGradient ball (b.col.brighter (0.9f), b.at.x - rad * 0.35f, b.at.y - rad * 0.4f, b.col.darker (0.35f), b.at.x + rad, b.at.y + rad, true);
                g.setGradientFill (ball); g.fillEllipse (b.at.x - rad, b.at.y - rad, 2 * rad, 2 * rad);
                g.setColour (juce::Colours::white.withAlpha (0.75f)); g.drawEllipse (b.at.x - rad, b.at.y - rad, 2 * rad, 2 * rad, 1.0f);
            }
            g.setColour (theme::text.withAlpha (0.92f)); g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
            g.drawText (b.name, juce::Rectangle<float> (b.at.x + rad + 3.0f, b.at.y - 7.0f, 150.0f, 14.0f), juce::Justification::centredLeft, true);
        }
        g.restoreState();
        g.setColour (theme::dimText.withAlpha (0.7f)); g.setFont (juce::FontOptions (9.5f));
        g.drawText ("drag to turn the room - double-click to put it back", r.withTrimmedTop (r.getHeight() - 16.0f).reduced (8.0f, 0.0f), juce::Justification::centredRight, false);

        // the list
        auto list = listRect();
        g.setColour (theme::dimText); g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
        g.drawText ("WHAT FEEDS THE ENCODER BUS", list.removeFromTop (18), juce::Justification::centredLeft, false);
        const int rowH = juce::jlimit (16, 22, sources.empty() ? 22 : (list.getHeight() - 4) / (int) sources.size());
        for (auto& s : sources)
        {
            auto row = list.removeFromTop (rowH);
            if (row.getBottom() > listRect().getBottom()) break;
            auto sw = row.removeFromLeft (16).toFloat().withSizeKeepingCentre (10.0f, 10.0f);
            g.setColour (s.colour);
            if (s.kind == Shown::Kind::Object) g.fillEllipse (sw);
            else if (s.kind == Shown::Kind::Bed) { juce::Path d; d.addQuadrilateral (sw.getCentreX(), sw.getY(), sw.getRight(), sw.getCentreY(), sw.getCentreX(), sw.getBottom(), sw.getX(), sw.getCentreY()); g.fillPath (d); }
            else g.drawEllipse (sw, 1.6f);
            auto meter = row.removeFromRight (46).toFloat().withSizeKeepingCentre (42.0f, 5.0f);
            g.setColour (immersiveui::stage()); g.fillRoundedRectangle (meter, 2.0f);
            g.setColour (s.colour.withAlpha (0.9f)); g.fillRoundedRectangle (meter.withWidth (meter.getWidth() * s.level), 2.0f);
            auto kind = row.removeFromRight (74);
            g.setColour (theme::dimText); g.setFont (juce::FontOptions (10.0f));
            g.drawText (s.kindText, kind, juce::Justification::centredRight, false);
            g.setColour (theme::text); g.setFont (juce::FontOptions (11.0f));
            g.drawText (s.name, row.reduced (2, 0), juce::Justification::centredLeft, true);
        }
        if (sources.empty())
        {
            g.setColour (theme::dimText); g.setFont (juce::FontOptions (11.0f));
            g.drawFittedText ("Nothing goes to the encoder bus yet: switch a strip's OUT on (to Main), or send to the bus.", list.removeFromTop (48), juce::Justification::topLeft, 3);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (10);
        auto top = r.removeFromTop (26);
        heardCap.setBounds (top.removeFromLeft (64));
        heard.setBounds (top.removeFromLeft (150).reduced (0, 1));
        top.removeFromLeft (10);
        top.removeFromRight (76);                                     // (the window's own pin and sun / moon keys sit in this corner)
        summary.setBounds (top);
        r.removeFromTop (8);
        listArea = r.removeFromRight (juce::jlimit (210, 300, r.getWidth() / 3));
        r.removeFromRight (10);
        roomArea = r;
    }
    void mouseDown (const juce::MouseEvent& e) override { turning = roomRect().contains (e.position); yaw0 = yaw; pitch0 = pitch; }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! turning) return;
        yaw = juce::jlimit (-1.3f, 1.3f, yaw0 + (float) e.getDistanceFromDragStartX() * 0.008f);
        pitch = juce::jlimit (0.08f, 1.45f, pitch0 + (float) e.getDistanceFromDragStartY() * 0.006f);
        repaint();
    }
    void mouseUp (const juce::MouseEvent&) override { turning = false; }
    void mouseDoubleClick (const juce::MouseEvent& e) override { if (roomRect().contains (e.position)) { yaw = kYaw; pitch = kPitch; repaint(); } }

    /** For tools/fit-check: the view turned to a given angle (so a picture shows what it should). */
    void setAngles (float newYaw, float newPitch) { yaw = newYaw; pitch = newPitch; repaint(); }
    int sourceCount() const { return (int) sources.size(); }

private:
    static constexpr float kYaw = -0.24f, kPitch = 0.46f;        // as it opens: from behind and above the listener, a little to the right
    static constexpr float kRoomHeight = 1.3f;                   // the room's height, where its width and depth are 2
    static constexpr float kEye = 6.0f;                          // how far the eye is from the middle of the room
    float fitScale = 100.0f, fitX = 0.0f, fitY = 0.0f;
    struct Shown
    {
        enum class Kind { Object, Bed, Bus } kind = Kind::Object;
        juce::String name, kindText; juce::Colour colour;
        int channels = 1; float x[2] = {}, y = 1.0f, z = 0.0f, size = 0.0f, level = 0.0f;
        BusFormat format = BusFormat::Stereo; float chLevel[kMaxBusChannels] = {};
    };
    juce::Rectangle<float> roomRect() const { return roomArea.toFloat(); }
    juce::Rectangle<int> listRect() const { return listArea; }
    /** A place in the room (x left-right, y back-front, z up) on the screen: the room turned by 'yaw' about its upright axis, looked at from
        behind and above ('pitch'), far things a little smaller. 'depth' (optional): how far from the eye, for drawing the far ones first. */
    juce::Point<float> project3 (float x, float y, float z, float* depth = nullptr) const
    {
        float d = 0.0f;
        const auto p = flat (x, y, z, d);
        if (depth != nullptr) *depth = d;
        return { fitX + p.x * fitScale, fitY + p.y * fitScale };
    }
    /** The same before it is fitted to the picture: sideways and downwards as the eye sees them, in the room's own units. */
    juce::Point<float> flat (float x, float y, float z, float& dist) const
    {
        const float zc = (z - 0.5f) * kRoomHeight;                    // centred, in the same units as x and y
        const float cy = std::cos (yaw), sy = std::sin (yaw);
        const float xr = x * cy - y * sy, yr = x * sy + y * cy;       // turned about the upright axis
        const float cp = std::cos (pitch), sp = std::sin (pitch);
        const float fwd = yr * cp - zc * sp;                          // away from the eye
        const float up = yr * sp + zc * cp;
        dist = kEye + fwd;                                            // the eye is behind the listener, well outside the room
        const float k = kEye / juce::jmax (0.5f, dist);
        return { xr * k, -up * k };
    }
    /** Fits the whole room (its eight corners, as they look now) into the picture, with room round it for the speakers' names. */
    void fitRoom()
    {
        float x0 = 1.0e9f, x1 = -1.0e9f, y0 = 1.0e9f, y1 = -1.0e9f, d = 0.0f;
        for (int i = 0; i < 8; ++i)
        {
            const auto p = flat ((i & 1) ? 1.0f : -1.0f, (i & 2) ? 1.0f : -1.0f, (i & 4) ? 1.0f : 0.0f, d);
            x0 = juce::jmin (x0, p.x); x1 = juce::jmax (x1, p.x); y0 = juce::jmin (y0, p.y); y1 = juce::jmax (y1, p.y);
        }
        const auto r = roomRect().reduced (34.0f, 30.0f);
        fitScale = juce::jmax (1.0f, juce::jmin (r.getWidth() / juce::jmax (0.01f, x1 - x0), r.getHeight() / juce::jmax (0.01f, y1 - y0)));
        fitX = r.getCentreX() - 0.5f * (x0 + x1) * fitScale;
        fitY = r.getCentreY() - 0.5f * (y0 + y1) * fitScale;
    }
    void timerCallback() override
    {
        auto* m = mixer ? mixer() : nullptr;
        auto* enc = m != nullptr ? project.encoderBus (*m) : nullptr;
        std::vector<Shown> now;
        juce::String sum;
        std::vector<BusFormat> ch;
        BusFormat heardNow = BusFormat::Stereo;
        if (enc != nullptr)
        {
            const auto room = project.busFormat (*m, enc->busId);
            ch = immersive::monitorChoices (room);
            heardNow = immersive::monitorFormat (room, enc->monitor.load());
            int objects = 0, bedSources = 0, busObjects = 0, busBeds = 0;
            for (auto& s : project.encoderSources (*m))
            {
                Shown sh; sh.name = s.name; sh.colour = chan::of (project, s.id);
                if (s.kind == NodeKind::IntBus && surround::isSurround (s.format))
                {
                    sh.kind = Shown::Kind::Bus; sh.format = s.format; sh.kindText = "bus " + surround::name (s.format);
                    const auto* bs = m->busFor (s.id);
                    float top = 0.0f;
                    for (int c = 0; c < surround::channels (s.format); ++c) { sh.chLevel[c] = bs->chRms[c].get(); top = juce::jmax (top, sh.chLevel[c]); }
                    sh.level = immersiveui::lit (top * 1.4142f);
                    ++busBeds; busObjects += adm::layoutFor (s.format).objects();                    // (as 3.40.0 writes one: a bed, plus an object for each speaker the bed has not got)
                }
                else
                {
                    sh.kind = s.bed ? Shown::Kind::Bed : Shown::Kind::Object;
                    sh.channels = juce::jlimit (1, 2, s.channels);
                    const auto pos = s.send->panPos();
                    if (s.kind == NodeKind::Track) { const auto* st = m->stripFor (s.id); surround::sourceXs (pos, sh.channels, st->pan.get(), st->panL.get(), st->panR.get(), sh.x); sh.level = immersiveui::lit (juce::jmax (st->rmsL.get(), st->rmsR.get()) * 1.4142f); }
                    else                           { const auto* bs = m->busFor (s.id);  surround::sourceXs (pos, sh.channels, 0.0f, -1.0f, 1.0f, sh.x); sh.level = immersiveui::lit (juce::jmax (bs->rmsL.get(), bs->rmsR.get()) * 1.4142f); }
                    sh.y = pos.y; sh.z = pos.z; sh.size = pos.spread;
                    sh.kindText = juce::String (s.bed ? "bed" : "object") + (sh.channels == 2 ? " x 2" : "") + (s.viaOutput ? "" : " (send)");
                    if (s.bed) ++bedSources; else objects += sh.channels;
                }
                now.push_back (std::move (sh));
            }
            sum = "Room " + surround::name (surround::speakersOf (room)) + "      " + juce::String (objects + busObjects) + (objects + busObjects == 1 ? " object" : " objects")
                  + " of 118      " + juce::String (bedSources) + (bedSources == 1 ? " source" : " sources") + " in the bed"
                  + (busBeds > 0 ? "      " + juce::String (busBeds) + (busBeds == 1 ? " surround bus" : " surround buses") : juce::String());
        }
        sources = std::move (now);
        if (summary.getText() != sum) summary.setText (sum, juce::dontSendNotification);
        if (ch != choices)
        {
            choices = ch;
            filling = true;
            heard.clear (juce::dontSendNotification);
            for (size_t i = 0; i < choices.size(); ++i)
                heard.addItem (surround::name (choices[i]) + (i == 0 ? "  (the room)" : juce::String()), (int) i + 1);
            filling = false;
        }
        for (size_t i = 0; i < choices.size(); ++i)
            if (choices[i] == heardNow && heard.getSelectedId() != (int) i + 1) { filling = true; heard.setSelectedId ((int) i + 1, juce::dontSendNotification); filling = false; }
        heard.setEnabled (! choices.empty());
        repaint();
    }
    Project& project;
    std::function<MixerState*()> mixer;
    std::function<void (BusFormat)> onMonitor;
    std::vector<Shown> sources;
    std::vector<BusFormat> choices;
    juce::Label heardCap, summary;
    juce::ComboBox heard;
    juce::Rectangle<int> roomArea, listArea;
    float yaw = kYaw, pitch = kPitch, yaw0 = 0.0f, pitch0 = 0.0f;
    bool turning = false, filling = false;
};
} // namespace td
