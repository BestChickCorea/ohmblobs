/* SPDX-License-Identifier: MPL-2.0 */
/* Ohmblobs in a DAW: the sound side. The firmware runs in plugin/core; this hands it the DAW's notes at their sample,
 * asks it for audio at the DAW's rate, and keeps the pet in the project ("pet": its saved objects, base64). */
#include "DistrhoPlugin.hpp"
#include "extra/String.hpp"
#include "extra/Base64.hpp"
#include "obcore.h"
#include <vector>

START_NAMESPACE_DISTRHO

class OhmblobsPlugin : public Plugin
{
public:
    OhmblobsPlugin() : Plugin(0, 0, 1), fOwns(ob_claim() != 0), fBuf(1u << 17) {}
    ~OhmblobsPlugin() override { if (fOwns) { ob_all_notes_off(); ob_release(); } }
    bool ownsPet() const noexcept { return fOwns; }

protected:
    const char* getLabel() const override { return "Ohmblobs"; }
    const char* getDescription() const override { return "A musical pet that lives in your music: play to it, and it sings back. The M-VAVE FM-1 firmware, running in your DAW."; }
    const char* getMaker() const override { return "BestChickCorea"; }
    const char* getHomePage() const override { return "https://bestchickcorea.github.io/ohmblobs/"; }
    const char* getLicense() const override { return "MPL-2.0"; }
    uint32_t getVersion() const override { return d_version(OB_V_MAJOR, OB_V_MINOR, OB_V_PATCH); }

    void initState(uint32_t, State& state) override
    {
        state.key = "pet";
        state.defaultValue = "";
        state.label = "The pet";
        state.hints = kStateIsOnlyForDSP;
    }
    String getState(const char* key) const override
    {
        if (!fOwns || std::strcmp(key, "pet") != 0) return String();
        const size_t n = ob_state_get(const_cast<uint8_t*>(fBuf.data()), fBuf.size());
        return n ? String::asBase64(fBuf.data(), n) : String();
    }
    void setState(const char* key, const char* value) override
    {
        if (!fOwns || std::strcmp(key, "pet") != 0 || value == nullptr || value[0] == '\0') return;
        const std::vector<uint8_t> raw = d_getChunkFromBase64String(value);
        if (!raw.empty()) ob_state_set(raw.data(), raw.size());
    }

    void activate() override { if (fOwns) ob_all_notes_off(); }
    void deactivate() override { if (fOwns) ob_all_notes_off(); }

    void run(const float**, float** outputs, uint32_t frames, const MidiEvent* midi, uint32_t midiCount) override
    {
        float* l = outputs[0];
        float* r = outputs[1];
        if (!fOwns) {                                   /* (another Ohmblobs has the pet: silence) */
            std::memset(l, 0, sizeof(float) * frames);
            std::memset(r, 0, sizeof(float) * frames);
            return;
        }
        uint32_t at = 0;
        for (uint32_t i = 0; i < midiCount; ++i) {      /* each note at its own sample: render up to it, then the note */
            const MidiEvent& e = midi[i];
            const uint32_t when = e.frame < frames ? e.frame : frames;
            if (when > at) { ob_render(l + at, r + at, when - at, getSampleRate()); at = when; }
            if (e.size < 3) continue;
            const uint8_t st = e.data[0] & 0xF0;
            if (st == 0x90) ob_midi_note(e.data[1], e.data[2]);
            else if (st == 0x80) ob_midi_note(e.data[1], 0);
            else if (st == 0xB0 && (e.data[1] == 120 || e.data[1] == 123)) ob_all_notes_off();
        }
        if (frames > at) ob_render(l + at, r + at, frames - at, getSampleRate());
    }

private:
    const bool fOwns;
    std::vector<uint8_t> fBuf;
    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OhmblobsPlugin)
};

Plugin* createPlugin() { return new OhmblobsPlugin(); }
bool ohmblobsOwnsPet(void* p) { return p && static_cast<OhmblobsPlugin*>(p)->ownsPet(); }

END_NAMESPACE_DISTRHO
