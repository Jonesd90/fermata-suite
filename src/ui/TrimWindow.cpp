#include "TrimWindow.h"
#include "../core/AudioFormats.h"
#include "../core/EditVersions.h"
#include <limits>
#include "KeyMap.h"

namespace td
{
static constexpr int kRulerH = 22, kGap = 16, kHit = 7;

/** Draws the two waveforms and the crossfade, and handles all the mouse work. */
class TrimWaves : public juce::Component, private juce::Timer
{
public:
    explicit TrimWaves (TrimComponent& o) : owner (o) { startTimerHz (30); }

    void timerCallback() override { const bool on = owner.isAuditioning() || owner.originalPlaying(); if (on || wasPlaying) { wasPlaying = on; repaint(); } }

    void paint (juce::Graphics& g) override
    {
        BusyLabel busyLabel ("drawing the trim window");
        g.fillAll (theme::wave);
        const auto rf = owner.refs();
        if (! rf.ok())
        {
            g.setColour (theme::warn); g.setFont (16.0f);
            g.drawText ("This join no longer exists (the edit changed).", getLocalBounds(), juce::Justification::centred);
            return;
        }
        // At the very start of an edit there is only a piece coming IN (B), at the very end only one going OUT (A).
        const bool hasA = rf.A != nullptr, hasB = rf.B != nullptr;
        const EditRegion& A = hasA ? *rf.A : *rf.B; const EditRegion& B = hasB ? *rf.B : *rf.A;
        const double rate = B.sampleRate;
        const int w = getWidth(), h = getHeight();
        const auto lanes = laneRects();
        const double viewSamples = owner.viewSeconds * rate;
        const double centre = (double) owner.centreSample;
        auto xAt = [&] (double t) { return (float) (w * 0.5 + (t - centre) * w / viewSamples); };
        const double J = (double) owner.refSample;        // the reference line (drag it in the ruler; it changes nothing in the edit)

        ensureCache (A, B, hasA, hasB, w, viewSamples);

        // ---- ruler: milliseconds relative to the join mark
        g.setColour (theme::ruler); g.fillRect (0, 0, w, kRulerH);
        double stepMs = 1000.0;
        for (double s : { 1.0, 2.0, 5.0, 10.0, 20.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0, 20000.0, 30000.0, 60000.0, 120000.0, 300000.0 }) if (s * 0.001 * w / owner.viewSeconds > 70.0) { stepMs = s; break; }
        const double leftMs = (centre - viewSamples * 0.5 - J) / rate * 1000.0, rightMs = (centre + viewSamples * 0.5 - J) / rate * 1000.0;
        g.setFont (11.0f);
        for (double ms = std::floor (leftMs / stepMs) * stepMs; ms <= rightMs + stepMs; ms += stepMs)
        {
            const float x = xAt (J + ms * 0.001 * rate);
            if (x < -60 || x > w + 60) continue;
            g.setColour (theme::grid); g.drawVerticalLine ((int) x, (float) kRulerH - 6, (float) h);
            g.setColour (theme::dimText); g.drawText ((ms > 0 ? "+" : "") + (std::abs (ms) >= 10000.0 ? juce::String (ms / 1000.0, stepMs >= 1000.0 ? 0 : 1) + " s" : juce::String ((int) std::round (ms)) + " ms"), (int) x + 3, 3, 90, 14, juce::Justification::left);
        }

        // ---- lanes
        if (hasA) drawLane (g, lanes.a, cacheA, A, centre, viewSamples, juce::Colour (0xffc4511a), "A  (out)   " + A.takeName, ! hasB);
        else      drawEmptyLane (g, lanes.a, "Nothing comes before this: it is the START of the edit. Below: the fade's left part moves where it begins, its right part where it ends, its middle the whole fade; drag the take beside it to slide the music under the fade");
        if (hasB) drawLane (g, lanes.b, cacheB, B, centre, viewSamples, juce::Colour (0xff1f6f8b), "B  (in)   " + B.takeName, ! hasA);
        else      drawEmptyLane (g, lanes.b, "Nothing comes after this: it is the END of the edit. Above: the fade's left part moves where it begins, its right part where it ends, its middle the whole fade; drag the take beside it to slide the music under the fade");

        // ---- crossfade windows and curves
        const juce::int64 ob = A.fadeOutBegin(), oe = A.fadeOutFinish(), ib = B.fadeInBegin(), ie = B.fadeInFinish();
        auto shade = [&] (juce::int64 a, juce::int64 b, juce::Rectangle<int> lane, juce::Colour c)
        {
            const float x0 = xAt ((double) a), x1 = xAt ((double) b);
            g.setColour (c);
            g.fillRect (juce::Rectangle<float> (x0, (float) lane.getY(), juce::jmax (2.0f, x1 - x0), (float) lane.getHeight()));
        };
        if (hasA) shade (ob, oe, lanes.a, juce::Colour (0x55e8891a));
        if (hasB) shade (ib, ie, lanes.b, juce::Colour (0x552aa0bf));

        auto curve = [&] (juce::int64 a, juce::int64 b, juce::Rectangle<int> lane, bool fadeIn, juce::Colour c)
        {
            const float x0 = xAt ((double) a), x1 = xAt ((double) b);
            g.setColour (c);
            if (b <= a)
            {
                g.drawVerticalLine ((int) x0, (float) lane.getY(), (float) lane.getBottom());     // a hard cut
                return;
            }
            juce::Path p;
            const int steps = 40;
            for (int i = 0; i <= steps; ++i)
            {
                const float x = x0 + (x1 - x0) * (float) i / steps;
                const float gain = EditRegion::fadeGainFor (fadeIn ? B.curve : A.outCurveValue(), (float) i / steps, fadeIn);
                const float y = (float) lane.getBottom() - gain * (float) lane.getHeight();
                if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
            }
            g.strokePath (p, juce::PathStrokeType (2.0f));
        };
        if (hasA) curve (ob, oe, lanes.a, false, juce::Colour (0xffc2410c));
        if (hasB) curve (ib, ie, lanes.b, true,  juce::Colour (0xff0b5c78));

        // handles (the corners you can grab)
        auto handle = [&] (juce::int64 t, float y, juce::Colour c, bool diamond)
        {
            const float x = xAt ((double) t);
            g.setColour (c);
            if (diamond) { juce::Path d; d.addTriangle (x - 5, y, x, y - 5, x + 5, y); d.addTriangle (x - 5, y, x, y + 5, x + 5, y); g.fillPath (d); }
            else g.fillRect (x - 4.0f, y - 4.0f, 8.0f, 8.0f);
            g.setColour (theme::wellDark); g.drawRect (x - 4.0f, y - 4.0f, 8.0f, 8.0f, 1.0f);
        };
        const float yA = (float) lanes.a.getY() + 8.0f, yB = (float) lanes.b.getBottom() - 8.0f, yM = (float) (lanes.a.getBottom() + lanes.b.getY()) * 0.5f;
        if (hasA) { handle (ob, yA, juce::Colour (0xffc2410c), false); handle (oe, yA, juce::Colour (0xffc2410c), false); }
        if (hasB) { handle (ib, yB, juce::Colour (0xff0b5c78), false); handle (ie, yB, juce::Colour (0xff0b5c78), false); }
        if (hasA && hasB) { handle (juce::jmin (ob, ib), yM, theme::text, true); handle (juce::jmax (oe, ie), yM, theme::text, true); }

        // ---- 4.12.0: at the start and the end of the edit, the part of the fade the mouse is over (or has hold of) is lit and named - a fade a few
        // pixels wide is three places to take hold of, some of them beside it, and which is which has to be seen before the press
        if (hasA != hasB)
        {
            const Mode lit = mode != Mode::None ? mode : hover;
            const auto lane = hasA ? lanes.a : lanes.b;
            const float x0 = xAt ((double) (hasA ? ob : ib)), x1 = xAt ((double) (hasA ? oe : ie));
            const float top = (float) lane.getY(), hgt = (float) lane.getHeight();
            const int ty = lane.getY() + 20;
            g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
            g.setColour (theme::text);
            if (lit == Mode::OutStart || lit == Mode::InStart)
            {
                g.fillRect (x0 - 1.0f, top, 2.0f, hgt);
                g.drawText ("fade begins", (int) x0 - 96, ty, 90, 14, juce::Justification::right);
            }
            else if (lit == Mode::OutEnd || lit == Mode::InEnd)
            {
                g.fillRect (x1 - 1.0f, top, 2.0f, hgt);
                g.drawText ("fade ends", (int) x1 + 6, ty, 90, 14, juce::Justification::left);
            }
            else if (lit == Mode::OutBody || lit == Mode::InBody)
            {
                g.drawRect (juce::Rectangle<float> (x0 - 1.0f, top, juce::jmax (3.0f, x1 - x0 + 2.0f), hgt), 2.0f);
                g.drawText ("whole fade", (int) ((x0 + x1) * 0.5f) - 50, ty, 100, 14, juce::Justification::centred);
            }
            else if (lit == Mode::SlipA || lit == Mode::SlipB)
                g.drawText ("slide the music under the fade", lane.getX() + 8, lane.getBottom() - 18, 260, 14, juce::Justification::left);
        }

        // ---- markers: A's out point, B's in point, and the join mark (the reference, it never moves by itself)
        const float ax = xAt ((double) A.endSample()), bx = xAt (hasB ? (double) B.startSample : (double) A.endSample());
        g.setColour (juce::Colour (0xffc2410c));
        if (hasA) for (int y = lanes.a.getY(); y < lanes.a.getBottom(); y += 6) g.fillRect (ax - 1.0f, (float) y, 2.0f, 3.0f);
        g.setColour (juce::Colour (0xff1f6f8b));
        if (hasB) for (int y = lanes.b.getY(); y < lanes.b.getBottom(); y += 6) g.fillRect (bx - 1.0f, (float) y, 2.0f, 3.0f);
        g.setColour (theme::text);
        const float jx = xAt (J);
        g.fillRect (jx - 0.5f, (float) kRulerH, 1.0f, (float) (h - kRulerH));
        { juce::Path flag; flag.addTriangle (jx - 6.0f, (float) kRulerH - 9.0f, jx + 6.0f, (float) kRulerH - 9.0f, jx, (float) kRulerH); g.fillPath (flag); }     // the grip: drag it in the ruler
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText (hasA && hasB ? "join" : hasB ? "start" : "end", (int) jx + 4, h - 16, 40, 14, juce::Justification::left);

        // ---- 'play original A / B': a playhead moves through that take's own stream, over the edit point
        if (const auto& app = owner.getApp(); app.isPlaying() && app.playInfo.kind == AppContext::PlayInfo::Kind::Other)
            for (int side = 0; side < 2; ++side)
            {
                const bool isA = side == 0;
                if ((isA && ! hasA) || (! isA && ! hasB)) continue;
                const EditRegion& R = isA ? A : B;
                if (app.playInfo.id != R.id) continue;
                const double src = (app.playInfo.startSeconds + app.playedSeconds()) * R.sampleRate;       // where in the take's own file
                const float x = xAt ((double) R.startSample + src - (double) R.srcIn);
                const auto lane = isA ? lanes.a : lanes.b;
                g.setColour (theme::playhead); g.fillRect (x - 1.0f, (float) lane.getY(), 2.0f, (float) lane.getHeight());
                wasPlaying = true;
            }

        // ---- playhead while auditioning
        if (owner.isAuditioning())
        {
            const double ph = owner.getApp().playheadSeconds();
            if (ph >= 0)
            {
                g.setColour (theme::playhead);
                g.fillRect (xAt (ph * rate) - 1.0f, (float) kRulerH, 2.0f, (float) (h - kRulerH));
                wasPlaying = true;
            }
        }
        // ---- 4.2.24: where the shuttle dial was left - it starts from here the next time it is taken hold of (a broken line; nothing while it plays)
        if (double place = 0.0; ! owner.getApp().isPlaying())
        {
            const int what = owner.shuttleParked (place);
            if (what >= 0 && (what == 0 || (what == 1 && hasA) || (what == 2 && hasB)))
            {
                const EditRegion& R = what == 1 ? A : B;
                const float x = what == 0 ? xAt (place * rate) : xAt ((double) R.startSample + place - (double) R.srcIn);
                const auto lane = what == 0 ? juce::Rectangle<int> (0, kRulerH, w, h - kRulerH) : what == 1 ? lanes.a : lanes.b;
                g.setColour (theme::playhead.withAlpha (0.7f));
                for (int y = lane.getY(); y < lane.getBottom(); y += 8) g.fillRect (x - 0.5f, (float) y, 1.5f, 4.0f);
            }
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        auto* ed = owner.edit();
        const int k = owner.joinIndex();
        mode = Mode::None;
        if (ed == nullptr || k < 0) return;
        if (e.y < kRulerH)
        {
            if (std::abs ((float) e.x - refX()) <= kHit + 3) { mode = Mode::RefLine; return; }       // the grip of the join reference line: drag to move it (nothing is edited)
            mode = Mode::Ruler; setCentreFromX (e.x); return;                                       // elsewhere in the ruler: click (or drag) to put the centre line there; zooming then keeps it in the middle
        }
        mode = hit (e.getPosition());
        if (mode == Mode::None)
        {
            const auto lanes = laneRects();                          // the dark band between the two waveforms: drag to look at another part (nothing is edited)
            if (e.y >= lanes.a.getBottom() && e.y < lanes.b.getY()) { mode = Mode::Pan; panBase = owner.centreSample; }
            return;
        }
        regions0 = ed->regions; riders0.emplace (*ed);
        panBase = owner.centreSample;                                // (4.6.0: the view as the drag began - the take sliding under the start moves it)
        downT = timeAtX (e.x);                                       // 3.20.0: where the drag began on the timeline (the view may move during it)
        beginDragAutoRepeat (30);                                    // (held still at an edge, the drag carries on: the view keeps moving)
        owner.getApp().stopPlayback();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        auto* ed = owner.edit();
        const int k = owner.joinIndex();
        if (ed != nullptr && k >= 0 && mode == Mode::Ruler) { setCentreFromX (e.x); return; }
        if (ed != nullptr && k >= 0 && mode == Mode::RefLine)
        {
            const double rt = ed->sampleRate > 0 ? ed->sampleRate : 48000.0;
            const double t = (double) owner.centreSample + (e.x - getWidth() * 0.5) * owner.viewSeconds * rt / juce::jmax (1, getWidth());
            owner.refSample = juce::jlimit ((juce::int64) 0, juce::jmax ((juce::int64) 0, ed->lengthSamples()), (juce::int64) std::llround (t));
            owner.viewMoved(); owner.refMoved();
            return;
        }
        if (ed != nullptr && k >= 0 && mode == Mode::Pan)
        {
            const double rt = ed->sampleRate > 0 ? ed->sampleRate : 48000.0;
            const double dS = e.getDistanceFromDragStartX() * owner.viewSeconds * rt / juce::jmax (1, getWidth());
            owner.centreSample = owner.clampCentre ((double) panBase - dS);     // drag right: the view moves left (3.20.0: as far as the takes go)
            owner.viewMoved();
            return;
        }
        if (ed == nullptr || k < 0 || mode == Mode::None || regions0.size() != ed->regions.size()) return;
        const double rate = ed->sampleRate > 0 ? ed->sampleRate : 48000.0;
        const bool hasA = k >= 1, hasB = k < (int) ed->regions.size();
        if (mode == Mode::SlipB && ! hasA && hasB)
        {
            // 4.6.0: the take slides under the START of the edit. Nothing on the timeline moves: the fade-in goes the other way along the take by as
            // much (dragged right, the music comes later after the fade: more of the take before it is heard), and the view goes with the take, so
            // on the screen the fade stays where it is and the sound moves under it. As far as the take has sound before the fade. When the mouse
            // lets go the piece is made to begin where its fade begins (dragFinished), and the edit begins at 0:00 with it, as ever.
            auto& B = ed->regions.front(); const auto& B0 = regions0.front();
            juce::int64 floor = 0;
            for (auto& f : B0.files) floor = juce::jmax (floor, f.fileStart);
            const double most = B0.inStart + (double) juce::jmax ((juce::int64) 0, B0.srcIn - floor) / rate;
            double d = (double) e.getDistanceFromDragStartX() * owner.viewSeconds / (double) juce::jmax (1, getWidth());      // seconds, right = more before the music
            if (d > most)
            {
                d = most;
                owner.getApp().setNotice ("The take cannot slide any further that way: it has no more sound before the music (" + juce::String (most * 1000.0, 0) + " ms more is all there was).");
            }
            // (4.12.0: nor so far the other way that the fade-in would run into the piece's fade-out, or the join after it, and push that along)
            if (const double later = juce::jmax (0.0, ((double) B0.length() / rate + juce::jmin (0.0, B0.outStart)) - B0.inEnd); d < -later)
            {
                d = -later;
                owner.getApp().setNotice ("The take cannot slide any further that way: the fade-in would run into what comes after it.");
            }
            B.inStart = B0.inStart - d; B.inEnd = B0.inEnd - d;
            ed->clampFades (0);
            owner.centreSample = owner.clampCentre ((double) panBase - (B0.inStart - B.inStart) * rate);
            owner.viewMoved();
            owner.dragChanged();
            return;
        }
        if (mode == Mode::SlipA && hasA && ! hasB)
        {
            // 4.12.0 (asked for on 31 December 2026: "clicking on the actual audio stream should allow the user to move the audio clip relative
            // to the fade ... the result, when clicking accept, is that the audio clip actually maintains its position and the fade moves, but
            // in terms of how it interfaces with the user in the Trim Window, it would be nice to be able to move the audio clip along to the
            // position with the fade"): the take slides under the END of the edit, as it does under the start. Nothing on the timeline moves:
            // the fade-out goes the other way along the take by as much, and the view goes with the take, so on the screen the fade stays where
            // it is and the sound moves under it. When the mouse lets go the piece is made to end where its fade ends (dragFinished).
            auto& A = ed->regions.back(); const auto& A0 = regions0.back();
            double mostLeft = 0.0, mostRight = 0.0;
            trimcopy::endSlideRange (A0, mostLeft, mostRight);
            double d = (double) e.getDistanceFromDragStartX() * owner.viewSeconds / (double) juce::jmax (1, getWidth());      // seconds, right = the fade comes earlier in the music
            if (d > mostRight)
            {
                d = mostRight;
                owner.getApp().setNotice ("The take cannot slide any further that way: the fade-out would run into what comes before it.");
            }
            else if (d < -mostLeft)
            {
                d = -mostLeft;
                owner.getApp().setNotice ("The take cannot slide any further that way: it has no more sound after the fade (" + juce::String (mostLeft * 1000.0, 0) + " ms more is all there was).");
            }
            A.outStart = A0.outStart - d; A.outEnd = A0.outEnd - d;
            ed->clampFades ((int) ed->regions.size() - 1);
            owner.centreSample = owner.clampCentre ((double) panBase - (A0.outStart - A.outStart) * rate);
            owner.viewMoved();
            owner.dragChanged();
            return;
        }
        if ((! hasA || ! hasB) && (mode == Mode::SlipA || mode == Mode::SlipB || mode == Mode::MidStart || mode == Mode::MidEnd || mode == Mode::MidBody)) return;
        // 3.20.0: near the left or right edge (or past it) the view moves along, faster the further out, so a fade or a take can be taken far from where
        // it was while zoomed in; the drag is measured on the timeline, so it follows the view
        if (const int edgeW = 28; std::abs (e.getDistanceFromDragStartX()) > 3 && (e.x < edgeW || e.x > getWidth() - edgeW))       // (not for a handle that only lies near the edge)
          if (! (mode == Mode::SlipB && ! hasA))
        {
            const double over = e.x < edgeW ? (double) (e.x - edgeW) : (double) (e.x - (getWidth() - edgeW));       // negative on the left
            owner.centreSample = owner.clampCentre ((double) owner.centreSample + juce::jlimit (-1.0, 1.0, over / edgeW) * owner.viewSeconds * rate * 0.04);
            owner.viewMoved();
        }
        const double dSamples = timeAtX (e.x) - downT;
        const double dSec = dSamples / rate;

        if (mode == Mode::SlipA || mode == Mode::SlipB)
        {
            EditDef tmp; tmp.sampleRate = ed->sampleRate; tmp.regions = regions0;
            const auto want = (juce::int64) std::llround (dSamples);
            const auto did = mode == Mode::SlipA ? tmp.slipOut (k, want, owner.slipLeft()) : tmp.slipIn (k, want, owner.slipRight());
            if (did != want) owner.getApp().setNotice (juce::String (mode == Mode::SlipA ? "A" : "B") + " cannot slide any further that way: the take runs out of audio there (" + juce::String (std::abs (did) / rate * 1000.0, 0) + " ms is the most)");
            ed->regions = tmp.regions;
            // 3.47.0 (decided 10 November 2026): what lies over the music that slides goes with it - the markers, comment flags, overdubs, marks
            // 1 / 2 (from where they were when the drag began; one whose music the join has now cut off stays where it was)
            if (riders0) riders0->carry (*ed);
        }
        else
        {
            auto& A = ed->regions[(size_t) (hasA ? k - 1 : k)]; auto& B = ed->regions[(size_t) (hasB ? k : k - 1)];
            const auto& A0 = regions0[(size_t) (hasA ? k - 1 : k)]; const auto& B0 = regions0[(size_t) (hasB ? k : k - 1)];
            auto start = [] (double& s, double& en, double s0, double e0, double d) { s = juce::jmin (s0 + d, e0); en = e0; };
            auto finish = [] (double& s, double& en, double s0, double e0, double d) { s = s0; en = juce::jmax (e0 + d, s0); };
            auto body = [] (double& s, double& en, double s0, double e0, double d) { s = s0 + d; en = e0 + d; };
            // 4.12.0: the WHOLE fade of the start or the end of the edit keeps its length: it stops where its take has no more sound, and
            // where it would run into the piece's other fade (the limits squeezed it there, or pushed the other fade along)
            double dBody = dSec;
            if (mode == Mode::OutBody && ! hasB)
            {
                double later = 0.0, earlier = 0.0;
                trimcopy::endSlideRange (A0, later, earlier);
                dBody = juce::jlimit (-earlier, later, dSec);
            }
            else if (mode == Mode::InBody && ! hasA)
            {
                juce::int64 floor = 0;
                for (auto& f : B0.files) floor = juce::jmax (floor, f.fileStart);
                const double earlier = juce::jmax (0.0, B0.inStart + (double) juce::jmax ((juce::int64) 0, B0.srcIn - floor) / rate);
                const double later = juce::jmax (0.0, ((double) B0.length() / rate + juce::jmin (0.0, B0.outStart)) - B0.inEnd);
                dBody = juce::jlimit (-earlier, later, dSec);
            }
            switch (mode)
            {
                case Mode::OutStart: start  (A.outStart, A.outEnd, A0.outStart, A0.outEnd, dSec); break;
                case Mode::OutEnd:   finish (A.outStart, A.outEnd, A0.outStart, A0.outEnd, dSec); break;
                case Mode::OutBody:  body   (A.outStart, A.outEnd, A0.outStart, A0.outEnd, dBody); break;
                case Mode::InStart:  start  (B.inStart, B.inEnd, B0.inStart, B0.inEnd, dSec); break;
                case Mode::InEnd:    finish (B.inStart, B.inEnd, B0.inStart, B0.inEnd, dSec); break;
                case Mode::InBody:   body   (B.inStart, B.inEnd, B0.inStart, B0.inEnd, dBody); break;
                case Mode::MidStart: start  (A.outStart, A.outEnd, A0.outStart, A0.outEnd, dSec); start  (B.inStart, B.inEnd, B0.inStart, B0.inEnd, dSec); break;
                case Mode::MidEnd:   finish (A.outStart, A.outEnd, A0.outStart, A0.outEnd, dSec); finish (B.inStart, B.inEnd, B0.inStart, B0.inEnd, dSec); break;
                case Mode::MidBody:  body   (A.outStart, A.outEnd, A0.outStart, A0.outEnd, dSec); body   (B.inStart, B.inEnd, B0.inStart, B0.inEnd, dSec); break;
                default: break;
            }
            if (hasA) ed->clampFades (k - 1);
            if (hasB) ed->clampFades (k);
        }
        owner.dragChanged();
    }

    void setCentreFromX (int x)
    {
        auto* ed = owner.edit();
        if (ed == nullptr) return;
        const double rt = ed->sampleRate > 0 ? ed->sampleRate : 48000.0;
        const double t = (double) owner.centreSample + (x - getWidth() * 0.5) * owner.viewSeconds * rt / juce::jmax (1, getWidth());
        owner.centreSample = owner.clampCentre (t);
        owner.viewMoved();
    }

    /** The edit timeline sample under x, with the view as it is now. */
    double timeAtX (double x) const
    {
        auto* ed = owner.edit();
        const double rt = ed != nullptr && ed->sampleRate > 0 ? ed->sampleRate : 48000.0;
        return (double) owner.centreSample + (x - getWidth() * 0.5) * owner.viewSeconds * rt / juce::jmax (1, getWidth());
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (mode == Mode::RefLine) { owner.centreSample = owner.refSample; owner.viewMoved(); }          // the view re-centres on the new reference line, so zooming stays on it
        else if (mode != Mode::None && mode != Mode::Pan && mode != Mode::Ruler) owner.dragFinished();
        mode = Mode::None; riders0.reset();
    }

    void mouseExit (const juce::MouseEvent&) override { clearHover(); }

    void mouseMove (const juce::MouseEvent& e) override
    {
        if (e.y < kRulerH) { setHover (Mode::None); setMouseCursor (std::abs ((float) e.x - refX()) <= kHit + 3 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::PointingHandCursor); return; }
        const auto lanes = laneRects();
        const Mode over = hit (e.getPosition());
        setHover (over);
        const auto rfNow = owner.refs();
        const bool atEdge = rfNow.ok() && (rfNow.A == nullptr) != (rfNow.B == nullptr);        // (the start or the end of the edit: one fade, three parts)
        if (over == Mode::None && e.y >= lanes.a.getBottom() && e.y < lanes.b.getY()) { setMouseCursor (juce::MouseCursor::DraggingHandCursor); return; }
        switch (over)
        {
            case Mode::SlipA: case Mode::SlipB:                       setMouseCursor (juce::MouseCursor::LeftRightResizeCursor); break;
            case Mode::OutStart: case Mode::InStart:                  setMouseCursor (atEdge ? juce::MouseCursor::LeftEdgeResizeCursor  : juce::MouseCursor::LeftRightResizeCursor); break;
            case Mode::OutEnd:   case Mode::InEnd:                    setMouseCursor (atEdge ? juce::MouseCursor::RightEdgeResizeCursor : juce::MouseCursor::LeftRightResizeCursor); break;
            case Mode::MidStart: case Mode::MidEnd:
                                                                       setMouseCursor (juce::MouseCursor::LeftRightResizeCursor); break;
            case Mode::OutBody: case Mode::InBody: case Mode::MidBody: setMouseCursor (juce::MouseCursor::DraggingHandCursor); break;
            default:                                                   setMouseCursor (juce::MouseCursor::NormalCursor); break;
        }
    }

    void invalidate() { cacheKey = {}; repaint(); }
    float extraZoom = 1.0f;                                  // the . and , keys
    /** For tools/fit-check only: how many lane-halves a full-scale sample is drawn (the fixed size times the chosen one), and the cache made now. */
    float checkSize() const { return scale * extraZoom; }
    void checkBuild() { juce::Image img (juce::Image::ARGB, juce::jmax (1, getWidth()), juce::jmax (1, getHeight()), true); juce::Graphics g (img); paint (g); }
    float shape = 1.0f;                                      // 3.27.0: compressed waveforms (waveshape; 1 = plain)

private:
    float refX() const { const double vs = juce::jmax (1.0, owner.viewSeconds * (owner.edit() != nullptr && owner.edit()->sampleRate > 0 ? owner.edit()->sampleRate : 48000.0));
                         return (float) (getWidth() * 0.5 + ((double) owner.refSample - (double) owner.centreSample) * getWidth() / vs); }
    enum class Mode { None, Pan, Ruler, RefLine, SlipA, SlipB, OutStart, OutEnd, OutBody, InStart, InEnd, InBody, MidStart, MidEnd, MidBody };
    Mode hover = Mode::None;                                 // 4.12.0: what a press would take hold of, where the mouse is now
    /** 4.12.0: what the mouse is over - at the start and the end of the edit that part of the fade is lit and named, before anything is pressed. */
    void setHover (Mode m) { if (m != hover) { hover = m; repaint(); } }
    void clearHover() { setHover (Mode::None); }
    struct Lanes { juce::Rectangle<int> a, b; };
    struct Cache { std::vector<float> lo, hi; };
    struct Key { int flags = 0; int w = -1; double view = 0; juce::int64 t0 = 0, aStart = 0, aIn = 0, bStart = 0, bIn = 0; int stamp = -1;
                 bool operator== (const Key& o) const { return flags == o.flags && w == o.w && view == o.view && t0 == o.t0 && aStart == o.aStart && aIn == o.aIn && bStart == o.bStart && bIn == o.bIn && stamp == o.stamp; } };

    Lanes laneRects() const
    {
        const int laneH = (getHeight() - kRulerH - kGap) / 2;
        return { juce::Rectangle<int> (0, kRulerH, getWidth(), laneH), juce::Rectangle<int> (0, kRulerH + laneH + kGap, getWidth(), laneH) };
    }

    /** What would a mouse press at p grab? */
    Mode hit (juce::Point<int> p) const
    {
        const auto rf = owner.refs();
        if (! rf.ok()) return Mode::None;
        const bool hasA = rf.A != nullptr, hasB = rf.B != nullptr;
        const EditRegion& A = hasA ? *rf.A : *rf.B; const EditRegion& B = hasB ? *rf.B : *rf.A;
        const double rate = B.sampleRate, viewSamples = owner.viewSeconds * rate, centre = (double) owner.centreSample;
        auto xAt = [&] (double t) { return (float) (getWidth() * 0.5 + (t - centre) * getWidth() / viewSamples); };
        const auto lanes = laneRects();
        const float ob = xAt ((double) A.fadeOutBegin()), oe = xAt ((double) A.fadeOutFinish()), ib = xAt ((double) B.fadeInBegin()), ie = xAt ((double) B.fadeInFinish());
        const float x = (float) p.x;
        auto nearTo = [&] (float a) { return std::abs (x - a) <= kHit; };
        auto inside = [&] (float a, float b) { return x >= juce::jmin (a, b) - kHit && x <= juce::jmax (a, b) + kHit; };

        const int yA = lanes.a.getCentreY(), yB = lanes.b.getCentreY();
        if (p.y < lanes.a.getY() || p.y >= lanes.b.getBottom()) return Mode::None;

        // 4.12.0 (asked for on 31 December 2026: "I think I may have asked for something I don't want before" - 4.6.0 had made the fade's lower
        // half its beginning and its upper half its end). At the START and at the END of the edit alike: the fade's left part moves where it
        // begins, its right part where it ends, its middle the whole fade without changing its length - with room for all three however short
        // the fade is (trimcopy::fadePartAt) - and anywhere else on the take slides the take under the fade (4.6.0 at the start; now at the end
        // as well).
        if (! hasA)
        {
            if (! lanes.b.contains (p)) return Mode::None;
            switch (trimcopy::fadePartAt (x, ib, ie))
            {
                case trimcopy::FadePart::begins: return Mode::InStart;
                case trimcopy::FadePart::ends:   return Mode::InEnd;
                case trimcopy::FadePart::whole:  return Mode::InBody;
                default:                         return Mode::SlipB;
            }
        }
        if (! hasB)
        {
            if (! lanes.a.contains (p)) return Mode::None;
            switch (trimcopy::fadePartAt (x, ob, oe))
            {
                case trimcopy::FadePart::begins: return Mode::OutStart;
                case trimcopy::FadePart::ends:   return Mode::OutEnd;
                case trimcopy::FadePart::whole:  return Mode::OutBody;
                default:                         return Mode::SlipA;
            }
        }
        if (p.y < yA || (! hasB))                                      // top half of A: the out-fade on its own
        {
            if (! hasA) return Mode::None;
            if (oe - ob > 1.0f) { if (nearTo (ob)) return Mode::OutStart; if (nearTo (oe)) return Mode::OutEnd; if (x > ob && x < oe) return Mode::OutBody; }
            else if (nearTo (ob)) return Mode::OutBody;
        }
        else if (p.y >= yB || ! hasA)                                  // bottom half of B: the in-fade on its own
        {
            if (ie - ib > 1.0f) { if (nearTo (ib)) return Mode::InStart; if (nearTo (ie)) return Mode::InEnd; if (x > ib && x < ie) return Mode::InBody; }
            else if (nearTo (ib)) return Mode::InBody;
        }
        else if (hasA && hasB)                                         // in between: both fades together
        {
            const float s0 = juce::jmin (ob, ib), e1 = juce::jmax (oe, ie);
            if (nearTo (ob) || nearTo (ib)) return Mode::MidStart;
            if (nearTo (oe) || nearTo (ie)) return Mode::MidEnd;
            if (inside (s0, e1) && x > s0 && x < e1 && (p.y >= lanes.a.getBottom() - 6 || p.y <= lanes.b.getY() + 6 || (p.y > lanes.a.getBottom() && p.y < lanes.b.getY())))
                return Mode::MidBody;
        }
        // not on a fade handle: dragging a waveform slides that audio under the join
        if (hasA && hasB && lanes.a.contains (p)) return Mode::SlipA;
        if (hasA && hasB && lanes.b.contains (p)) return Mode::SlipB;
        return Mode::None;
    }

    static void readMono (juce::AudioFormatReader* r, juce::int64 start, int n, std::vector<float>& out)
    {
        out.assign ((size_t) n, 0.0f);
        if (r == nullptr || n <= 0) return;
        const juce::int64 s = juce::jmax ((juce::int64) 0, start), e2 = juce::jmin (r->lengthInSamples, start + n);
        if (e2 <= s) return;
        float* chans[1] = { out.data() + (s - start) };
        r->read (chans, 1, s, (int) (e2 - s));
    }

    void ensureCache (const EditRegion& A, const EditRegion& B, bool hasA, bool hasB, int w, double viewSamples)
    {
        Key key; key.flags = (hasA ? 1 : 0) + (hasB ? 2 : 0);
        key.w = w; key.view = viewSamples; key.t0 = (juce::int64) std::floor ((double) owner.centreSample - viewSamples * 0.5);
        key.aStart = A.startSample; key.aIn = A.srcIn; key.bStart = B.startSample; key.bIn = B.srcIn; key.stamp = owner.readersStamp();
        if (key == cacheKey) return;
        cacheKey = key;
        const int n = juce::jlimit (16, 4000000, (int) juce::jmin (viewSamples, 4.0e6));
        std::vector<float> buf;
        auto build = [&] (juce::AudioFormatReader* r, const EditRegion& reg, juce::int64 fileStart, Cache& c)
        {
            if (viewSamples > 4000000.0)        // zoomed right out (a whole take): read it in pieces so nothing is cut off, and keep the lowest and highest sample of every pixel column
            {
                const juce::int64 total = (juce::int64) std::llround (viewSamples), base = key.t0 + (reg.srcIn - reg.startSample) - fileStart;
                c.lo.assign ((size_t) juce::jmax (1, w), 0.0f); c.hi = c.lo;
                std::vector<float> lo ((size_t) juce::jmax (1, w), 1.0e9f), hi ((size_t) juce::jmax (1, w), -1.0e9f);
                const int chunk = 1 << 20;
                for (juce::int64 pos = 0; pos < total; pos += chunk)
                {
                    const int cn = (int) juce::jmin ((juce::int64) chunk, total - pos);
                    readMono (r, base + pos, cn, buf);
                    for (int i = 0; i < cn; ++i)
                    {
                        const int x = (int) (((pos + i) * (juce::int64) juce::jmax (1, w)) / total);
                        const float v = buf[(size_t) i];
                        lo[(size_t) x] = juce::jmin (lo[(size_t) x], v); hi[(size_t) x] = juce::jmax (hi[(size_t) x], v);
                    }
                }
                for (size_t x = 0; x < lo.size(); ++x) if (hi[x] >= lo[x]) { c.lo[x] = lo[x]; c.hi[x] = hi[x]; }
                return;
            }
            readMono (r, key.t0 + (reg.srcIn - reg.startSample) - fileStart, n, buf);
            c.lo.assign ((size_t) juce::jmax (1, w), 0.0f); c.hi = c.lo;
            for (int x = 0; x < w; ++x)
            {
                const int i0 = (int) ((juce::int64) x * n / juce::jmax (1, w)), i1 = juce::jmax (i0 + 1, (int) ((juce::int64) (x + 1) * n / juce::jmax (1, w)));
                float lo = buf[(size_t) juce::jmin (i0, n - 1)], hi = lo;
                for (int i = i0; i < i1 && i < n; ++i) { lo = juce::jmin (lo, buf[(size_t) i]); hi = juce::jmax (hi, buf[(size_t) i]); }
                c.lo[(size_t) x] = lo; c.hi[(size_t) x] = hi;
            }
        };
        auto blank = [&] (Cache& c) { c.lo.assign ((size_t) juce::jmax (1, w), 0.0f); c.hi = c.lo; };
        if (hasA) build (owner.readerA(), A, owner.fileStartA(), cacheA); else blank (cacheA);
        if (hasB) build (owner.readerB(), B, owner.fileStartB(), cacheB); else blank (cacheB);
        // 4.2.23 (asked for on 18 December 2026: "in the trim window, the size of the waveform is fixed, it doesn't auto change size to fit the
        // display which seems to happen. There could be some buttons there to change the size of both in and out streams together (they should
        // always have the same relative size so the user can see any differences immediately)"): the waveforms used to be made as high as the
        // loudest moment IN VIEW allowed, so the same music was drawn larger or smaller with every move and zoom of the view. Now one fixed size
        // - a sound at a quarter of full scale (-12 dB) just fills its lane - times the size the user chose (the Waves + / - buttons, the . and ,
        // keys: AppContext::trimWaveZoom, remembered). Both lanes have always shared one size, and still do.
        scale = kFixedScale;
    }
    static constexpr float kFixedScale = 4.0f;

    void drawLane (juce::Graphics& g, juce::Rectangle<int> lane, const Cache& c, const EditRegion& r, double centre, double viewSamples,
                   juce::Colour colour, const juce::String& title, bool edge = false)
    {
        g.setColour (theme::waveAlt); g.fillRect (lane);
        juce::Graphics::ScopedSaveState keepInside (g);
        g.reduceClipRegion (lane);                                                   // an enlarged waveform stays in its own lane
        const float mid = (float) lane.getCentreY(), half = (float) lane.getHeight() * 0.5f - 3.0f;
        g.setColour (theme::grid.withAlpha (0.6f)); g.drawHorizontalLine ((int) mid, 0.0f, (float) lane.getWidth());
        const int w = lane.getWidth();
        const double t0 = centre - viewSamples * 0.5;
        for (int x = 0; x < w && (size_t) x < c.lo.size(); ++x)
        {
            const float vlo = c.lo[(size_t) x] * scale, vhi = c.hi[(size_t) x] * scale;
            const float lo = waveshape::apply (vlo, shape) * extraZoom * half, hi = waveshape::apply (vhi, shape) * extraZoom * half;
            g.setColour (colour.withAlpha (edge ? 0.45f : 0.22f));                   // the whole recording, faint (4.6.0: less faint at the start / end of the edit - what a slide brings in)
            g.drawVerticalLine (lane.getX() + x, mid - hi, mid - lo + 1.0f);
            const float gain = r.gainAt ((juce::int64) (t0 + (x + 0.5) * viewSamples / w));
            if (gain > 0.0f)                                                         // what you will hear, scaled by the fades (3.27.0: then drawn through the curve)
            {
                g.setColour (colour);
                g.drawVerticalLine (lane.getX() + x, mid - waveshape::apply (vhi * gain, shape) * extraZoom * half, mid - waveshape::apply (vlo * gain, shape) * extraZoom * half + 1.0f);
            }
        }
        g.setColour (theme::text.withAlpha (0.85f)); g.setFont (12.0f);
        g.drawText (title, lane.reduced (8, 3), juce::Justification::topLeft);
    }

    void drawEmptyLane (juce::Graphics& g, juce::Rectangle<int> lane, const juce::String& text)
    {
        g.setColour (theme::waveAlt.withAlpha (0.5f)); g.fillRect (lane);
        g.setColour (theme::dimText); g.setFont (13.0f);
        g.drawText (text, lane.reduced (10, 3), juce::Justification::centred);
    }

    TrimComponent& owner;
    Mode mode = Mode::None; juce::int64 panBase = 0; double downT = 0.0;
    std::vector<EditRegion> regions0;
    std::optional<editversions::Riders> riders0;           // (3.47.0) what lay over the pieces when the drag began
    Cache cacheA, cacheB; Key cacheKey; float scale = 1.0f;
    bool wasPlaying = false;
};

// ============================================================================
TrimComponent::TrimComponent (AppContext& a, const juce::Uuid& eid, const juce::Uuid& rid, bool atEnd) : app (a), editId (eid), regionBId (rid), endEdge (atEnd)
{
    keymap::KeyMap::setSection (*this, "Trim window");      // 3.69.0: its keys are the "Trim window" list's (HotKeysLines.h, KeyMap.h)
    td::registerAudioFormats (formats);
    waves.reset (new TrimWaves (*this));
    waves->extraZoom = app.trimWaveZoom;
    waves->shape = app.waveShape (AppContext::waveTrim);
    addAndMakeVisible (*waves);
    waveCompressBtn.setTooltip ("Compressed waveforms (the picture only, never the sound). Lit: quiet passages are drawn much bigger and loud ones a little smaller. "
                                "Click: on / off. Right-click: Light, Medium or Strong. (The take, edit and trim windows each have their own; remembered.)");
    waveCompressBtn.onClick = [this] { app.setWaveCompress (AppContext::waveTrim, app.waveCompress[AppContext::waveTrim] > 0 ? 0 : app.waveCompressLast[AppContext::waveTrim]); };
    waveCompressBtn.onMenu = [this] { app.showWaveCompressMenu (AppContext::waveTrim, &waveCompressBtn); };
    waveCompressBtn.setToggleState (app.waveCompress[AppContext::waveTrim] > 0, juce::dontSendNotification);
    waveCompressBtn.setWantsKeyboardFocus (false);
    addAndMakeVisible (waveCompressBtn);
    hScroll.setAutoHide (false);                               // 3.20.0: always there, so it is clear the view can be moved
    hScroll.addListener (this);
    addAndMakeVisible (hScroll);
    setWantsKeyboardFocus (true);

    for (auto* l : { &infoLabel, &fadeLabel, &trackCaption, &curveCaption, &rollCaption }) addAndMakeVisible (l);
    infoLabel.setFont (juce::FontOptions (15.0f, juce::Font::bold));
    fadeLabel.setColour (juce::Label::textColourId, theme::warn);
    // 4.2.14 (asked for on 9 December 2026: "in the trim editor, I'd like to be able to double click in a box to define how many ms I want the fade in or
    // out to be"): each fade's length in a box at the right of the line that says where the fades are; it follows a drag; a double click, a number, Enter
    outLenCap.setText ("Out-fade length", juce::dontSendNotification); inLenCap.setText ("In-fade length", juce::dontSendNotification);
    for (auto* l : { &outLenCap, &inLenCap }) { addAndMakeVisible (l); l->setJustificationType (juce::Justification::centredRight); l->setFont (juce::FontOptions (13.0f)); }
    for (auto* b : { &outLenBox, &inLenBox })
    {
        const bool isOut = b == &outLenBox;
        addAndMakeVisible (b);
        b->setEditable (false, true, false);                                  // (a double click)
        b->setJustificationType (juce::Justification::centred); b->setFont (juce::FontOptions (13.0f, juce::Font::bold));
        b->setColour (juce::Label::backgroundColourId, theme::field); b->setColour (juce::Label::outlineColourId, theme::border);
        b->setColour (juce::Label::backgroundWhenEditingColourId, theme::field); b->setColour (juce::Label::outlineWhenEditingColourId, theme::accent);
        b->setTooltip (juce::String ("The length of the ") + (isOut ? "fade-out of the take going out (A)" : "fade-in of the take coming in (B)")
                       + " in milliseconds. Double-click, type the length you want and press Enter (Esc: leave it). At a join the fade stays centred where it is "
                         "and grows or shrinks equally both sides; at the start or the end of the edit its outer end stays. One step for Ctrl+Z.");
        b->onEditorShow = [b]
        {
            if (auto* ed = b->getCurrentTextEditor())
            {
                ed->setText (b->getText().upToFirstOccurrenceOf (" ", false, false), false);      // (the number without " ms")
                ed->setInputRestrictions (9, "0123456789.,");
                ed->setJustification (juce::Justification::centred);
                ed->selectAll();
            }
        };
        b->onTextChange = [this, isOut] { typedFadeLength (isOut); };
        b->onEditorHide = [this] { grabKeyboardFocus(); };                    // (the window's keys - F2, [ and ] - work again)
    }
    trackCaption.setText ("Track shown:", juce::dontSendNotification);
    curveCaption.setText ("Fade shape:", juce::dontSendNotification);
    rollCaption.setText ("Pre-roll / post-roll (s):", juce::dontSendNotification);

    for (int c = 0; c < (int) FadeCurve::Count; ++c) curveBox.addItem (fadeCurveName ((FadeCurve) c), c + 1);
    curveBox.onChange = [this]
    {
        if (updatingControls) return;
        const auto rf = refs();
        if (! rf.ok()) return;
        const auto c = (FadeCurve) juce::jlimit (0, (int) FadeCurve::Count - 1, curveBox.getSelectedId() - 1);
        if (rf.A != nullptr) rf.A->setOutCurve (c);
        if (rf.B != nullptr) rf.B->setInCurve (c);
        changedHere();                               // (4.2.24: in the window's copy - nothing is in the edit before Write Back To Clip)
    };
    trackBox.onChange = [this] { if (! updatingControls) { refreshReaders(); waves->invalidate(); } };

    for (auto* s : { &preSlider, &postSlider })
    {
        s->setSliderStyle (juce::Slider::LinearHorizontal);
        s->setTextBoxStyle (juce::Slider::TextBoxRight, false, 50, 20);
        s->setRange (0.2, 8.0, 0.1);
    }
    preSlider.setValue (1.5, juce::dontSendNotification); postSlider.setValue (1.5, juce::dontSendNotification);

    // (3.16.0: the nudge buttons - Slide A, Slide B, Move the join by -100 ... +100 ms - are gone: joins are set by eye and ear, and the waveforms got the room)

    slipLeftToggle.setToggleState (app.trimSlipLeft, juce::dontSendNotification);
    slipRightToggle.setToggleState (app.trimSlipRight, juce::dontSendNotification);
    slipLeftToggle.onClick  = [this] { app.setTrimSlip (slipLeftToggle.getToggleState(), app.trimSlipRight); };      // (the other one as it is now, not as this box last showed it)
    slipRightToggle.onClick = [this] { app.setTrimSlip (app.trimSlipLeft, slipRightToggle.getToggleState()); };
    slipLeftToggle.setTooltip ("Sliding A: every piece to the LEFT of A slides with it. Off: they stay where they are.");
    slipRightToggle.setTooltip ("Sliding B: every piece to the RIGHT of B slides with it. Off: they stay where they are.");

    zoomIn.onClick = [this] { zoomBy (1.0 / 1.5); };
    zoomOut.onClick = [this] { zoomBy (1.5); };
    // 4.2.23: the waveforms' size - both streams together, always the same for the two, so a difference in level between them shows
    wavesBigger.onClick = [this] { app.changeTrimWaveZoom (1.4f); };
    wavesSmaller.onClick = [this] { app.changeTrimWaveZoom (1.0f / 1.4f); };
    wavesBigger.setTooltip ("Bigger waveforms - both streams together, so their sizes can always be compared. The size stays as you set it: it no longer changes with what is in view. Key: .");
    wavesSmaller.setTooltip ("Smaller waveforms - both streams together. Key: ,");
    for (auto* b : { &wavesBigger, &wavesSmaller }) { addAndMakeVisible (b); b->setWantsKeyboardFocus (false); }
    centreButton.onClick = [this] { recentre(); };
    auditionButton.onClick = [this] { audition(); };
    origA.onClick = [this] { playOriginal (true); };
    origB.onClick = [this] { playOriginal (false); };
    // 4.2.24 (asked for on 18 December 2026: "I also want to have 'play in stream from edit' and 'play out stream until edit' which allows the user
    // to hear exactly where the crossover point is"): each take's own sound, with no fade, up to the edit point and no further / from it and not before
    outUntil.onClick = [this] { playStream (true); };
    inFrom.onClick = [this] { playStream (false); };
    outUntil.setTooltip ("The take going OUT (A) by itself, with no fade: from the pre-roll before the edit point up to the edit point, where it stops dead - so you hear exactly where the edit is.");
    inFrom.setTooltip ("The take coming IN (B) by itself, with no fade: it starts dead on the edit point and plays for the post-roll - so you hear exactly where the edit is.");
    origA.setTooltip ("The take going OUT (A) by itself, with no fade, through the edit point: the pre-roll before it and the post-roll after it.");
    origB.setTooltip ("The take coming IN (B) by itself, with no fade, through the edit point: the pre-roll before it and the post-roll after it.");
    stopButton.onClick = [this] { stopAll(); };
    resetFade.onClick = [this] { resetFades(); };
    acceptButton.onClick = [this] { accept(); };
    revertButton.onClick = [this] { revert(); };
    prevButton.onClick = [this] { step (-1); };
    nextButton.onClick = [this] { step (1); };
    prevButton.setTooltip ("Writes what you did on this fade back to the edit - one undo step - and goes to the fade on the LEFT (the previous join). Key: [");
    nextButton.setTooltip ("Writes what you did on this fade back to the edit - one undo step - and goes to the fade on the RIGHT (the next join), so you can work through the whole piece. Key: ]");
    acceptButton.setTooltip ("Writes what you did here into the edit - one undo step - and closes this window. Until you press it nothing you do here is in the edit: "
                             "close the window instead and the fade stays as it was. Ctrl+Z and Ctrl+Y in this window undo and redo what you adjusted in it. Key: Enter");
    revertButton.setTooltip ("Throws away what you adjusted here and shows the join as it is in the edit. The window stays open.");
    pendingLabel.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    pendingLabel.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (pendingLabel);
    // 4.2.24: the shuttle dial (ShuttleDial.h)
    dial.setTooltip ("Shuttle: hold the dial and turn it. Clockwise plays forwards, anticlockwise backwards - an eighth of normal speed at the first movement, "
                     "normal speed at a quarter turn (3 and 9 o'clock), four times just short of 6 o'clock, and everything between. The pitch rises and falls "
                     "with the speed, like tape. With the mouse further from the middle of the dial the same turn is easier to make small. Let go: it springs back and the sound stops. It plays what you played last - the join (Audition), the take "
                     "going out or the take coming in - from where it was left (the broken line), or from the edit point. Nothing while a take records.");
    dial.onGrab = [this] { return shuttleGrab(); };
    dial.onSpeed = [this] (float v) { app.setShuttleSpeed (v); };
    dial.onLetGo = [this] { shuttleLetGo(); };
    addAndMakeVisible (dial);
    dialCap.setText ("Shuttle", juce::dontSendNotification);
    dialCap.setFont (juce::FontOptions (12.0f)); dialCap.setJustificationType (juce::Justification::centredRight);
    dialCap.setColour (juce::Label::textColourId, theme::dimText);
    addAndMakeVisible (dialCap);
    copyOutIn.onClick = [this] { copyFade (true); };
    copyInOut.onClick = [this] { copyFade (false); };
    closeGapButton.onClick = [this] { closeGap(); };
    closeGapButton.setTooltip ("A and B do not meet: there is silence (or an overlap) between where A ends and where B starts, so the two takes are out of line. This moves B, and everything after it, so B starts exactly where A ends.");
    gapLabel.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    addAndMakeVisible (gapLabel); addAndMakeVisible (closeGapButton);
    acceptButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff1f7a46));
    auditionButton.setColour (juce::TextButton::buttonColourId, theme::accent);
    for (auto* b : std::initializer_list<juce::Button*> { &zoomIn, &zoomOut, &centreButton, &resetFade, &acceptButton, &revertButton, &prevButton, &nextButton,
                                                          &auditionButton, &origA, &origB, &outUntil, &inFrom, &stopButton, &copyOutIn, &copyInOut, &closeGapButton, &loopToggle, &slipLeftToggle, &slipRightToggle })
    {
        addAndMakeVisible (b);
        b->setWantsKeyboardFocus (false);
    }
    addAndMakeVisible (trackBox); addAndMakeVisible (curveBox); addAndMakeVisible (preSlider); addAndMakeVisible (postSlider);
    trackBox.setWantsKeyboardFocus (false); curveBox.setWantsKeyboardFocus (false);
    preSlider.setWantsKeyboardFocus (false); postSlider.setWantsKeyboardFocus (false);

    // the level faders: raise or lower the take going OUT (A) or the take coming IN (B) so the two sides of the edit match. They set the level of the whole piece
    // (the same volume change the right-click "Change volume between fades" shows and edits).
    for (auto* l : { &levelACap, &levelBCap }) { addAndMakeVisible (l); l->setFont (juce::FontOptions (13.0f, juce::Font::bold)); }
    levelACap.setText ("Level of A (out):", juce::dontSendNotification);
    levelBCap.setText ("Level of B (in):", juce::dontSendNotification);
    for (auto* s : { &levelA, &levelB })
    {
        s->setSliderStyle (juce::Slider::LinearHorizontal);
        s->setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 20);
        s->setRange (-12.0, 12.0, 0.1);
        s->setDoubleClickReturnValue (true, 0.0);
        s->setTextValueSuffix (" dB");
        s->setWantsKeyboardFocus (false);
        s->textFromValueFunction = [] (double v) { return (v > 0.04 ? "+" : "") + juce::String (v, 1); };
        addAndMakeVisible (s);
    }
    levelA.setTooltip ("Raises or lowers the whole take that is going OUT of this edit (A), by up to 12 dB. 0 = untouched. Double-click for 0. "
                       "(A take raised further with the right-click Change volume - up to +36 dB - widens the fader to show its level.)");
    levelB.setTooltip ("Raises or lowers the whole take that is coming IN at this edit (B), by up to 12 dB. 0 = untouched. Double-click for 0. "
                       "(A take raised further with the right-click Change volume - up to +36 dB - widens the fader to show its level.)");
    auto levelChanged = [this] (bool isA)
    {
        if (updatingControls) return;
        const auto rf = refs();
        if (! rf.ok()) return;
        auto* r = isA ? rf.A : rf.B;
        if (r == nullptr) return;
        r->setPieceLevelDb ((float) (isA ? levelA : levelB).getValue());
        changedHere (false);                        // (4.2.24: in the copy; one step of the window's own when the fader has stood still)
    };
    levelA.onValueChange = [levelChanged] { levelChanged (true); };
    levelB.onValueChange = [levelChanged] { levelChanged (false); };
    normaliseBox.setTooltip ("When B has been raised or lowered: the change glides back to 0 dB in a straight line from the end of this crossfade until the start of the next one. "
                             "If the crossfades are moved the glide follows them.");
    normaliseBox.setWantsKeyboardFocus (false);
    normaliseBox.onClick = [this]
    {
        if (updatingControls) return;
        const auto rf = refs();
        if (! rf.ok() || rf.B == nullptr) return;
        rf.B->normaliseIn = normaliseBox.getToggleState();
        changedHere();
    };
    addAndMakeVisible (normaliseBox);

    takeCopy();                                    // 4.2.24: the edit as it is now - everything from here on is done to this copy
    hold.editId = editId;
    hold.step = [this] (bool redo) { return ownStep (redo); };
    hold.inFront = [this] { return inFront(); };
    hold.toFront = [this] { if (auto* w = findParentComponentOfClass<juce::DocumentWindow>()) DockHub::get().show (w); grabKeyboardFocus(); };
    app.addTrimHold (&hold);
    recentre();
    refreshControls();
    refreshReaders();
    showPending();
    app.project.addChangeListener (this);
    app.trimWaveZoomChanged.addChangeListener (this);
    startTimerHz (15);
    setSize (1100, 770);
}

void TrimComponent::checkStep (const juce::String& what)
{
    if (what == "fxjoin")                                                 // 4.2.31: the join line is on the middle of the crossfade, where the pieces' edges are
    {
        const auto rf = refs();
        const bool both = rf.ok() && rf.A != nullptr && rf.B != nullptr;
        const auto mid = both ? rf.e->editPointSample (rf.k) : (juce::int64) -1;
        const bool ok = both && refSample == mid && rf.B->startSample == mid && rf.A->endSample() == mid;
        juce::Logger::writeToLog ("check: fix join on its crossfade - in the Trim window the join line is at " + juce::String (refSample) + ", the crossfade's middle at " + juce::String (mid)
                                  + (both ? ", the second piece starts at " + juce::String (rf.B->startSample) : juce::String (", no join")) + (ok ? " - as it should be" : " - WRONG"));
        return;
    }
    if (what == "waves")                                                  // 4.2.23: the waveforms' size is fixed - whatever is in view - and the two buttons change it for both streams
    {
        {   // a stop the Space watcher made is a stop by hand: with Loop lit, the audition does not start again
            const bool loop = loopToggle.getToggleState(), was = wasAuditioning;
            const int seen = seenQuickStops, asked = auditionsAsked;
            loopToggle.setToggleState (true, juce::dontSendNotification);
            wasAuditioning = true; seenQuickStops = app.quickStops; ++app.quickStops;
            timerCallback();
            const bool ok = auditionsAsked == asked && ! wasAuditioning;
            juce::Logger::writeToLog (juce::String ("check: trim loop - after a stop made by the Space watcher, Loop does not start the audition again: ") + (ok ? "yes: as it should be" : "NO: WRONG"));
            loopToggle.setToggleState (loop, juce::dontSendNotification); wasAuditioning = was; seenQuickStops = seen;
        }
        auto sizeNow = [this] { waves->repaint(); waves->checkBuild(); return waves->checkSize(); };
        const float s0 = sizeNow();
        zoomBy (1.0 / 1.5); const float s1 = sizeNow();
        zoomBy (3.0);       const float s2 = sizeNow();
        zoomBy (0.5);
        const float z0 = app.trimWaveZoom;
        wavesBigger.triggerClick();
        juce::Component::SafePointer<TrimComponent> self (this);
        juce::Timer::callAfterDelay (300, [self, s0, s1, s2, z0]
        {
            if (self == nullptr) return;
            const float z1 = self->app.trimWaveZoom, s3 = self->waves->checkSize();
            self->wavesSmaller.triggerClick();
            juce::Timer::callAfterDelay (300, [self, s0, s1, s2, s3, z0, z1]
            {
                if (self == nullptr) return;
                const float z2 = self->app.trimWaveZoom;
                const bool fixed = s0 > 0.0f && s1 == s0 && s2 == s0;
                const bool buttons = std::abs (z1 - z0 * 1.4f) < 0.01f * z0 && std::abs (z2 - z0) < 0.01f * z0 && std::abs (s3 - s0 * 1.4f) < 0.02f * s0;
                juce::Logger::writeToLog ("check: trim waves - the size is " + juce::String (s0, 2) + " as it opens, " + juce::String (s1, 2) + " zoomed in and " + juce::String (s2, 2)
                                          + " zoomed out (fixed: it used to follow the loudest moment in view); Waves + makes it " + juce::String (s3, 2) + " for both streams, Waves - puts it back"
                                          + (fixed && buttons ? ": as it should be" : ": WRONG"));
            });
        });
        return;
    }
    if (what == "dial")                                                   // 4.2.24: the two stream buttons are there and fit, and the dial does what a hand would make it do
    {
        const auto rf = refs();
        const bool there = outUntil.isShowing() && inFrom.isShowing() && dial.isShowing() && rf.ok() && outUntil.isEnabled() == (rf.A != nullptr) && inFrom.isEnabled() == (rf.B != nullptr)
                           && getLocalBounds().contains (dial.getBounds()) && dial.getWidth() >= 48 && dial.getHeight() >= 48
                           && ! dial.getBounds().intersects (postSlider.getBounds()) && ! dial.getBounds().intersects (stopButton.getBounds());
        // the dial itself, worked as a hand would work it - with stand-ins for what it asks and tells (off screen there is no audio device to play through)
        std::vector<float> told; int grabs = 0, letGo = 0;
        auto g0 = dial.onGrab; auto s0 = dial.onSpeed; auto l0 = dial.onLetGo;
        dial.onGrab = [&grabs] { ++grabs; return true; };
        dial.onSpeed = [&told] (float v) { told.push_back (v); };
        dial.onLetGo = [&letGo] { ++letGo; };
        dial.checkTurn (90.0f, false);   const float v1 = dial.speed();   // taken hold of, a quarter turn clockwise: normal speed forwards
        dial.checkTurn (-170.0f, false); const float v2 = dial.speed();   // right round the other way: four times, backwards
        dial.checkTurn (1.0f, false);    const float v3 = dial.speed();   // back at the top, still held: standing still
        dial.checkTurn (45.0f, true);                                     // turned again and let go
        const bool rest = ! dial.held() && dial.speed() == 0.0f && letGo == 1 && grabs == 1 && ! told.empty() && told.back() == 0.0f;
        dial.onGrab = g0; dial.onSpeed = s0; dial.onLetGo = l0;
        const bool speeds = std::abs (v1 - 1.0f) < 0.001f && std::abs (v2 + 4.0f) < 0.001f && v3 == 0.0f;
        // ... and the real thing: taken hold of here, where nothing can be played, the window is left as it was
        const bool wasPlaying = app.isPlaying();
        const bool began = shuttleGrab();
        const bool on = app.isShuttling();
        if (began) shuttleLetGo();
        const bool clean = began == on && (began || ! shuttleOn) && ! wasPlaying;
        juce::Logger::writeToLog (juce::String ("check: trim dial - the two stream buttons and the dial are there and inside the window: ") + (there ? "yes" : "NO")
                                  + "; a quarter turn is x" + juce::String (v1, 2) + ", right round the other way x" + juce::String (v2, 2) + ", back at the top x" + juce::String (v3, 2)
                                  + "; let go it is at rest and said so: " + (rest ? "yes" : "NO")
                                  + "; the real shuttle " + (began ? "began" : "did not begin (no audio device here) and left the window as it was")
                                  + (there && speeds && rest && clean ? ": as it should be" : ": WRONG"));
        return;
    }
    const auto rf = refs();
    auto* live = liveEdit();
    if (what != "undo" || ! rf.ok() || rf.A == nullptr || rf.B == nullptr || live == nullptr) return;
    app.project.undoTick (false, true);                                   // (whatever was waiting from before the window opened)
    const int before = app.project.undoDepth();
    const auto hashWas = Project::undoHash (*live);
    const bool dirtyWas = app.project.dirty.load();
    app.project.dirty = false;
    const auto aid = rf.A->id;
    auto curveOf = [aid] (EditDef* e) { auto* r = e != nullptr ? e->find (aid) : nullptr; return r != nullptr ? r->outCurveValue() : FadeCurve::Count; };
    const auto was = curveOf (work.get());
    const auto other = was == FadeCurve::Linear ? FadeCurve::SCurve : FadeCurve::Linear;
    curveBox.setSelectedId ((int) other + 1, juce::sendNotificationSync);       // the Fade shape box, as a click in it does
    copyFade (true);                                                      // "Copy out-fade to in"
    const bool changed = curveOf (work.get()) == other && pendingChanges();
    // ... in the copy only: the project's edit, its history and whether it wants saving are as they were
    app.project.undoTick (false, true);
    const bool alone = Project::undoHash (*live) == hashWas && curveOf (live) == was && app.project.undoDepth() == before && ! app.project.dirty.load() && app.editHeldByTrim (editId);
    // Ctrl+Z twice in the window: both adjustments off; Ctrl+Y twice: both back. The project's history is not touched by either.
    app.undoStep(); app.undoStep();
    const bool undone = curveOf (work.get()) == was && ! pendingChanges();
    app.redoStep(); app.redoStep();
    const bool redone = curveOf (work.get()) == other && pendingChanges() && app.project.undoDepth() == before && Project::undoHash (*live) == hashWas;
    juce::Logger::writeToLog (juce::String ("check: trim copy - the fade's shape changed and a fade copied in the Trim window") + (changed ? "" : " (the shape did NOT change)")
                              + "; the edit in the project, its history and its saved state were left alone: " + (alone ? "yes" : "NO")
                              + "; Ctrl+Z in the window took both off: " + (undone ? "yes" : "NO") + "; Ctrl+Y put them back: " + (redone ? "yes" : "NO")
                              + (changed && alone && undone && redone ? ": as it should be" : ": WRONG"));
    if (dirtyWas) app.project.dirty = true;
    auto* appPtr = &app; const auto eid = editId;
    juce::Component::SafePointer<TrimComponent> self (this);
    juce::Timer::callAfterDelay (600, [appPtr, eid, aid, before, was, other, self]
    {
        if (self == nullptr) return;
        self->accept();                                                   // Write Back To Clip: one step, at once
        const int made = appPtr->project.undoDepth() - before;
        auto curveNow = [&] { auto* e = appPtr->project.findEdit (eid); auto* r = e != nullptr ? e->find (aid) : nullptr; return r != nullptr ? r->outCurveValue() : FadeCurve::Count; };
        const bool kept = curveNow() == other;
        const bool held = appPtr->editHeldByTrim (eid);                   // (the window is closed a moment later: until then its hold stands, and the project's Ctrl+Z is the window's)
        const bool undone = appPtr->project.undo() && curveNow() == was;
        juce::Logger::writeToLog ("check: trim copy - Write Back To Clip made " + juce::String (made) + " undo step(s) and the edit has the new shape: " + (kept ? "yes" : "NO")
                                  + "; Ctrl+Z in the project after it " + (undone ? "put the fade back as it was" : "did NOT put the fade back")
                                  + juce::String (held ? "" : " (the hold had gone early)") + ": " + (made == 1 && kept && undone ? "as it should be" : "WRONG"));
    });
}

TrimComponent::~TrimComponent()
{
    // 4.2.24: closed without Write Back To Clip - nothing was ever in the edit, so there is nothing to take out: the copy simply goes
    flushStep();
    if (steps.pending()) app.setNotice ("Trim window closed without Write Back To Clip: the fade is as it was.");
    app.removeTrimHold (&hold);
    if (app.isShuttling()) app.stopPlayback();
    app.project.removeChangeListener (this);
    app.trimWaveZoomChanged.removeChangeListener (this);
    hScroll.removeListener (this);
    stopAll();
}

/** The join (0 = the start of the edit, n = its end) with the piece going out (A) and the piece coming in (B); either can be missing at the two ends. */
TrimComponent::Refs TrimComponent::refs() const
{
    Refs r; r.e = edit();
    if (r.e == nullptr) return r;
    const int n = (int) r.e->regions.size(), idx = r.e->indexOf (regionBId);
    if (idx < 0 || (endEdge && idx != n - 1)) return r;
    r.k = endEdge ? idx + 1 : idx;
    r.A = r.k >= 1 ? &r.e->regions[(size_t) r.k - 1] : nullptr;
    r.B = r.k < n  ? &r.e->regions[(size_t) r.k]     : nullptr;
    return r;
}

int TrimComponent::joinIndex() const { return refs().k; }

// ------------------------------------------------------------------ 4.2.24: the window's own copy of the edit (core/TrimCopy.h)
void TrimComponent::takeCopy()
{
    stepSoon = false;
    shuttleKeep = {};
    for (auto& pl : shuttlePlace) pl = -1.0;
    if (auto* live = liveEdit()) { work = std::make_unique<EditDef> (*live); steps.reset (*work); }
    else work.reset();
}

void TrimComponent::flushStep()
{
    if (stepSoon && work != nullptr) steps.add (*work);
    stepSoon = false;
}

void TrimComponent::changedHere (bool stepNow)
{
    if (work == nullptr) return;
    trimcopy::settle (*work);
    if (stepNow) { steps.add (*work); stepSoon = false; }
    else { stepSoon = true; stepAt = juce::Time::getMillisecondCounter() + 500u; }
    shuttleKeep = {};                                  // (the dial's sound was made from the copy as it was)
    for (auto& pl : shuttlePlace) pl = -1.0;
    afterCopyChanged();
}

void TrimComponent::afterCopyChanged()
{
    refreshControls();
    const auto rf = refs();
    if (rf.ok() && ((rf.A != nullptr ? rf.A->id : juce::Uuid::null()) != readersForA || (rf.B != nullptr ? rf.B->id : juce::Uuid::null()) != readersForB || trackBox.getSelectedId() != readersTrack))
        refreshReaders();
    waves->repaint();                                  // (the waveforms are read again only when what they show has moved: TrimWaves::ensureCache looks)
    syncScrollBar();                                   // (a slide changes where the takes lie, so how far the bar reaches)
    showPending();
}

void TrimComponent::showPending()
{
    const bool p = steps.pending() || stepSoon;
    pendingLabel.setText (p ? "Not in the edit yet" : "", juce::dontSendNotification);
    pendingLabel.setColour (juce::Label::textColourId, theme::warn);
    pendingLabel.setTooltip (p ? "What you adjusted here is in this window only. Write Back To Clip puts it into the edit; closing the window leaves the edit as it was." : juce::String());
}

bool TrimComponent::inFront() const
{
    if (hasKeyboardFocus (true)) return true;
    if (auto* w = findParentComponentOfClass<juce::TopLevelWindow>()) return w->isActiveWindow();
    return false;
}

/** Ctrl+Z / Ctrl+Y while this window is in front (AppContext::trimUndo): its own steps - what was adjusted here since the copy was taken. */
bool TrimComponent::ownStep (bool redo)
{
    flushStep();
    const EditDef* to = redo ? steps.redo() : steps.undo();
    if (to == nullptr || work == nullptr)
    {
        app.setNotice (redo ? "Trim window: nothing to redo." : "Trim window: nothing more to undo here - the join is as it is in the edit.");
        return true;
    }
    stopAll();
    *work = *to;
    shuttleKeep = {};
    for (auto& pl : shuttlePlace) pl = -1.0;
    afterCopyChanged();
    app.setNotice (redo ? "Trim window: redone (" + juce::String (steps.redoCount()) + " more to redo)."
                        : "Trim window: undone (" + juce::String (steps.undoCount()) + " more step" + (steps.undoCount() == 1 ? "" : "s") + " back; Ctrl+Y puts it back). Nothing is in the edit until Write Back To Clip.");
    return true;
}

/** The one place the edit in the project is changed from this window: the copy goes into it (Project::writeBackEdit), as ONE undo step, and
    the window takes a fresh copy. Should the edit have changed since the copy was taken (it is locked, and the history held, so it should
    not), nothing is written: the window starts again from the edit as it is. */
bool TrimComponent::writeBack (bool anchor)
{
    flushStep();
    auto* live = liveEdit();
    if (work == nullptr || live == nullptr || ! steps.pending()) return false;
    if (Project::undoHash (*live) != steps.takenHash())
    {
        takeCopy(); afterCopyChanged();
        app.setNotice ("The edit was changed outside the Trim window: nothing was written back, and the Trim window shows the edit as it is now.");
        return false;
    }
    const auto* taken = steps.asTaken();
    const bool ok = taken != nullptr && app.project.writeBackEdit (*work, *taken);
    if (ok)
    {
        app.project.changed();
        app.undoStepNow (anchor);                      // (anchor: the edit's start put back at 0:00 if the trim moved it - when the window closes, not between two fades)
    }
    takeCopy();
    showPending();
    return ok;
}

void TrimComponent::recentre()
{
    const auto rf = refs();
    // 4.2.31 (asked for on 21 December 2026: "I want the join mark to also be where the middle of the crossfade is, always please!"): between two
    // pieces the join line goes on the middle of the crossfade - where the sound changes - which is also where the pieces' edges are (commitJoin).
    // It was put on the second piece's start, which a fix join whose crossfade had been moved did not share. (The very start and end of the edit:
    // the piece's own edge, as before.)
    if (rf.ok()) centreSample = refSample = rf.A != nullptr && rf.B != nullptr ? rf.e->editPointSample (rf.k) : rf.B != nullptr ? rf.B->startSample : rf.A->endSample();
    waves->invalidate();
    syncScrollBar();
    describe();
}

void TrimComponent::zoomBy (double factor)
{
    viewSeconds = juce::jlimit (0.02, 900.0, viewSeconds * factor);        // right out to 15 minutes: a whole take, so a fade can be moved anywhere in it
    waves->invalidate();
    syncScrollBar();
}

juce::Range<juce::int64> TrimComponent::viewLimits() const
{
    const auto rf = refs();
    if (! rf.ok()) return { 0, 1 };
    juce::int64 lo = std::numeric_limits<juce::int64>::max(), hi = std::numeric_limits<juce::int64>::min();
    for (const EditRegion* R : { (const EditRegion*) rf.A, (const EditRegion*) rf.B })
    {
        if (R == nullptr) continue;
        const juce::int64 takeStart = R->startSample - R->srcIn;                          // where the take's first sample sits on the edit's timeline
        const juce::int64 takeEnd = R->sourceLength > 0 ? takeStart + R->sourceLength : R->endSample();
        lo = juce::jmin (lo, takeStart, R->startSample);
        hi = juce::jmax (hi, takeEnd, R->endSample());
    }
    return { lo, juce::jmax (lo + 1, hi) };
}

juce::int64 TrimComponent::clampCentre (double t) const
{
    const auto lim = viewLimits();
    return juce::jlimit (lim.getStart(), lim.getEnd(), (juce::int64) std::llround (t));
}

void TrimComponent::syncScrollBar()
{
    auto* e = edit();
    const double rate = e != nullptr && e->sampleRate > 0 ? e->sampleRate : 48000.0;
    const double view = juce::jmax (1.0, viewSeconds * rate), half = view * 0.5;
    const auto lim = viewLimits();
    // the bar's whole length is every place the centre can be (plus half a view at each end), its thumb is the part on screen
    hScroll.setRangeLimits ((double) lim.getStart() - half, (double) lim.getEnd() + half, juce::dontSendNotification);
    hScroll.setCurrentRange ((double) centreSample - half, view, juce::dontSendNotification);
    hScroll.setSingleStepSize (view * 0.1);
}

void TrimComponent::scrollBarMoved (juce::ScrollBar*, double newRangeStart)
{
    auto* e = edit();
    const double rate = e != nullptr && e->sampleRate > 0 ? e->sampleRate : 48000.0;
    centreSample = clampCentre (newRangeStart + viewSeconds * rate * 0.5);
    waves->invalidate();
}

/** 4.2.14: a length was typed into the Out-fade or the In-fade box: the fade gets it (EditDef::setFadeLength: centred at a join, its outer end kept at
    the start or the end of the edit) - no undo step of its own (4.2.19: Accept makes the step); when the take has not the audio for all of it, a notice says how long it could be. */
void TrimComponent::typedFadeLength (bool outFade)
{
    if (updatingControls) return;
    const auto rf = refs();
    auto& box = outFade ? outLenBox : inLenBox;
    const auto typed = box.getText().trim().replaceCharacter (',', '.').upToFirstOccurrenceOf (" ", false, false);
    if (rf.ok() && (outFade ? rf.A : rf.B) != nullptr && typed.containsAnyOf ("0123456789"))
    {
        const double want = juce::jlimit (0.0, 600000.0, typed.getDoubleValue());       // (ms; ten minutes is more than any fade)
        const double got = rf.e->setFadeLength (rf.k, outFade, want / 1000.0) * 1000.0;
        if (got >= 0.0)
        {
            if (got < want - 0.05)
                app.setNotice (juce::String (outFade ? "The fade-out" : "The fade-in") + " could only be " + juce::String (got, 1) + " ms: there is no room for more (the take's own audio ends, or the piece's other fade is in the way).");
            const bool atEnd = outFade ? rf.k == (int) rf.e->regions.size() : rf.k == 0;       // (4.2.36: the start / the end of the edit, not a join)
            changedHere();
            if (atEnd && got < 1.1)                                             // (the copy has settled: the fade is back at 25 ms - EditDef::commitAllJoins)
                app.setNotice (juce::String ("The ") + (outFade ? "end" : "start") + " of an edit always has a fade (a hard cut there can click): it is at 25 ms again.");
        }
    }
    describe();                                                             // (the box shows what the fade is now - also after something that was not a number)
    waves->repaint();
}

void TrimComponent::describe()
{
    const auto rf = refs();
    if (! rf.ok()) return;
    const bool hasA = rf.A != nullptr, hasB = rf.B != nullptr;
    // 4.2.14: the two lengths (a box is left alone while a length is being typed into it)
    {
        const bool was = updatingControls; updatingControls = true;
        const bool atEnd = rf.k >= (int) rf.e->regions.size(), atStart = rf.k <= 0;
        auto show = [&] (juce::Label& cap, juce::Label& box, const EditRegion* r, bool isOut)
        {
            cap.setVisible (r != nullptr); box.setVisible (r != nullptr);
            if (r == nullptr || box.isBeingEdited()) return;
            double len = isOut ? r->outEnd - r->outStart : r->inEnd - r->inStart;
            if (isOut ? atEnd : atStart) len = rf.e->edgeFadeLength (isOut);                      // (4.2.17: the edit's long fade, when it has one there)
            box.setText (juce::String (juce::jmax (0.0, len) * 1000.0, 1) + " ms", juce::dontSendNotification);
        };
        show (outLenCap, outLenBox, rf.A, true); show (inLenCap, inLenBox, rf.B, false);
        updatingControls = was;
    }
    const auto& R = hasB ? *rf.B : *rf.A;
    const double rate = R.sampleRate, J = hasB ? (double) rf.B->startSample : (double) rf.A->endSample();
    auto ms = [&] (juce::int64 t) { return juce::String (((double) t - (double) refSample) / rate * 1000.0, 1); };      // (counted from the reference line)
    const int n = (int) rf.e->regions.size();
    const juce::String where = formatTimeShort (J / rate, 3);
    int editNo = 0, editTotal = 0;                                       // the edit points are counted without the joins made by offline fixes
    for (int q = 0; q <= n; ++q) { if (! rf.e->isUnnumberedJoin (q)) { ++editTotal; if (q <= rf.k) ++editNo; } }
    if (hasA && hasB && rf.e->isSnipJoin (rf.k))
    {
        infoLabel.setText ("Snip (F1, not an edit point):   " + rf.A->takeName + "    at " + where + "   -   roll the two sides into each other to take a moment out", juce::dontSendNotification);
        fadeLabel.setText ("Out-fade " + ms (rf.A->fadeOutBegin()) + " .. " + ms (rf.A->fadeOutFinish()) + " ms     In-fade " + ms (rf.B->fadeInBegin()) + " .. " + ms (rf.B->fadeInFinish())
                           + " ms     (relative to the join mark)", juce::dontSendNotification);
    }
    else if (hasA && hasB && rf.e->isFixJoin (rf.k))
    {
        infoLabel.setText ("Fix join (made by an offline fix, not an edit between takes):   " + rf.A->takeName + "   ->   " + rf.B->takeName + "    at " + where, juce::dontSendNotification);
        fadeLabel.setText ("Out-fade " + ms (rf.A->fadeOutBegin()) + " .. " + ms (rf.A->fadeOutFinish()) + " ms     In-fade " + ms (rf.B->fadeInBegin()) + " .. " + ms (rf.B->fadeInFinish())
                           + " ms     (relative to the join mark)", juce::dontSendNotification);
    }
    else if (hasA && hasB)
    {
        infoLabel.setText ("Edit point " + juce::String (editNo) + " of " + juce::String (editTotal) + ":   " + rf.A->takeName + "   ->   " + rf.B->takeName + "    at " + where, juce::dontSendNotification);
        fadeLabel.setText ("Out-fade " + ms (rf.A->fadeOutBegin()) + " .. " + ms (rf.A->fadeOutFinish()) + " ms     In-fade " + ms (rf.B->fadeInBegin()) + " .. " + ms (rf.B->fadeInFinish())
                           + " ms     (relative to the join mark)", juce::dontSendNotification);
    }
    else if (hasB)
    {
        infoLabel.setText ("Edit point 1 of " + juce::String (editTotal) + ":   the START of the edit, fading in " + rf.B->takeName + "    at " + where, juce::dontSendNotification);
        fadeLabel.setText ("In-fade " + ms (rf.B->fadeInBegin()) + " .. " + ms (rf.B->fadeInFinish()) + " ms     (relative to the start of the piece)", juce::dontSendNotification);
    }
    else
    {
        infoLabel.setText ("Edit point " + juce::String (editTotal) + " of " + juce::String (editTotal) + ":   the END of the edit, " + rf.A->takeName + " fading out    at " + where, juce::dontSendNotification);
        fadeLabel.setText ("Out-fade " + ms (rf.A->fadeOutBegin()) + " .. " + ms (rf.A->fadeOutFinish()) + " ms     (relative to the end of the piece)", juce::dontSendNotification);
    }
}

void TrimComponent::refreshControls()
{
    const auto rf = refs();
    updatingControls = true;
    slipLeftToggle.setToggleState (app.trimSlipLeft, juce::dontSendNotification);          // (the edit window's boxes share this setting)
    slipRightToggle.setToggleState (app.trimSlipRight, juce::dontSendNotification);
    if (rf.ok())
    {
        const bool hasA = rf.A != nullptr, hasB = rf.B != nullptr;
        describe();
        curveBox.setSelectedId ((int) (hasB ? rf.B->curve : rf.A->outCurveValue()) + 1, juce::dontSendNotification);

        // tracks that exist in the pieces shown
        std::vector<int> ids;
        for (size_t ti = 0; ti < app.project.tracks.size(); ++ti)
        {
            bool inA = ! hasA, inB = ! hasB;
            if (hasA) for (auto& f : rf.A->files) inA = inA || f.trackId == app.project.tracks[ti].id;
            if (hasB) for (auto& f : rf.B->files) inB = inB || f.trackId == app.project.tracks[ti].id;
            if (inA && inB) ids.push_back ((int) ti + 1);
        }
        bool same = trackBox.getNumItems() == (int) ids.size();
        for (int i = 0; same && i < trackBox.getNumItems(); ++i) same = trackBox.getItemId (i) == ids[(size_t) i];
        if (! same)
        {
            const auto current = trackBox.getSelectedId();
            trackBox.clear (juce::dontSendNotification);
            for (int id : ids) trackBox.addItem (app.project.tracks[(size_t) id - 1].name, id);
            trackBox.setSelectedId (current > 0 && trackBox.indexOfItemId (current) >= 0 ? current : (ids.empty() ? 0 : ids.front()), juce::dontSendNotification);
        }
        {
            const int n = (int) rf.e->regions.size();
            bool havePrev = false, haveNext = false;
            for (int q = rf.k - 1; q >= 0; --q) if (! rf.e->isUnnumberedJoin (q)) { havePrev = true; break; }
            for (int q = rf.k + 1; q <= n; ++q) if (! rf.e->isUnnumberedJoin (q)) { haveNext = true; break; }
            const bool onFix = rf.e->isUnnumberedJoin (rf.k);        // a join made by an offline fix, or a snip: no next / previous (they are for the edits between takes)
            prevButton.setVisible (! onFix); nextButton.setVisible (! onFix);
            prevButton.setEnabled (havePrev); nextButton.setEnabled (haveNext);
        }
        levelA.setEnabled (hasA); levelB.setEnabled (hasB); normaliseBox.setEnabled (hasB);
        {   // 3.43.0: a piece set beyond +/-12 dB in the right-click Change volume box (it goes to +36): the fader widens to show its level as it is, instead of
            // stopping at the end. For the same piece it only ever widens (the scale does not change under the hand after a drag down); another piece starts
            // again from +/-12. Never while it is being dragged.
            const double la = hasA ? (double) rf.A->pieceLevelDb() : 0.0, lb = hasB ? (double) rf.B->pieceLevelDb() : 0.0;
            auto fit = [] (juce::Slider& s, juce::Uuid& fittedTo, const juce::Uuid& piece, double level)
            {
                if (s.isMouseButtonDown()) return;
                double top = juce::jlimit (12.0, (double) kVolumeChangeMaxDb, std::ceil (std::abs (level) - 0.04));
                if (piece == fittedTo) top = juce::jmax (top, s.getMaximum());
                fittedTo = piece;
                if (std::abs (s.getMaximum() - top) > 1.0e-9) s.setRange (-top, top, 0.1);
            };
            fit (levelA, levelRangeFor[0], hasA ? rf.A->id : juce::Uuid::null(), la);
            fit (levelB, levelRangeFor[1], hasB ? rf.B->id : juce::Uuid::null(), lb);
            levelA.setValue (la, juce::dontSendNotification);
            levelB.setValue (lb, juce::dontSendNotification);
        }
        normaliseBox.setToggleState (hasB && rf.B->normaliseIn, juce::dontSendNotification);
        const bool both = hasA && hasB;
        for (auto* b : std::initializer_list<juce::Component*> { &copyOutIn, &copyInOut, &origA, &origB, &slipLeftToggle, &slipRightToggle })
            b->setEnabled (both || b == &origA || b == &origB);
        origA.setEnabled (hasA); origB.setEnabled (hasB);
        outUntil.setEnabled (hasA); inFrom.setEnabled (hasB);                  // (4.2.24)
        {
            const double gapMs = both ? rf.e->joinGapSeconds (rf.k) * 1000.0 : 0.0;
            const bool apart = both && std::abs (gapMs) >= 0.05;
            closeGapButton.setEnabled (apart);
            // (4.2.20: "silence" only when there is some - a space between the two pieces that their fades play across is no silence. Such a join
            // is committed at the next change (EditDef::commitJoin) and then reads "A ends exactly where B starts"; this is for the one that cannot be.)
            const bool covered = apart && gapMs > 0 && rf.e->soundMeets (rf.k);
            gapLabel.setText (! both ? juce::String() : ! apart ? juce::String ("A ends exactly where B starts")
                              : juce::String (std::abs (gapMs), 1) + " ms " + (covered ? "between A's end and B's start: no silence, the fades play across it"
                                                                               : gapMs > 0 ? "of silence between A and B" : "of overlap between A and B"), juce::dontSendNotification);
            gapLabel.setColour (juce::Label::textColourId, apart ? theme::warn : theme::dimText);
        }
    }
    updatingControls = false;
}

void TrimComponent::refreshReaders()
{
    const auto rf = refs();
    rdA.reset(); rdB.reset(); fsA = fsB = 0;
    ++stamp;
    if (! rf.ok()) return;
    readersForA = rf.A != nullptr ? rf.A->id : juce::Uuid::null(); readersForB = rf.B != nullptr ? rf.B->id : juce::Uuid::null(); readersTrack = trackBox.getSelectedId();
    const int ti = readersTrack - 1;
    if (! juce::isPositiveAndBelow (ti, (int) app.project.tracks.size())) return;
    const auto tid = app.project.tracks[(size_t) ti].id;
    auto open = [&] (const EditRegion& r, juce::int64& fileStart) -> std::unique_ptr<juce::AudioFormatReader>
    {
        fileStart = 0;
        for (auto& f : r.files) if (f.trackId == tid) { fileStart = f.fileStart; return std::unique_ptr<juce::AudioFormatReader> (formats.createReaderFor (f.file)); }
        return nullptr;
    };
    if (rf.A != nullptr) rdA = open (*rf.A, fsA);
    if (rf.B != nullptr) rdB = open (*rf.B, fsB);
}

void TrimComponent::changeListenerCallback (juce::ChangeBroadcaster* src)
{
    if (src == &app.trimWaveZoomChanged)               // the . / , keys of a Trim window, or (3.27.0) compressed waveforms: only how the waveforms are drawn changed
    {
        waves->extraZoom = app.trimWaveZoom;
        waves->shape = app.waveShape (AppContext::waveTrim);
        waveCompressBtn.setToggleState (app.waveCompress[AppContext::waveTrim] > 0, juce::dontSendNotification);
        waves->invalidate();
        return;
    }
    // 4.2.24: the project changed. Nothing here is the project's - the window shows its own copy - unless the EDIT changed: it is locked while
    // this window is open and the history is held, so that should not happen; but a take sent to the edit from a take window, or a fix that
    // was still being made, can get there all the same. Then the copy no longer fits the edit: the window starts again from the edit as it is
    // now, and what had not been written back is dropped (decided with the user on 18 December 2026).
    auto* live = liveEdit();
    if (live == nullptr) { work.reset(); afterCopyChanged(); return; }
    if (work == nullptr || Project::undoHash (*live) != steps.takenHash())
    {
        flushStep();
        const bool had = steps.pending();
        stopAll();
        takeCopy();
        if (had) app.setNotice ("The edit was changed outside the Trim window: what had not been written back was dropped, and the Trim window shows the edit as it is now.");
        afterCopyChanged();
        waves->invalidate();
        return;
    }
    refreshControls();                                 // (a track renamed, say: nothing of the copy changed)
}

void TrimComponent::viewMoved() { waves->invalidate(); syncScrollBar(); }
void TrimComponent::refMoved() { describe(); }

void TrimComponent::dragChanged()
{
    waves->repaint();
    syncScrollBar();
    describe();
}

void TrimComponent::dragFinished()
{
    // at the very start / end of the edit the audio that the moved fade leaves out is cut off the piece (and with Slip right on, what follows moves up to close the space)
    if (auto* e = edit())
    {
        const int k = joinIndex();
        if (k == 0 || k == (int) e->regions.size())
        {
            const editversions::Riders riders (*e);
            // (4.12.0) where the first take's own beginning lies on the timeline, before and after: when the piece grew back to a fade put
            // earlier, the whole edit has moved later by that much (EditDef::trimEdgeToFade) - and the view goes with the music, so the picture
            // stays as it was dragged and it is the start line that comes to stand at the fade
            const auto originWas = k == 0 && ! e->regions.empty() ? e->regions.front().startSample - e->regions.front().srcIn : 0;
            if (e->trimEdgeToFade (k, slipRight()) != 0) { riders.carry (*e); waves->invalidate(); }      // (3.47.0: with Slip right on the pieces after it move up - and what lies over them)
            if (k == 0 && ! e->regions.empty())
                if (const auto later = (e->regions.front().startSample - e->regions.front().srcIn) - originWas; later > 0)
                    centreSample = clampCentre ((double) centreSample + (double) later);
        }
    }
    // 4.2.36: a fade at the start / the end of the edit dragged to (next to) nothing is put back at 25 ms when the copy settles: said, as when it is typed
    bool cut = false, atEnd = false;
    if (auto* e = edit(); e != nullptr && ! e->regions.empty())
    {
        const int k = joinIndex();
        atEnd = k == (int) e->regions.size();
        if ((k == 0 || atEnd) && e->edgeLongFade (atEnd) < 0) cut = e->edgeFadeLength (atEnd) < 0.0011;
    }
    changedHere();                                   // (4.2.24: the drag is in the copy - one step of the window's own; nothing is in the edit before Write Back To Clip)
    if (cut) app.setNotice (juce::String ("The ") + (atEnd ? "end" : "start") + " of an edit always has a fade (a hard cut there can click): it is at 25 ms again.");
}

void TrimComponent::timerCallback()
{
    const bool playing = app.isPlaying();
    // 4.2.23: Space pressed while the screen was busy is answered by the watcher (AppContext::finishQuickStop), not by this window's own
    // handler - a stop by hand all the same, so Loop must not take it for the audition reaching its end and start it again
    if (wasAuditioning && seenQuickStops != app.quickStops) wasAuditioning = false;
    if (wasAuditioning && ! playing && loopToggle.getToggleState()) audition();    // loop
    wasAuditioning = wasAuditioning && playing;
    auditionButton.setButtonText (isAuditioning() && ! shuttleOn ? "Stop  [F2]" : "Audition  [F2]");
    // 4.2.24: a fader that has stood still for half a second is one step of the window's own
    if (stepSoon && ! juce::ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown() && (juce::int32) (juce::Time::getMillisecondCounter() - stepAt) >= 0) { flushStep(); showPending(); }
    // ... and the dial: while it is held the place it has got to is noted; a shuttle that something else stopped (Space, a Stop key) is over
    if (shuttleOn) { if (app.isShuttling()) notePlace(); else { shuttleOn = false; waves->repaint(); } }
    dial.setEnabled (! app.engine.isRecording());
    // Slip Left / Right is one setting for the edit window, this window and the Stream Deck's keys: the boxes follow it
    if (slipLeftToggle.getToggleState() != app.trimSlipLeft)   slipLeftToggle.setToggleState (app.trimSlipLeft, juce::dontSendNotification);
    if (slipRightToggle.getToggleState() != app.trimSlipRight) slipRightToggle.setToggleState (app.trimSlipRight, juce::dontSendNotification);
}

// ------------------------------------------------------------------ editing actions
void TrimComponent::resetFades()
{
    const auto rf = refs();
    if (! rf.ok()) return;
    if (rf.A != nullptr && rf.B != nullptr) rf.e->setDefaultJoinFades (rf.k);
    else if (rf.B != nullptr) rf.e->setEdgeFadeLength (false, kDefaultEdgeFade);            // the start of the edit: the default short fade-in (4.2.17: a long fade there is gone)
    else rf.e->setEdgeFadeLength (true, kDefaultEdgeFade);                                  // the end: the default short fade-out
    if (rf.A != nullptr) rf.A->setOutCurve (FadeCurve::EqualPower);
    if (rf.B != nullptr) rf.B->setInCurve (FadeCurve::EqualPower);
    changedHere();
}

void TrimComponent::copyFade (bool outToIn)
{
    const auto rf = refs();
    if (! rf.ok() || rf.A == nullptr || rf.B == nullptr) return;
    auto* e = rf.e; const int k = rf.k;
    if (outToIn) e->copyOutToIn (k); else e->copyInToOut (k);
    changedHere();
}

void TrimComponent::closeGap()
{
    const auto rf = refs();
    if (! rf.ok() || rf.A == nullptr || rf.B == nullptr) return;
    const auto d = rf.e->closeGap (rf.k);
    if (d != 0) app.setNotice ("B (and everything after it) moved " + juce::String (std::abs (d) / juce::jmax (1.0, rf.e->sampleRate) * 1000.0, 1) + " ms " + (d < 0 ? "earlier" : "later") + " so it meets A");
    recentre();
    changedHere();
}

void TrimComponent::audition()
{
    ++auditionsAsked;
    const auto rf = refs();
    if (! rf.ok()) return;
    auto* e = rf.e;
    if (isAuditioning()) { stopAll(); return; }
    const double rate = e->sampleRate;
    juce::int64 begin = std::numeric_limits<juce::int64>::max(), finish = 0;
    if (rf.A != nullptr) { begin = juce::jmin (begin, rf.A->fadeOutBegin()); finish = juce::jmax (finish, rf.A->fadeOutFinish()); }
    if (rf.B != nullptr) { begin = juce::jmin (begin, rf.B->fadeInBegin());  finish = juce::jmax (finish, rf.B->fadeInFinish()); }
    const double from = juce::jmax (0.0, ((double) begin - preRoll() * rate) / rate);
    const double to = juce::jmin (e->lengthSeconds(), ((double) finish + postRoll() * rate) / rate);
    app.stopPlayback();
    shuttleOn = false; lastPlayed = Stream::Join;
    auto err = app.playEditCopy (*e, from, to);               // (4.2.24: the copy, as the trim has it now - not the edit in the project)
    if (err.isEmpty()) app.playInfo.noFollow = true;          // auditioning a join must not move the edit window's playhead
    if (err.isNotEmpty()) { wasAuditioning = false; showError ("Audition", err); return; }
    wasAuditioning = true; seenQuickStops = app.quickStops;
}

void TrimComponent::playOriginal (bool outgoing)
{
    const auto rf = refs();
    if (! rf.ok() || (outgoing ? rf.A : rf.B) == nullptr) return;
    const auto& r = outgoing ? *rf.A : *rf.B;
    const juce::int64 centre = outgoing ? r.srcOut : r.srcIn;
    app.stopPlayback();
    wasAuditioning = false; shuttleOn = false; lastPlayed = outgoing ? Stream::Out : Stream::In;
    auto err = app.playRegionOriginal (editId, r, centre - (juce::int64) (preRoll() * r.sampleRate), centre + (juce::int64) (postRoll() * r.sampleRate));
    if (err.isNotEmpty()) showError ("Play", err);
}

/** 4.2.24: "Play out stream until edit" - the take going out by itself, from the pre-roll up to the edit point and not a sample further - and
    "Play in stream from edit" - the take coming in by itself, from the edit point on, for the post-roll. No fade of the join is in either (a
    millisecond at the cut, so it does not click): where the sound stops, or starts, IS the edit point. */
void TrimComponent::playStream (bool outgoing)
{
    const auto rf = refs();
    if (! rf.ok() || (outgoing ? rf.A : rf.B) == nullptr) return;
    const auto& r = outgoing ? *rf.A : *rf.B;
    const juce::int64 point = outgoing ? r.srcOut : r.srcIn;
    app.stopPlayback();
    wasAuditioning = false; shuttleOn = false; lastPlayed = outgoing ? Stream::Out : Stream::In;
    auto err = outgoing ? app.playRegionOriginal (editId, r, point - (juce::int64) (preRoll() * r.sampleRate), point, true)
                        : app.playRegionOriginal (editId, r, point, point + (juce::int64) (postRoll() * r.sampleRate), true);
    if (err.isNotEmpty()) showError ("Play", err);
}

void TrimComponent::stopAll() { wasAuditioning = false; shuttleOn = false; app.stopPlayback(); }

// ------------------------------------------------------------------ 4.2.24: the shuttle dial
/** How far either side of the edit point the dial may go (more when the pre- / post-roll is longer). */
static constexpr double kShuttleSide = 10.0;

int TrimComponent::shuttleParked (double& place) const
{
    const int i = (int) (shuttleOn ? shuttleStream : lastPlayed);
    if (shuttlePlace[i] < 0.0) return -1;
    place = shuttlePlace[i];
    return i;
}

void TrimComponent::notePlace()
{
    if (! app.isShuttling()) return;
    const auto rf = refs();
    if (! rf.ok()) return;
    if (shuttleStream == Stream::Join) { shuttlePlace[0] = app.playInfo.startSeconds + app.playedSeconds(); return; }
    const auto* r = shuttleStream == Stream::Out ? rf.A : rf.B;
    if (r != nullptr) shuttlePlace[(int) shuttleStream] = (app.playInfo.startSeconds + app.playedSeconds()) * r->sampleRate;
}

/** The dial is taken hold of: what was played last - the join as it will sound, or one of the two takes by itself - goes into memory about
    the edit point (it is there already when the dial was used a moment ago) and stands still where that sound was playing just now, or where
    the dial left it, or at the edit point. False: nothing can be played (a take is recording, the join has gone). */
bool TrimComponent::shuttleGrab()
{
    const auto rf = refs();
    if (! rf.ok() || work == nullptr) return false;
    Stream what = lastPlayed;
    if ((what == Stream::Out && rf.A == nullptr) || (what == Stream::In && rf.B == nullptr)) what = Stream::Join;
    const auto key = juce::String ((int) what) + ":" + juce::String::toHexString ((juce::int64) Project::undoHash (*work));
    juce::String err;
    if (what == Stream::Join)
    {
        const double rate = work->sampleRate > 0.0 ? work->sampleRate : 48000.0;
        juce::int64 begin = std::numeric_limits<juce::int64>::max(), finish = 0;
        if (rf.A != nullptr) { begin = juce::jmin (begin, rf.A->fadeOutBegin()); finish = juce::jmax (finish, rf.A->fadeOutFinish()); }
        if (rf.B != nullptr) { begin = juce::jmin (begin, rf.B->fadeInBegin());  finish = juce::jmax (finish, rf.B->fadeInFinish()); }
        const double from = juce::jmax (0.0, (double) begin / rate - juce::jmax (kShuttleSide, preRoll()));
        const double to = juce::jmin (work->lengthSeconds(), (double) finish / rate + juce::jmax (kShuttleSide, postRoll()));
        const double point = (double) (rf.B != nullptr ? rf.B->startSample : rf.A->endSample()) / rate;
        double at = isAuditioning() ? app.playheadSeconds() : shuttlePlace[0] >= 0.0 ? shuttlePlace[0] : point;
        if (at < from || at > to) at = point;
        app.stopPlayback();
        err = app.shuttleEditCopy (*work, from, to, at, shuttleKeep, key);
    }
    else
    {
        const bool out = what == Stream::Out;
        const auto& r = out ? *rf.A : *rf.B;
        const juce::int64 point = out ? r.srcOut : r.srcIn;
        const auto side = (juce::int64) (juce::jmax (kShuttleSide, preRoll(), postRoll()) * r.sampleRate);
        const bool playingIt = app.isPlaying() && app.playInfo.kind == AppContext::PlayInfo::Kind::Other && app.playInfo.id == r.id;
        juce::int64 at = playingIt ? (juce::int64) std::llround ((app.playInfo.startSeconds + app.playedSeconds()) * r.sampleRate)
                                   : shuttlePlace[(int) what] >= 0.0 ? (juce::int64) std::llround (shuttlePlace[(int) what]) : point;
        if (at < point - side || at > point + side) at = point;
        app.stopPlayback();
        err = app.shuttleRegionOriginal (editId, r, point - side, point + side, at, shuttleKeep, key);
    }
    wasAuditioning = false;
    if (err.isNotEmpty()) { shuttleOn = false; app.setNotice ("Shuttle: " + err + "."); return false; }
    shuttleStream = what; shuttleOn = true;
    notePlace();
    return true;
}

/** The dial is let go: where its sound has got to is where it starts next time; the sound glides to a standstill (a block) and the play is ended. */
void TrimComponent::shuttleLetGo()
{
    if (! shuttleOn) return;
    notePlace();
    app.setShuttleSpeed (0.0f);
    juce::Component::SafePointer<TrimComponent> self (this);
    juce::Timer::callAfterDelay (80, [self]
    {
        if (self == nullptr || self->dial.held()) return;
        if (self->shuttleOn && self->app.isShuttling()) { self->notePlace(); self->app.stopPlayback(); }
        self->shuttleOn = false;
        self->waves->repaint();
    });
}

void TrimComponent::accept()
{
    stopAll();
    // 4.2.19 (asked for on 15 December 2026: "ONLY the action of Accept the trim edit is saved (so only the confirmed change) in the undo history
    // (this includes Accept, next or previous fade which would also save that action as an undo step"), and 4.2.24 (18 December 2026: "ONLY when
    // the user selects 'Write back to clip' does it actually send that change to the edit window"): everything done on this join since the
    // window opened or last wrote back goes into the edit now, as one undo step. With nothing adjusted, nothing is written and no step is made.
    writeBack (true);
    const auto eid = editId;
    if (app.closeTrim) app.closeTrim (eid);          // closes this window (the component is deleted later)
    if (app.showEdit) app.showEdit (eid);            // back to the edit window
}

void TrimComponent::revert()
{
    stopAll();
    flushStep();
    const bool had = steps.pending();
    takeCopy();                                       // (4.2.24: the edit was never touched - the copy is simply taken again)
    afterCopyChanged();
    if (had) app.setNotice ("Trim window: what you adjusted here was thrown away - the join is as it is in the edit.");
}

void TrimComponent::gotoJoin (const juce::Uuid& rid, bool atEnd)
{
    auto* live = liveEdit();
    if (live == nullptr || live->indexOf (rid) < 0) return;
    stopAll();
    flushStep();
    if (steps.pending()) app.setNotice ("Trim window: what was adjusted on the fade before and not written back was dropped.");
    takeCopy();                                       // (4.2.24: another join - from the edit as it is)
    regionBId = rid; endEdge = atEnd;
    recentre();
    refreshControls();
    refreshReaders();
    waves->invalidate();
    showPending();
}

void TrimComponent::step (int delta)
{
    const auto rf = refs();
    if (! rf.ok()) return;
    const int n = (int) rf.e->regions.size();
    int to = rf.k + delta;
    while (to >= 0 && to <= n && rf.e->isUnnumberedJoin (to)) to += delta;    // only the edits between takes: the joins made by offline fixes and the snips are skipped
    if (to < 0 || to > n) return;
    const auto rid = to == n ? rf.e->regions.back().id : rf.e->regions[(size_t) to].id;      // (the pieces keep their ids through the write back)
    stopAll();
    writeBack (false);                                // what was done on this join goes into the edit: one undo step, made now - before anything is touched on the next join
    gotoJoin (rid, to == n);
}

bool TrimComponent::keyPressed (const juce::KeyPress& k)
{
    const auto c = juce::CharacterFunctions::toLowerCase (k.getTextCharacter());
    if (k == juce::KeyPress::F2Key) { audition(); return true; }
    if (k == juce::KeyPress::spaceKey) { if (app.isPlaying() && ! spaceIsForRecording()) { stopAll(); } return true; }      // Space stops whatever is playing (an audition or the original): ready to listen again
    if (k == juce::KeyPress::returnKey) { accept(); return true; }
    if (k == juce::KeyPress::rightKey) { zoomBy (1.0 / 1.25); return true; }      // right = zoom in
    if (k == juce::KeyPress::leftKey)  { zoomBy (1.25); return true; }            // left = zoom out
    if (c == '.' || c == '>') { app.changeTrimWaveZoom (1.4f);        return true; }          // . bigger waveforms
    if (c == ',' || c == '<') { app.changeTrimWaveZoom (1.0f / 1.4f); return true; }          // , smaller
    if (c == '[') { step (-1); return true; }                                     // accept, then the fade on the left
    if (c == ']') { step (1);  return true; }                                     // accept, then the fade on the right
    if (c == 'a') { copyFade (true);  return true; }
    if (c == 'z') { copyFade (false); return true; }
    return false;
}

void TrimComponent::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& d)
{
    // 3.20.0: Shift + wheel (or a sideways swipe or tilt of the wheel) moves the view left and right; the wheel alone zooms, as before
    const bool sideways = std::abs (d.deltaX) > std::abs (d.deltaY);
    if (sideways || (e.mods.isShiftDown() && d.deltaY != 0.0f))
    {
        auto* ed = edit();
        const double rate = ed != nullptr && ed->sampleRate > 0 ? ed->sampleRate : 48000.0;
        const float amount = sideways ? d.deltaX : d.deltaY;                   // (wheel down / swipe left: later in time)
        centreSample = clampCentre ((double) centreSample - amount * viewSeconds * rate * 0.6);
        viewMoved();
        return;
    }
    if (d.deltaY == 0.0f) return;                                             // (nothing to do: a horizontal-only event used to zoom out)
    zoomBy (d.deltaY > 0 ? 1.0 / 1.25 : 1.25);
}

void TrimComponent::resized()
{
    auto r = getLocalBounds().reduced (8);
    auto head = r.removeFromTop (24);
    infoLabel.setBounds (head);
    {
        auto line = r.removeFromTop (22);                                     // (4.2.14: 2 px more, for the two boxes at its right)
        inLenBox.setBounds (line.removeFromRight (84).reduced (0, 1)); inLenCap.setBounds (line.removeFromRight (104)); line.removeFromRight (10);
        outLenBox.setBounds (line.removeFromRight (84).reduced (0, 1)); outLenCap.setBounds (line.removeFromRight (110)); line.removeFromRight (10);
        fadeLabel.setBounds (line);
    }
    auto controls = r.removeFromBottom (202);                                 // (3.16.0: 93 px less without the nudge rows - the waveforms have it; 4.2.24: one row more)
    hScroll.setBounds (r.removeFromBottom (14));                              // 3.20.0: under the waveforms
    r.removeFromBottom (2);
    waves->setBounds (r);
    syncScrollBar();

    auto row = [&controls] (int h) { auto x = controls.removeFromTop (h); controls.removeFromTop (3); return x; };

    auto r1 = row (28);
    trackCaption.setBounds (r1.removeFromLeft (85)); trackBox.setBounds (r1.removeFromLeft (150));
    r1.removeFromLeft (10);
    curveCaption.setBounds (r1.removeFromLeft (75)); curveBox.setBounds (r1.removeFromLeft (215));
    r1.removeFromLeft (10);
    zoomIn.setBounds (r1.removeFromLeft (75).reduced (2)); zoomOut.setBounds (r1.removeFromLeft (75).reduced (2));
    centreButton.setBounds (r1.removeFromLeft (115).reduced (2));
    resetFade.setBounds (r1.removeFromLeft (130).reduced (2));
    r1.removeFromLeft (6);
    waveCompressBtn.setBounds (r1.removeFromLeft (34).reduced (0, 2));

    auto r2 = row (32);
    wavesBigger.setBounds (r2.removeFromRight (76).reduced (2)); wavesSmaller.setBounds (r2.removeFromRight (76).reduced (2));      // (4.2.23: at the right-hand end - the row above is full at the size the window opens with)
    acceptButton.setBounds (r2.removeFromLeft (204).reduced (2));             // (4.2.24: "Write Back To Clip")
    revertButton.setBounds (r2.removeFromLeft (122).reduced (2));
    r2.removeFromLeft (8);
    prevButton.setBounds (r2.removeFromLeft (234).reduced (2));
    nextButton.setBounds (r2.removeFromLeft (208).reduced (2));
    r2.removeFromLeft (8);
    pendingLabel.setBounds (r2);                                              // "Not in the edit yet"

    auto r3 = row (30);
    copyOutIn.setBounds (r3.removeFromLeft (190).reduced (2));
    copyInOut.setBounds (r3.removeFromLeft (190).reduced (2));
    r3.removeFromLeft (14);
    closeGapButton.setBounds (r3.removeFromLeft (110).reduced (2));
    gapLabel.setBounds (r3.removeFromLeft (420));

    auto rL = row (28);                                                       // the levels of the two takes
    levelACap.setBounds (rL.removeFromLeft (125)); levelA.setBounds (rL.removeFromLeft (270));
    rL.removeFromLeft (14);
    levelBCap.setBounds (rL.removeFromLeft (115)); levelB.setBounds (rL.removeFromLeft (270));
    rL.removeFromLeft (14);
    normaliseBox.setBounds (rL.removeFromLeft (250));

    // 4.2.24: the playing row, and under it the pre- and post-roll; the shuttle dial at their right-hand end, as high as the two rows together
    auto play = controls.removeFromTop (32 + 3 + 28);
    {
        auto d = play.removeFromRight (66);
        dial.setBounds (d.withSizeKeepingCentre (62, 62));
        dialCap.setBounds (play.removeFromRight (56).removeFromBottom (28));
    }
    auto r6 = play.removeFromTop (32);
    play.removeFromTop (3);
    auditionButton.setBounds (r6.removeFromLeft (132).reduced (2));
    origA.setBounds (r6.removeFromLeft (124).reduced (2));
    origB.setBounds (r6.removeFromLeft (124).reduced (2));
    outUntil.setBounds (r6.removeFromLeft (200).reduced (2));
    inFrom.setBounds (r6.removeFromLeft (186).reduced (2));
    stopButton.setBounds (r6.removeFromLeft (60).reduced (2));
    loopToggle.setBounds (r6.removeFromLeft (64));
    auto r7 = play.removeFromTop (28);
    rollCaption.setBounds (r7.removeFromLeft (160));
    preSlider.setBounds (r7.removeFromLeft (200));
    postSlider.setBounds (r7.removeFromLeft (200));
    r7.removeFromLeft (14);
    slipLeftToggle.setBounds (r7.removeFromLeft (95));                        // (4.2.24: the two Slip boxes are here now - the row with the Write Back buttons is full)
    slipRightToggle.setBounds (r7.removeFromLeft (105));
}
} // namespace td
