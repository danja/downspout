#include "DistrhoPlugin.hpp"
#include "paddy.hpp"
#include <atomic>

START_NAMESPACE_DISTRHO

class PaddyPlugin final : public Plugin {
public:
    PaddyPlugin() : Plugin(paddy::Count, 0, 0)
    {
        for (unsigned i = 0; i < paddy::Count; ++i)
            values[i].store(paddy::specs[i].initial);
        engine.prepare(getSampleRate());
    }

protected:
    const char* getLabel() const override { return "Paddy"; }
    const char* getDescription() const override { return "Reverse and forward modal bell instrument"; }
    const char* getMaker() const override { return "danja"; }
    const char* getLicense() const override { return "MIT"; }
    uint32_t getVersion() const override { return d_version(0, 1, 0); }
    int64_t getUniqueId() const override { return d_cconst('P', 'd', 'd', 'y'); }

    void initParameter(uint32_t index, Parameter& parameter) override
    {
        const auto& s = paddy::specs[index];
        parameter.name = s.name;
        parameter.symbol = s.symbol;
        parameter.unit = s.unit;
        parameter.hints = index >= paddy::Voices ? kParameterIsOutput : kParameterIsAutomatable;
        if (s.integer)
            parameter.hints |= kParameterIsInteger;
        if (s.logarithmic)
            parameter.hints |= kParameterIsLogarithmic;
        parameter.ranges.min = s.minimum;
        parameter.ranges.max = s.maximum;
        parameter.ranges.def = s.initial;
    }

    float getParameterValue(uint32_t i) const override { return values[i].load(); }

    void setParameterValue(uint32_t i, float v) override
    {
        if (i < paddy::Voices)
            values[i].store(paddy::sanitize(i, v));
    }

    void sampleRateChanged(double sr) override { engine.prepare(sr); }
    void activate() override
    {
        sync(false);
        engine.reset();
    }

    void run(const float**, float** outputs, uint32_t frames,
             const MidiEvent* events, uint32_t count) override
    {
        sync(true);
        uint32_t cursor = 0;
        auto renderTo = [&](uint32_t end) {
            if (end > cursor) {
                engine.render(outputs[0] + cursor, outputs[1] + cursor, end - cursor);
                cursor = end;
            }
        };
        for (uint32_t i = 0; i < count; ++i) {
            const auto& event = events[i];
            if (event.size != 3 || event.frame >= frames)
                continue;
            renderTo(event.frame);
            engine.midi(event.data[0], event.data[1] & 127, event.data[2] & 127);
        }
        renderTo(frames);
        for (unsigned i = paddy::Voices; i < paddy::Count; ++i)
            values[i].store(engine.get(i));
    }

private:
    void sync(bool playing)
    {
        for (unsigned i = 0; i <= paddy::Audition; ++i) {
            const float v = values[i].load();
            if (v == engine.get(i))
                continue;
            engine.set(i, v);
            if (i == paddy::Audition && playing)
                engine.audition();
        }
    }

    paddy::Engine engine;
    std::array<std::atomic<float>, paddy::Count> values{};
};

Plugin* createPlugin() { return new PaddyPlugin; }

END_NAMESPACE_DISTRHO
