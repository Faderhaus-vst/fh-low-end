#pragma once

// Anzeige von FH Low End: Spektrum des Ausgangs von 20 Hz bis 1 kHz (logarithmisch), das Fokus-Band als
// hinterlegte Fläche mit zwei ziehbaren Kanten, rechts die aktuelle Contrast-Verstärkung (+/- 12 dB).
// Farben nur aus dem Alu-Theme oder der Plugin-Farbe pc.

#include "PbPlugin.h"
#include "LowEndDsp.h"
#include "FhSmooth.h"
#include <functional>
#include <vector>

class LowEndDisplay : public pb::Display,
                      public juce::SettableTooltipClient
{
public:
    struct Range
    {
        std::function<float()> low, high;
        std::function<void (float lowHz, float highHz)> set;   // mit Geste (Host-Automation)
        std::function<void (bool starting)> gesture;
    };

    LowEndDisplay (LowEndDsp& source, Range r) : dsp (&source), range (std::move (r))
    {
        window.resize ((size_t) fftSize);
        for (int i = 0; i < fftSize; ++i)
            window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) (fftSize - 1));
    }

    /** Für das Editor-Bild: anderen DSP (mit Testsignal gefüllt) zeigen und sofort auswerten. */
    void showStatic (LowEndDsp& source)
    {
        dsp = &source;
        analyse();
        spectrum.snap();
        shownGain = dsp->contrastGainDb.load();
        staticView = true;
        repaint();
    }

    //--- Zeichnen ---------------------------------------------------------------------
    void paintBackground (juce::Graphics& g, juce::Rectangle<float>, const ds::AluTheme& t, juce::Colour) override
    {
        const auto plot = plotArea();
        g.setFont (ds::alu::scaleFont());

        for (float db = 0.0f; db >= minDb; db -= 12.0f)
        {
            const float y = yForDb (db);
            g.setColour (db == 0.0f ? t.gridStrong : t.grid);
            g.fillRect (juce::Rectangle<float> (plot.getX(), y, plot.getWidth(), 1.0f));
        }

        for (float hz : { 20.0f, 30.0f, 40.0f, 50.0f, 60.0f, 80.0f, 100.0f, 150.0f, 200.0f, 300.0f, 400.0f, 500.0f, 700.0f, 1000.0f })
        {
            const float x = xForHz (hz);
            const bool major = hz == 20.0f || hz == 50.0f || hz == 100.0f || hz == 200.0f || hz == 500.0f || hz == 1000.0f;
            g.setColour (major ? t.gridStrong : t.grid);
            g.fillRect (juce::Rectangle<float> (x, plot.getY(), 1.0f, plot.getHeight()));
            if (major)
            {
                g.setColour (t.scale);
                const juce::String text = hz >= 1000.0f ? "1k" : juce::String (juce::roundToInt (hz));
                g.drawText (text, juce::Rectangle<float> (x - 20.0f, plot.getBottom() + 3.0f, 40.0f, 13.0f),
                            juce::Justification::centred);
            }
        }

        // Contrast-Meter rechts: Schiene und Skala
        const auto m = meterArea();
        g.setColour (t.ledOff);
        g.fillRoundedRectangle (m, 2.0f);
        g.setColour (t.gridStrong);
        g.fillRect (juce::Rectangle<float> (m.getX() - 3.0f, m.getCentreY(), m.getWidth() + 6.0f, 1.0f));
        g.setColour (t.scale);
        for (float db : { 12.0f, 0.0f, -12.0f })
            g.drawText (ds::alu::withRealMinus (db > 0 ? "+" + juce::String ((int) db) : juce::String ((int) db)),
                        juce::Rectangle<float> (m.getRight() + 4.0f, yForMeter (db) - 6.0f, 26.0f, 13.0f),
                        juce::Justification::centredLeft);
    }

    void paintContent (juce::Graphics& g, juce::Rectangle<float>, const ds::AluTheme& t, juce::Colour pc) override
    {
        const auto plot = plotArea();
        float lo = range.low(), hi = range.high();
        LowEndDsp::clampRange (lo, hi);
        const float x0 = xForHz (lo), x1 = xForHz (hi);

        // Fokus-Band als Fläche pc 14 % (7b)
        g.setColour (pc.withAlpha (0.14f));
        g.fillRect (juce::Rectangle<float> (x0, plot.getY(), x1 - x0, plot.getHeight()));

        // Spektrum: Fläche weiß 8 %, Linie im Band in pc, außerhalb gedämpft
        juce::Path line, area;
        const int cols = juce::jmax (2, (int) plot.getWidth() / 2);
        levels.resize ((size_t) cols + 1);
        points.resize ((size_t) cols + 1);
        for (int c = 0; c <= cols; ++c)
            levels[(size_t) c] = levelAt (hzForX (plot.getX() + (float) c * plot.getWidth() / (float) cols));
        pb::smooth::gaussian (levels, 2.0f, scratch);
        for (int c = 0; c <= cols; ++c)
            points[(size_t) c] = { plot.getX() + (float) c * plot.getWidth() / (float) cols, yForDb (levels[(size_t) c]) };
        pb::smooth::addCurve (line, points);
        area.startNewSubPath (plot.getX(), plot.getBottom());
        pb::smooth::addCurve (area, points, false);
        area.lineTo (plot.getRight(), plot.getBottom());
        area.closeSubPath();
        {
            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (plot.toNearestInt());
            g.setColour (t.reference);
            g.fillPath (area);
            g.setColour (t.readout.withAlpha (0.35f));
            g.strokePath (line, juce::PathStrokeType (1.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.reduceClipRegion (juce::Rectangle<float> (x0, plot.getY(), x1 - x0, plot.getHeight()).toNearestInt());
            g.setColour (pc.withAlpha (0.20f));
            g.fillPath (area);
            ds::alu::strokeGlow (g, line, pc, 2.0f, 2.2f);
        }

        // Kanten mit Griffen
        for (float x : { x0, x1 })
        {
            g.setColour (pc.withAlpha (0.8f));
            g.fillRect (juce::Rectangle<float> (x - 0.5f, plot.getY(), 1.0f, plot.getHeight()));
            ds::alu::drawHandle (g, { x, plot.getBottom() - 12.0f }, pc, t);
        }

        // Statuszeile oben links (7a, Kit): pc, 11 px SemiBold, Großbuchstaben, Einheiten bleiben
        drawStatus (g, plot, pb::tr ("label.range", juce::roundToInt (lo), juce::roundToInt (hi)), juce::Justification::topLeft);

        // Contrast-Meter: von der Mitte nach oben (+) oder unten (-)
        const auto m = meterArea();
        const float yz = yForMeter (0.0f), yv = yForMeter (shownGain);
        if (std::abs (yv - yz) > 0.5f)
        {
            juce::Path bar;
            bar.addRoundedRectangle (juce::Rectangle<float> (m.getX(), juce::jmin (yz, yv), m.getWidth(), std::abs (yv - yz)), 2.0f);
            ds::alu::fillGlow (g, bar, pc, 4.0f);
        }
    }

    //--- Ziehen -----------------------------------------------------------------------
    void mouseDown (const juce::MouseEvent& e) override
    {
        float lo = range.low(), hi = range.high();
        LowEndDsp::clampRange (lo, hi);
        const float x = (float) e.x, x0 = xForHz (lo), x1 = xForHz (hi);
        dragLow = lo;
        dragHigh = hi;
        if (std::abs (x - x0) < 8.0f)        drag = Drag::low;
        else if (std::abs (x - x1) < 8.0f)   drag = Drag::high;
        else if (x > x0 && x < x1)           drag = Drag::both;
        else                                 drag = Drag::none;
        if (drag != Drag::none)
            range.gesture (true);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (drag == Drag::none)
            return;
        const float hz = hzForX ((float) e.x);
        if (drag == Drag::low)
            range.set (juce::jlimit (20.0f, 250.0f, juce::jmin (hz, dragHigh / 1.414f)), dragHigh);
        else if (drag == Drag::high)
            range.set (dragLow, juce::jlimit (50.0f, 500.0f, juce::jmax (hz, dragLow * 1.414f)));
        else
        {
            // ganzes Band verschieben, Breite (Verhältnis) bleibt
            float factor = hz / hzForX ((float) e.getMouseDownX());
            factor = juce::jlimit (20.0f / dragLow, 250.0f / dragLow, factor);
            factor = juce::jlimit (50.0f / dragHigh, 500.0f / dragHigh, factor);
            range.set (dragLow * factor, dragHigh * factor);
        }
        repaint();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (drag != Drag::none)
            range.gesture (false);
        drag = Drag::none;
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        float lo = range.low(), hi = range.high();
        LowEndDsp::clampRange (lo, hi);
        const float x = (float) e.x;
        const bool edge = std::abs (x - xForHz (lo)) < 8.0f || std::abs (x - xForHz (hi)) < 8.0f;
        setMouseCursor (edge ? juce::MouseCursor::LeftRightResizeCursor
                             : (x > xForHz (lo) && x < xForHz (hi) ? juce::MouseCursor::DraggingHandCursor
                                                                   : juce::MouseCursor::NormalCursor));
    }

private:
    static constexpr int fftOrder = 13, fftSize = 1 << fftOrder;
    static constexpr float minHz = 20.0f, maxHz = 1000.0f, minDb = -84.0f;

    enum class Drag { none, low, high, both };

    LowEndDsp* dsp;
    Range range;
    juce::dsp::FFT fft { fftOrder };
    std::vector<float> window, levels, scratch;
    std::vector<juce::Point<float>> points;
    pb::smooth::SmoothValues spectrum { fftSize / 2, -120.0f };
    int lastEnd = -1;
    bool staticView = false;
    std::vector<float> work = std::vector<float> ((size_t) fftSize * 2);
    float shownGain = 0.0f;
    Drag drag = Drag::none;
    float dragLow = 30.0f, dragHigh = 200.0f;

    juce::Rectangle<float> plotArea() const
    {
        return wellArea().reduced (10.0f, 8.0f).withTrimmedBottom (14.0f).withTrimmedRight (46.0f);
    }

    juce::Rectangle<float> meterArea() const
    {
        const auto p = plotArea();
        return { p.getRight() + 12.0f, p.getY() + 18.0f, 6.0f, p.getHeight() - 22.0f };
    }

    float xForHz (float hz) const
    {
        const auto p = plotArea();
        return p.getX() + p.getWidth() * std::log (hz / minHz) / std::log (maxHz / minHz);
    }

    float hzForX (float x) const
    {
        const auto p = plotArea();
        return minHz * std::pow (maxHz / minHz, juce::jlimit (0.0f, 1.0f, (x - p.getX()) / p.getWidth()));
    }

    float yForDb (float db) const
    {
        const auto p = plotArea();
        return p.getY() + p.getHeight() * juce::jlimit (0.0f, 1.0f, db / minDb);
    }

    float yForMeter (float db) const
    {
        const auto m = meterArea();
        return m.getCentreY() - juce::jlimit (-12.0f, 12.0f, db) / 12.0f * m.getHeight() * 0.5f;
    }

    float levelAt (float hz) const
    {
        const float bin = hz / (float) dsp->getSampleRate() * (float) fftSize;
        return pb::smooth::cubicAt (spectrum.data(), spectrum.size(), juce::jmax (1.0f, bin));
    }

    void analyse()
    {
        const int end = dsp->ringWrite.load (std::memory_order_acquire);
        if (end == lastEnd)
            return;   // nichts Neues vom Audio-Thread
        lastEnd = end;
        for (int i = 0; i < fftSize; ++i)
            work[(size_t) i] = dsp->ring[(size_t) ((end - fftSize + i) & (LowEndDsp::ringSize - 1))] * window[(size_t) i];
        std::fill (work.begin() + fftSize, work.end(), 0.0f);
        fft.performFrequencyOnlyForwardTransform (work.data(), true);

        const float norm = 4.0f / (float) fftSize;   // Hann: Sinus mit Amplitude 1 -> 0 dB
        spectrum.feed ([&] (int k) { return juce::Decibels::gainToDecibels (work[(size_t) k] * norm, -120.0f); });
    }

    /** Ein Bild (dt Sekunden seit dem letzten): schnell hoch, langsam runter. */
    void frame (double dt)
    {
        if (staticView)
            return;
        analyse();
        spectrum.advance (dt, 30.0f, 220.0f);
        const float target = dsp->contrastGainDb.load();
        shownGain += (target - shownGain) * pb::smooth::approach (dt, std::abs (target) > std::abs (shownGain) ? 20.0f : 205.0f);
        repaint();
    }

    pb::smooth::FrameClock clock { *this, [this] (double dt) { frame (dt); } };   // zuletzt: wird zuerst gelöscht
};
