#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>

/** DSP von FH Low End - ohne JUCE-Processor, damit der Test ihn direkt messen kann.

    Weiche (Linkwitz-Riley 4. Ordnung, Summe = Allpass, Pegel unverändert) teilt in drei Bänder:
        unter "low"  |  Fokus-Band low..high  |  über "high"
    Nur das Fokus-Band wird bearbeitet. Ein schneller und ein langsamer Hüllkurvenfolger messen, wie weit der
    Bass gerade über bzw. unter seinem eigenen Mittel liegt. Contrast > 0 vergrößert diesen Abstand (lauter
    Anschlag lauter, Ausklang leiser), Contrast < 0 glättet ihn. Mode wählt die Zeitkonstanten:
        Punchy: kurz (Anschläge von Kick und Bass)    Smooth: lang (Lautstärke über Noten hinweg)
    Gain hebt oder senkt das Fokus-Band als Ganzes. Latenz 0. */
class LowEndDsp
{
public:
    enum class Mode { punchy = 0, smooth = 1 };

    struct Settings
    {
        Mode mode = Mode::punchy;
        float contrast = 0.0f;   // -1..+1
        float gainDb = 0.0f;     // -12..+12
        float lowHz = 30.0f;     // untere Kante des Fokus-Bands
        float highHz = 200.0f;   // obere Kante
        bool solo = false;       // nur das Fokus-Band hören
    };

    void prepare (double sampleRate, int maxBlockSize, int numChannels);
    void reset();

    /** Verarbeitet den Block an Ort und Stelle. Einstellungen werden pro Block übernommen und geglättet. */
    void process (juce::AudioBuffer<float>&, const Settings&);

    /** Untere/obere Kante, wie sie der DSP tatsächlich benutzt (Mindestabstand eine halbe Oktave). */
    static void clampRange (float& lowHz, float& highHz);

    //--- Anzeige (Audio-Thread schreibt, Editor liest) ------------------------------------
    static constexpr int ringSize = 1 << 14;
    std::array<float, ringSize> ring {};          // Ausgang, Mono-Summe
    std::atomic<int> ringWrite { 0 };
    std::atomic<float> contrastGainDb { 0.0f };   // aktuelle Contrast-Verstärkung (+/- dB), größter Betrag im Block
    double getSampleRate() const noexcept { return sampleRate; }

private:
    double sampleRate = 44100.0;
    int channels = 2;

    juce::dsp::LinkwitzRileyFilter<float> splitHigh, splitLow, allpassLow;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> lowHz { 30.0f }, highHz { 200.0f };
    juce::SmoothedValue<float> contrast { 0.0f }, gainDb { 0.0f }, solo { 0.0f };

    float fastEnv = 0.0f, slowEnv = 0.0f, gainState = 0.0f;   // gainState in dB

    struct Coeffs { float fastAtt, fastRel, slowAtt, slowRel, gainSmooth, strength; };
    Coeffs coeffs (Mode) const;
};
