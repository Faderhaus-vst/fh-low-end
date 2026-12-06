// FH Low End: Wörterbuch Englisch/Deutsch (Schlüssel, Englisch, Deutsch). Anleitung: FH Kit\I18N.md.
#include "PbI18n.h"

const pb::i18n::Table& pb::i18n::pluginStrings()
{
    static const Table table {
        // Parameter (Host und Editor)
        { "param.mode",          "Mode",       "Mode" },
        { "param.contrast",      "Contrast",   "Contrast" },
        { "param.gain",          "Gain",       "Gain" },
        { "param.low",           "Low Edge",   "Untergrenze" },
        { "param.high",          "High Edge",  "Obergrenze" },
        { "param.solo",          "Solo Band",  "Band solo" },
        { "choice.mode.punchy",  "Punchy",     "Punchy" },
        { "choice.mode.smooth",  "Smooth",     "Smooth" },

        // Anzeige
        { "label.range", "Focus {0} – {1} Hz", "Fokus {0} – {1} Hz" },
        { "tip.display", "Spectrum of the output. The highlighted focus band is processed: drag its edges or move the whole band. "
                         "Right: current contrast gain (+/- 12 dB).",
                         "Spektrum des Ausgangs. Das hinterlegte Fokus-Band wird bearbeitet: Kanten ziehen oder das ganze Band verschieben. "
                         "Rechts: aktuelle Contrast-Verstärkung (+/- 12 dB)." },

        // Preset-Kategorien
        { "cat.master",   "Master",      "Master" },
        { "cat.kickBass", "Kick & Bass", "Kick & Bass" },
        { "cat.bus",      "Mix Bus",     "Mixbus" },

        // Werks-Presets
        { "preset.tighterLows",  "Tighter Lows",     "Straffer Bass" },
        { "preset.masterPunch",  "Master Punch",     "Master mit Punch" },
        { "preset.smoothLows",   "Smooth Lows",      "Weicher Bass" },
        { "preset.calmBoom",     "Calm the Boom",    "Dröhnen beruhigen" },
        { "preset.kickSnap",     "Kick Snap",        "Kick knackig" },
        { "preset.punchy808",    "Punchy 808",       "808 mit Punch" },
        { "preset.subControl",   "Sub Control",      "Sub im Griff" },
        { "preset.evenBass",     "Even Bass",        "Bass gleichmäßig" },
        { "preset.busClarity",   "Bus Clarity",      "Bus klarer" },
        { "preset.warmBus",      "Warm Bus",         "Bus warm" },
        { "preset.extremePunch", "Extreme Punch",    "Extremer Punch" },
        { "preset.flattened",    "Flattened",        "Plattgebügelt" },
    };
    return table;
}
