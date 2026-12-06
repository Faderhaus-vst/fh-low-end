#include "LowEndDsp.h"

namespace
{
    float coeffFor (double sr, float ms) { return (float) std::exp (-1.0 / (sr * 0.001 * (double) ms)); }

    void follow (float& env, float x, float att, float rel)
    {
        const float c = x > env ? att : rel;
        env = x + c * (env - x);
    }
}

void LowEndDsp::clampRange (float& lo, float& hi)
{
    lo = juce::jlimit (20.0f, 250.0f, lo);
    hi = juce::jlimit (50.0f, 500.0f, hi);
    hi = juce::jmax (hi, lo * 1.414f);   // mindestens eine halbe Oktave breit
}

LowEndDsp::Coeffs LowEndDsp::coeffs (Mode m) const
{
    // Punchy: Anschlag gegen die letzten ~250 ms. Smooth: Notenlautstärke gegen die letzte Sekunde.
    if (m == Mode::punchy)
        return { coeffFor (sampleRate, 0.8f), coeffFor (sampleRate, 30.0f),
                 coeffFor (sampleRate, 30.0f), coeffFor (sampleRate, 250.0f),
                 coeffFor (sampleRate, 1.5f), 1.0f };
    return { coeffFor (sampleRate, 10.0f), coeffFor (sampleRate, 90.0f),
             coeffFor (sampleRate, 250.0f), coeffFor (sampleRate, 1200.0f),
             coeffFor (sampleRate, 12.0f), 1.6f };
}

void LowEndDsp::prepare (double newSampleRate, int maxBlockSize, int numChannels)
{
    sampleRate = newSampleRate;
    channels = juce::jmax (1, numChannels);
    juce::dsp::ProcessSpec spec { sampleRate, (juce::uint32) juce::jmax (1, maxBlockSize), (juce::uint32) channels };

    splitHigh.setType (juce::dsp::LinkwitzRileyFilterType::lowpass);
    splitLow.setType (juce::dsp::LinkwitzRileyFilterType::lowpass);
    allpassLow.setType (juce::dsp::LinkwitzRileyFilterType::allpass);
    for (auto* f : { &splitHigh, &splitLow, &allpassLow })
        f->prepare (spec);

    for (auto* s : { &contrast, &gainDb, &solo })
        s->reset (sampleRate, 0.03);
    lowHz.reset (sampleRate, 0.05);
    highHz.reset (sampleRate, 0.05);
    reset();
}

void LowEndDsp::reset()
{
    for (auto* f : { &splitHigh, &splitLow, &allpassLow })
        f->reset();
    fastEnv = slowEnv = gainState = 0.0f;
    contrastGainDb.store (0.0f);
}

void LowEndDsp::process (juce::AudioBuffer<float>& buffer, const Settings& s)
{
    const int n = buffer.getNumSamples();
    const int numCh = juce::jmin (buffer.getNumChannels(), channels);
    if (n == 0 || numCh == 0)
        return;

    float lo = s.lowHz, hi = s.highHz;
    clampRange (lo, hi);
    lowHz.setTargetValue (lo);
    highHz.setTargetValue (hi);
    contrast.setTargetValue (juce::jlimit (-1.0f, 1.0f, s.contrast));
    gainDb.setTargetValue (juce::jlimit (-24.0f, 24.0f, s.gainDb));
    solo.setTargetValue (s.solo ? 1.0f : 0.0f);

    const auto c = coeffs (s.mode);
    float* data[2] = { buffer.getWritePointer (0), buffer.getWritePointer (numCh > 1 ? 1 : 0) };
    int w = ringWrite.load (std::memory_order_relaxed);
    float peakGain = 0.0f;

    for (int i = 0; i < n; ++i)
    {
        // Weichen-Frequenzen geglättet nachführen (alle 16 Samples neue Koeffizienten)
        const float loNow = lowHz.getNextValue(), hiNow = highHz.getNextValue();
        if ((i & 15) == 0)
        {
            splitHigh.setCutoffFrequency (hiNow);
            splitLow.setCutoffFrequency (loNow);
            allpassLow.setCutoffFrequency (loNow);
        }

        float sub[2] {}, band[2] {}, top[2] {};
        float level = 0.0f;
        for (int ch = 0; ch < numCh; ++ch)
        {
            float below = 0.0f, above = 0.0f;
            splitHigh.processSample (ch, data[ch][i], below, above);
            splitLow.processSample (ch, below, sub[ch], band[ch]);
            top[ch] = allpassLow.processSample (ch, above);   // gleiche Phase wie sub + band
            level = juce::jmax (level, std::abs (band[ch]));
        }

        // Abstand der schnellen zur langsamen Hüllkurve (dB): > 0 Anschlag, < 0 Ausklang
        follow (fastEnv, level, c.fastAtt, c.fastRel);
        follow (slowEnv, level, c.slowAtt, c.slowRel);
        constexpr float floorLevel = 1.0e-4f;   // -80 dBFS: darunter nichts verstärken (Rauschen, Ausklang)
        float diffDb = 0.0f;
        if (slowEnv > floorLevel)
            diffDb = juce::jlimit (-30.0f, 30.0f, 20.0f * std::log10 ((fastEnv + 1.0e-9f) / slowEnv));

        const float targetDb = juce::jlimit (-12.0f, 12.0f, contrast.getNextValue() * c.strength * diffDb);
        gainState = targetDb + c.gainSmooth * (gainState - targetDb);
        peakGain = std::abs (gainState) > std::abs (peakGain) ? gainState : peakGain;

        const float g = juce::Decibels::decibelsToGain (gainState + gainDb.getNextValue());
        const float sl = solo.getNextValue();
        float mono = 0.0f;
        for (int ch = 0; ch < numCh; ++ch)
        {
            const float b = band[ch] * g;
            const float out = b + (1.0f - sl) * (sub[ch] + top[ch]);
            data[ch][i] = out;
            mono += out;
        }

        ring[(size_t) w] = mono / (float) numCh;
        w = (w + 1) & (ringSize - 1);
    }

    ringWrite.store (w, std::memory_order_release);
    contrastGainDb.store (peakGain);
    for (auto* f : { &splitHigh, &splitLow, &allpassLow })
        f->snapToZero();
}
