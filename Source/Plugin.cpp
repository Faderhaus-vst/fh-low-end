#include "PbPlugin.h"
#include "LowEndDsp.h"
#include "LowEndDisplay.h"

using namespace juce;

/** FH Low End: Bass klarer oder punchiger - Mode (Punchy/Smooth), Contrast, Gain, Fokus-Band. Latenz 0. */
class LowEndProcessor : public pb::Processor
{
public:
    LowEndProcessor() : pb::Processor (createLayout()) {}

    static pb::Layout createLayout()
    {
        pb::Layout layout;
        layout.add (pb::choiceParam ("mode", "param.mode", { "choice.mode.punchy", "choice.mode.smooth" }, 0));
        layout.add (pb::floatParam ("contrast", "param.contrast", -100.0f, 100.0f, 0.0f, "%", 0.0f, 0));
        layout.add (pb::dbParam ("gain", "param.gain", -12.0f, 12.0f, 0.0f));
        layout.add (pb::hzParam ("low", "param.low", 20.0f, 250.0f, 30.0f));
        layout.add (pb::hzParam ("high", "param.high", 50.0f, 500.0f, 200.0f));
        layout.add (pb::boolParam ("solo", "param.solo", false));
        return layout;
    }

    StringArray getEditorParameters() const override { return { "mode", "contrast", "gain", "low", "high", "solo" }; }
    Point<int> getEditorSize() const override { return { 760, 400 }; }
    Colour getPluginColour() const override { return Colour (0xffffb020); }   // Schema 7b: Low End

    // Gain ist ein Pegel (Fader, 7b)
    pb::ControlStyle getControlStyle (const String& id) const override
    {
        pb::ControlStyle s;
        if (id == "gain") s.widget = pb::Widget::fader;
        return s;
    }

    // Werks-Presets: je Kategorie von zurückhaltend bis extrem. Nur Abweichungen vom Standard
    // (Punchy, Contrast 0 %, Gain 0 dB, 30-200 Hz, Solo aus).
    std::vector<pb::Preset> getFactoryPresets() const override
    {
        return {
            { "cat.master", "preset.tighterLows",  { { "contrast", 20 },  { "low", 30 }, { "high", 160 } } },
            { "cat.master", "preset.masterPunch",  { { "contrast", 40 },  { "gain", 0.5f }, { "low", 35 }, { "high", 180 } } },
            { "cat.master", "preset.smoothLows",   { { "mode", 1 }, { "contrast", -30 }, { "low", 25 } } },
            { "cat.master", "preset.calmBoom",     { { "mode", 1 }, { "contrast", -55 }, { "gain", -1 }, { "high", 250 } } },

            { "cat.kickBass", "preset.kickSnap",   { { "contrast", 60 },  { "low", 40 }, { "high", 120 } } },
            { "cat.kickBass", "preset.punchy808",  { { "contrast", 70 },  { "gain", 1 }, { "low", 30 }, { "high", 110 } } },
            { "cat.kickBass", "preset.subControl", { { "mode", 1 }, { "contrast", -40 }, { "low", 20 }, { "high", 80 } } },
            { "cat.kickBass", "preset.evenBass",   { { "mode", 1 }, { "contrast", -50 }, { "low", 50 }, { "high", 250 } } },

            { "cat.bus", "preset.busClarity",      { { "contrast", 30 },  { "gain", -0.5f }, { "low", 60 }, { "high", 300 } } },
            { "cat.bus", "preset.warmBus",         { { "mode", 1 }, { "contrast", -25 }, { "gain", 1 }, { "low", 40 }, { "high", 220 } } },

            { "Kreativ", "preset.extremePunch",    { { "contrast", 100 }, { "low", 20 }, { "high", 250 } } },
            { "Kreativ", "preset.flattened",       { { "mode", 1 }, { "contrast", -100 }, { "low", 20 }, { "high", 250 } } },
        };
    }

    std::unique_ptr<Component> createDisplay() override
    {
        LowEndDisplay::Range r;
        r.low = [this] { return param ("low"); };
        r.high = [this] { return param ("high"); };
        r.set = [this] (float lo, float hi)
        {
            for (auto [id, v] : { std::pair<const char*, float> { "low", lo }, { "high", hi } })
                if (auto* p = params.getParameter (id))
                    p->setValueNotifyingHost (p->convertTo0to1 (v));
        };
        r.gesture = [this] (bool start)
        {
            for (auto* id : { "low", "high" })
                if (auto* p = params.getParameter (id))
                    start ? p->beginChangeGesture() : p->endChangeGesture();
        };

        auto d = std::make_unique<LowEndDisplay> (dsp, std::move (r));
        pb::setTooltipKey (*d, "tip.display");

        // Editor-Bild ohne Host: echter DSP-Lauf mit einem Testsignal (Kick + Bass + etwas Mitten)
        if (SystemStats::getEnvironmentVariable ("PB_DEMO", {}).isNotEmpty())
        {
            demo = std::make_unique<LowEndDsp>();
            constexpr double sr = 48000.0;
            demo->prepare (sr, 1024, 2);
            AudioBuffer<float> b (2, 1024);
            Random rng (3);
            float pink = 0.0f;
            int pos = 0;
            for (int block = 0; block < 140; ++block)
            {
                for (int i = 0; i < b.getNumSamples(); ++i, ++pos)
                {
                    const double t = pos / sr, beat = std::fmod (t, 0.5);
                    double x = 0.7 * std::exp (-beat / 0.12) * std::sin (MathConstants<double>::twoPi * (48.0 + 60.0 * std::exp (-beat / 0.02)) * beat);
                    x += 0.25 * std::sin (MathConstants<double>::twoPi * 73.4 * t) * (0.6 + 0.4 * std::sin (t * 3.0));
                    pink = 0.97f * pink + 0.03f * (rng.nextFloat() * 2.0f - 1.0f);
                    x += 0.25 * pink + 0.01 * (rng.nextFloat() * 2.0f - 1.0f);
                    b.setSample (0, i, (float) x);
                    b.setSample (1, i, (float) x);
                }
                demo->process (b, settings());
            }
            d->showStatic (*demo);
        }
        return d;
    }

    void prepareDsp (double newSampleRate, int maxBlockSize, int numChannels) override
    {
        dsp.prepare (newSampleRate, maxBlockSize, numChannels);
    }

    void resetDsp() override { dsp.reset(); }

    void processDsp (AudioBuffer<float>& buffer) override { dsp.process (buffer, settings()); }

private:
    LowEndDsp::Settings settings() const
    {
        LowEndDsp::Settings s;
        s.mode = param ("mode") > 0.5f ? LowEndDsp::Mode::smooth : LowEndDsp::Mode::punchy;
        s.contrast = param ("contrast") / 100.0f;
        s.gainDb = param ("gain");
        s.lowHz = param ("low");
        s.highHz = param ("high");
        s.solo = param ("solo") > 0.5f;
        return s;
    }

    LowEndDsp dsp;
    std::unique_ptr<LowEndDsp> demo;   // nur für das Editor-Bild (PB_DEMO)
};

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new LowEndProcessor(); }
