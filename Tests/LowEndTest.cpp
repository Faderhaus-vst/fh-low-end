// Messprogramm für FH Low End - läuft im Release-CI, Release nur wenn alles grün ist.
#include "LowEndDsp.h"
#include "PbTest.h"

using pbtest::Buffer;

namespace
{
    constexpr double sr = 48000.0;
    constexpr double twoPi = juce::MathConstants<double>::twoPi;

    /** Bass-Schläge: 60 Hz, schneller Anschlag, Ausklang 150 ms, alle 0,5 s. */
    Buffer kicks (double seconds, double hz = 60.0, float amp = 0.6f)
    {
        auto b = pbtest::silence (seconds, sr);
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const double t = i / sr, beat = std::fmod (t, 0.5);
            const float x = amp * (float) (std::exp (-beat / 0.15) * std::sin (twoPi * hz * beat));
            b.setSample (0, i, x);
            b.setSample (1, i, x);
        }
        return b;
    }

    void addSine (Buffer& b, double hz, float amp)
    {
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
            for (int i = 0; i < b.getNumSamples(); ++i)
                b.addSample (ch, i, amp * (float) std::sin (twoPi * hz * i / sr));
    }

    void run (LowEndDsp& dsp, Buffer& b, const LowEndDsp::Settings& s, int block = 512)
    {
        for (int pos = 0; pos < b.getNumSamples(); pos += block)
        {
            const int n = juce::jmin (block, b.getNumSamples() - pos);
            Buffer view (b.getArrayOfWritePointers(), b.getNumChannels(), pos, n);
            dsp.process (view, s);
        }
    }

    Buffer processed (Buffer in, const LowEndDsp::Settings& s, int channels = 2)
    {
        LowEndDsp dsp;
        dsp.prepare (sr, 512, channels);
        run (dsp, in, s);
        return in;
    }

    /** Scheitelfaktor (Spitze zu RMS) in dB über die zweite Hälfte. */
    float crestDb (const Buffer& b)
    {
        const int start = b.getNumSamples() / 2, len = b.getNumSamples() - start;
        return pbtest::toDb (pbtest::peak (b, start, len)) - pbtest::rmsDb (b, start, len);
    }

    float sineDb (const Buffer& b, double hz)
    {
        const int start = b.getNumSamples() / 2;
        return pbtest::toDb (pbtest::magnitudeAt (b, hz, sr, 0, start, b.getNumSamples() - start));
    }
}

int main()
{
    pbtest::Report r ("FH Low End");
    LowEndDsp::Settings neutral;

    // Stille bleibt Stille
    {
        auto x = processed (pbtest::silence (0.5, sr), [] { LowEndDsp::Settings s; s.contrast = 1.0f; s.gainDb = 12.0f; return s; }());
        r.check (pbtest::peak (x) < 1.0e-6f, "Stille bleibt still (Contrast +100 %, Gain +12 dB)");
    }

    // Neutral: Frequenzgang flach (Weiche summiert zum Allpass)
    for (double hz : { 25.0, 60.0, 120.0, 400.0, 1000.0, 8000.0 })
    {
        auto x = processed (pbtest::sine (hz, 2.0, sr, 0.5f), neutral);
        const float db = sineDb (x, hz) - pbtest::toDb (0.5f);
        r.check (pbtest::near (db, 0.0f, 0.1f), "neutral flach bei " + juce::String (hz, 0) + " Hz: " + pbtest::fmt (db) + " dB");
    }

    // Latenz: Impulsantwort hat ihre Spitze am Anfang (Allpass verschiebt nur die Phase des Basses)
    {
        auto x = processed (pbtest::impulse (4800, 100), neutral);
        const int at = pbtest::indexOfPeak (x) - 100;
        r.check (at >= 0 && at <= 2, "Latenz 0: Impuls kommt bei " + juce::String (at) + " Samples");
    }

    // Wirkung Punchy: Contrast + macht Schläge spitzer, Contrast - glatter
    {
        const auto in = kicks (4.0);
        const float c0 = crestDb (processed (in, neutral));
        LowEndDsp::Settings up;   up.contrast = 1.0f;
        LowEndDsp::Settings down; down.contrast = -1.0f;
        const float cUp = crestDb (processed (in, up)), cDown = crestDb (processed (in, down));
        r.check (cUp - c0 > 1.5f, "Punchy Contrast +100 %: Scheitelfaktor +" + pbtest::fmt (cUp - c0) + " dB (> 1,5)");
        r.check (c0 - cDown > 1.0f, "Punchy Contrast -100 %: Scheitelfaktor -" + pbtest::fmt (c0 - cDown) + " dB (> 1,0)");
    }

    // Wirkung Smooth: Unterschied laute/leise Noten (1 s laut, 1 s leise, 70 Hz) wächst bzw. schrumpft
    {
        auto in = pbtest::silence (8.0, sr);
        for (int i = 0; i < in.getNumSamples(); ++i)
        {
            const double t = i / sr;
            const float amp = std::fmod (t, 2.0) < 1.0 ? 0.5f : 0.125f;   // 12 dB Unterschied
            const float x = amp * (float) std::sin (twoPi * 70.0 * t);
            in.setSample (0, i, x);
            in.setSample (1, i, x);
        }
        const auto spread = [] (const Buffer& b)
        {
            const int sec = (int) sr;   // vorletztes Paar: laut 4..5 s, leise 5..6 s, jeweils die zweite Hälfte
            return pbtest::rmsDb (b, 4 * sec + sec / 2, sec / 2) - pbtest::rmsDb (b, 5 * sec + sec / 2, sec / 2);
        };
        LowEndDsp::Settings up;   up.mode = LowEndDsp::Mode::smooth; up.contrast = 1.0f;
        LowEndDsp::Settings down; down.mode = LowEndDsp::Mode::smooth; down.contrast = -1.0f;
        const float s0 = spread (processed (in, neutral)), sUp = spread (processed (in, up)), sDown = spread (processed (in, down));
        r.check (pbtest::near (s0, 12.0f, 0.3f), "Smooth neutral: Notenabstand " + pbtest::fmt (s0) + " dB (12)");
        r.check (sUp - s0 > 1.0f, "Smooth Contrast +100 %: Notenabstand +" + pbtest::fmt (sUp - s0) + " dB (> 1)");
        r.check (s0 - sDown > 1.0f, "Smooth Contrast -100 %: Notenabstand -" + pbtest::fmt (s0 - sDown) + " dB (> 1)");
    }

    // Nur im Bassbereich: Ton über dem Band bleibt, auch bei maximaler Bearbeitung
    {
        auto in = kicks (3.0);
        addSine (in, 2000.0, 0.2f);
        LowEndDsp::Settings hard; hard.contrast = 1.0f; hard.gainDb = 12.0f;
        const auto x = processed (in, hard);
        const float d = sineDb (x, 2000.0) - sineDb (in, 2000.0);
        r.check (pbtest::near (d, 0.0f, 0.2f), "2 kHz unverändert bei Contrast +100 %/Gain +12: " + pbtest::fmt (d) + " dB");

        const auto y = processed (in, [] { LowEndDsp::Settings s; s.contrast = -1.0f; s.gainDb = -12.0f; return s; }());
        const float d2 = sineDb (y, 2000.0) - sineDb (in, 2000.0);
        r.check (pbtest::near (d2, 0.0f, 0.2f), "2 kHz unverändert bei Contrast -100 %/Gain -12: " + pbtest::fmt (d2) + " dB");
    }

    // Unter dem Band bleibt: Band 100-300 Hz, Schläge bei 150 Hz, 30 Hz-Ton darf sich nicht ändern
    {
        auto in = kicks (3.0, 150.0);
        addSine (in, 30.0, 0.2f);
        LowEndDsp::Settings s; s.contrast = 1.0f; s.gainDb = 12.0f; s.lowHz = 100.0f; s.highHz = 300.0f;
        const auto x = processed (in, s);
        const float d = sineDb (x, 30.0) - sineDb (in, 30.0);
        r.check (pbtest::near (d, 0.0f, 0.5f), "30 Hz unter dem Band (100-300 Hz) unverändert: " + pbtest::fmt (d) + " dB");
    }

    // Gain wirkt nur im Fokus-Band
    {
        LowEndDsp::Settings s; s.gainDb = 6.0f;
        const auto in = pbtest::sine (80.0, 2.0, sr, 0.25f);
        const float d = sineDb (processed (in, s), 80.0) - sineDb (in, 80.0);
        r.check (d > 5.0f && d < 6.5f, "Gain +6 dB bei 80 Hz (im Band 30-200 Hz): " + pbtest::fmt (d) + " dB");
        const auto hi = pbtest::sine (1500.0, 2.0, sr, 0.25f);
        const float dHi = sineDb (processed (hi, s), 1500.0) - sineDb (hi, 1500.0);
        r.check (pbtest::near (dHi, 0.0f, 0.1f), "Gain +6 dB: 1,5 kHz unverändert " + pbtest::fmt (dHi) + " dB");
    }

    // Solo: nur das Fokus-Band
    {
        auto in = pbtest::sine (80.0, 2.0, sr, 0.25f);
        addSine (in, 2000.0, 0.25f);
        LowEndDsp::Settings s; s.solo = true;
        const auto x = processed (in, s);
        r.check (sineDb (x, 2000.0) < sineDb (in, 2000.0) - 40.0f, "Solo: 2 kHz um mehr als 40 dB leiser");
        r.check (sineDb (x, 80.0) > sineDb (in, 80.0) - 1.0f, "Solo: 80 Hz bleibt");
    }

    // Keine Knackser beim Verstellen aller Regler (80 Hz-Ton, Werte springen jeden Block)
    {
        LowEndDsp dsp;
        dsp.prepare (sr, 256, 2);
        auto x = pbtest::sine (80.0, 3.0, sr, 0.3f);
        const float inStep = pbtest::maxStep (x);
        juce::Random rng (5);
        for (int pos = 0; pos < x.getNumSamples(); pos += 256)
        {
            LowEndDsp::Settings s;
            s.mode = rng.nextBool() ? LowEndDsp::Mode::smooth : LowEndDsp::Mode::punchy;
            s.contrast = rng.nextFloat() * 2.0f - 1.0f;
            s.gainDb = rng.nextFloat() * 24.0f - 12.0f;
            s.lowHz = 20.0f + rng.nextFloat() * 230.0f;
            s.highHz = 50.0f + rng.nextFloat() * 450.0f;
            s.solo = rng.nextInt (8) == 0;
            Buffer view (x.getArrayOfWritePointers(), 2, pos, juce::jmin (256, x.getNumSamples() - pos));
            dsp.process (view, s);
        }
        const float step = pbtest::maxStep (x);
        r.check (pbtest::allFinite (x), "wilde Reglerwechsel: keine ungültigen Werte");
        r.check (step < inStep * 6.0f, "wilde Reglerwechsel: größter Sprung " + pbtest::fmt (step, 4) + " (Ton allein "
                                        + pbtest::fmt (inStep, 4) + ")");
    }

    // Keine NaN/Inf: lautes Rauschen, Gleichspannung, sehr leise Signale, Mono
    {
        LowEndDsp::Settings s; s.contrast = 1.0f; s.gainDb = 12.0f; s.lowHz = 20.0f; s.highHz = 500.0f;
        auto n = processed (pbtest::noise (2.0, sr, 1.0f), s);
        r.check (pbtest::allFinite (n), "lautes Rauschen: keine ungültigen Werte");

        auto dc = pbtest::silence (1.0, sr);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < dc.getNumSamples(); ++i)
                dc.setSample (ch, i, 1.0f);
        r.check (pbtest::allFinite (processed (dc, s)), "Gleichspannung: keine ungültigen Werte");

        auto tiny = processed (pbtest::noise (1.0, sr, 1.0e-7f), s);
        r.check (pbtest::allFinite (tiny) && pbtest::peak (tiny) < 1.0e-5f, "sehr leises Rauschen wird nicht hochgezogen");

        LowEndDsp::Settings sm; sm.mode = LowEndDsp::Mode::smooth; sm.contrast = -1.0f;
        auto mono = processed (kicks (2.0, 60.0, 0.6f), sm, 1);
        r.check (pbtest::allFinite (mono) && pbtest::peak (mono) > 0.1f, "Mono: läuft, Signal da");
    }

    return r.finish();
}
