#include "drumkit_engine.hpp"

#include <algorithm>
#include <cmath>

namespace downspout::drumkit {

namespace {

[[nodiscard]] float clampParameter(const std::uint32_t index, const float value)
{
    const ParameterSpec& spec = kParameterSpecs[index];
    if (spec.boolean)
        return value >= 0.5f ? 1.0f : 0.0f;
    return std::clamp(value, spec.minimum, spec.maximum);
}

[[nodiscard]] std::size_t instrumentIndex(const InstrumentId instrument)
{
    return static_cast<std::size_t>(instrument);
}

} // namespace

Engine::Engine(const float sampleRate)
    : sampleRate_(sampleRate)
    , trigDecayLength_(static_cast<std::uint32_t>(sampleRate * 0.1f))
    , reverbL_(sampleRate)
    , reverbR_(sampleRate)
    , dcBlockerL_(0.999f)
    , dcBlockerR_(0.999f)
{
    for (std::uint32_t i = 0; i < kParameterCount; ++i)
        parameters_[i] = kParameterSpecs[i].defaultValue;

    rebuildVoices();
    for (std::uint32_t i = 0; i < kParameterCount; ++i)
        applyParameter(i, parameters_[i]);
}

void Engine::setSampleRate(const float sampleRate)
{
    sampleRate_ = sampleRate > 1.0f ? sampleRate : 48000.0f;
    trigDecayLength_ = static_cast<std::uint32_t>(sampleRate_ * 0.1f);
    rebuildVoices();
    for (std::uint32_t i = 0; i < kParameterCount; ++i)
        applyParameter(i, parameters_[i]);
}

float Engine::getParameter(const std::uint32_t index) const
{
    return index < kParameterCount ? parameters_[index] : 0.0f;
}

void Engine::setParameter(const std::uint32_t index, const float value)
{
    if (index >= kParameterCount)
        return;

    const float clamped = clampParameter(index, value);
    parameters_[index] = clamped;
    applyParameter(index, clamped);

    if (kParameterSpecs[index].boolean)
        updateSilenced();
}

void Engine::setInstrumentMuted(const InstrumentId instrument, const bool muted)
{
    if (instrumentIndex(instrument) < kInstrumentCount)
        setParameter(kInstrumentSpecs[instrumentIndex(instrument)].muteParam, muted ? 1.0f : 0.0f);
}

bool Engine::isInstrumentMuted(const InstrumentId instrument) const
{
    return instrumentIndex(instrument) < kInstrumentCount &&
           parameters_[kInstrumentSpecs[instrumentIndex(instrument)].muteParam] >= 0.5f;
}

void Engine::setInstrumentSoloed(const InstrumentId instrument, const bool soloed)
{
    if (instrumentIndex(instrument) < kInstrumentCount)
        setParameter(kInstrumentSpecs[instrumentIndex(instrument)].soloParam, soloed ? 1.0f : 0.0f);
}

bool Engine::isInstrumentSilenced(const InstrumentId instrument) const
{
    return instrumentIndex(instrument) < kInstrumentCount && silenced_[instrumentIndex(instrument)];
}

// An instrument that falls silent is reset, so it does not resume an old hit when it comes back.
void Engine::updateSilenced()
{
    const bool anySolo = std::any_of(kInstrumentSpecs.begin(), kInstrumentSpecs.end(),
                                     [this](const InstrumentSpec& spec) { return parameters_[spec.soloParam] >= 0.5f; });
    for (const InstrumentSpec& spec : kInstrumentSpecs)
    {
        bool& current = silenced_[instrumentIndex(spec.id)];
        const bool silenced = parameters_[spec.muteParam] >= 0.5f || (anySolo && parameters_[spec.soloParam] < 0.5f);
        if (silenced && !current)
            resetInstrument(spec.id);
        current = silenced;
    }
}

void Engine::handleMidi(const std::uint8_t* const data, const std::uint32_t size)
{
    if (data == nullptr || size < 2)
        return;

    const std::uint8_t command = data[0] & 0xf0u;
    if (command == 0x90u && size >= 3)
    {
        if (data[2] > 0)
            handleNoteOn(data[1], data[2]);
    }
    else if (command == 0xb0u && size >= 3)
    {
        if (data[1] == 120 || data[1] == 123)
            reset();
    }
}

void Engine::handleNoteOn(const std::uint8_t note, const std::uint8_t velocity)
{
    const float vel = static_cast<float>(velocity) / 127.0f;

    auto fireTrig = [&](const InstrumentId id) {
        const std::size_t idx = instrumentIndex(id);
        trigDecay_[idx] = trigDecayLength_;
        parameters_[kInstrumentSpecs[idx].trigParam] = 1.0f;
    };

    switch (note)
    {
    case 36:
        fireTrig(InstrumentId::Kick);
        if (!isInstrumentSilenced(InstrumentId::Kick))
            kick_->trigger(vel);
        break;
    case 39:
        fireTrig(InstrumentId::Clap);
        if (!isInstrumentSilenced(InstrumentId::Clap))
            clap_->trigger(vel);
        break;
    case 40:
        fireTrig(InstrumentId::Snare);
        if (!isInstrumentSilenced(InstrumentId::Snare))
            snare_->trigger(vel);
        break;
    case 41:
        fireTrig(InstrumentId::Crash);
        if (!isInstrumentSilenced(InstrumentId::Crash))
            crash_->trigger(vel);
        break;
    case 42:
        fireTrig(InstrumentId::ClosedHH);
        openHH_->kill();
        if (!isInstrumentSilenced(InstrumentId::ClosedHH))
            closedHH_->trigger(vel);
        break;
    case 45:
        fireTrig(InstrumentId::Tom1);
        if (!isInstrumentSilenced(InstrumentId::Tom1))
            loTom_->trigger(vel);
        break;
    case 46:
        fireTrig(InstrumentId::OpenHH);
        if (!isInstrumentSilenced(InstrumentId::OpenHH))
            openHH_->trigger(vel);
        break;
    case 50:
        fireTrig(InstrumentId::Tom2);
        if (!isInstrumentSilenced(InstrumentId::Tom2))
            hiTom_->trigger(vel);
        break;
    case 51:
        fireTrig(InstrumentId::Bash);
        if (!isInstrumentSilenced(InstrumentId::Bash))
            bash_->trigger(vel);
        break;
    case 52:
        fireTrig(InstrumentId::Cowbell);
        if (!isInstrumentSilenced(InstrumentId::Cowbell))
            cowbell_->trigger(vel);
        break;
    case 53:
        fireTrig(InstrumentId::Clave);
        if (!isInstrumentSilenced(InstrumentId::Clave))
            clave_->trigger(vel);
        break;
    default:
        break;
    }
}

StereoFrame Engine::processStereo()
{
    for (std::size_t i = 0; i < kInstrumentCount; ++i)
    {
        if (trigDecay_[i] > 0 && --trigDecay_[i] == 0)
            parameters_[kInstrumentSpecs[i].trigParam] = 0.0f;
    }

    StereoFrame frame;

    for (std::size_t i = 0; i < kInstrumentCount; ++i)
    {
        if (silenced_[i])
            continue;
        addPanned(processInstrument(static_cast<InstrumentId>(i)), parameters_[kInstrumentSpecs[i].panParam], frame.left, frame.right);
    }

    frame.left = bitcrusherL_.process(frame.left);
    frame.right = bitcrusherR_.process(frame.right);
    frame.left = distortionL_.process(frame.left);
    frame.right = distortionR_.process(frame.right);
    frame.left = reverbL_.process(frame.left);
    frame.right = reverbR_.process(frame.right);
    frame.left = dcBlockerL_.process(frame.left);
    frame.right = dcBlockerR_.process(frame.right);

    frame.left *= parameters_[kParamMasterGain];
    frame.right *= parameters_[kParamMasterGain];
    frame.left = std::clamp(frame.left, -1.0f, 1.0f);
    frame.right = std::clamp(frame.right, -1.0f, 1.0f);
    return frame;
}

void Engine::reset()
{
    for (std::size_t i = 0; i < kInstrumentCount; ++i)
    {
        resetInstrument(static_cast<InstrumentId>(i));
        trigDecay_[i] = 0;
        parameters_[kInstrumentSpecs[i].trigParam] = 0.0f;
    }

    reverbL_.reset();
    reverbR_.reset();
    dcBlockerL_.reset();
    dcBlockerR_.reset();
}

void Engine::addPanned(const float sample, const float pan, float& left, float& right)
{
    const float clamped = std::clamp(pan, -1.0f, 1.0f);
    const float angle = (clamped + 1.0f) * (kPi * 0.25f);
    left += sample * std::cos(angle);
    right += sample * std::sin(angle);
}

float Engine::processInstrument(const InstrumentId instrument)
{
    switch (instrument)
    {
    case InstrumentId::Kick: return kick_->process();
    case InstrumentId::Clap: return clap_->process();
    case InstrumentId::Snare: return snare_->process();
    case InstrumentId::Crash: return crash_->process();
    case InstrumentId::ClosedHH: return closedHH_->process();
    case InstrumentId::Tom1: return loTom_->process();
    case InstrumentId::OpenHH: return openHH_->process();
    case InstrumentId::Tom2: return hiTom_->process();
    case InstrumentId::Bash: return bash_->process();
    case InstrumentId::Cowbell: return cowbell_->process();
    case InstrumentId::Clave: return clave_->process();
    case InstrumentId::Count: break;
    }
    return 0.0f;
}

void Engine::resetInstrument(const InstrumentId instrument)
{
    switch (instrument)
    {
    case InstrumentId::Kick: kick_->reset(); break;
    case InstrumentId::Clap: clap_->reset(); break;
    case InstrumentId::Snare: snare_->reset(); break;
    case InstrumentId::Crash: crash_->reset(); break;
    case InstrumentId::ClosedHH: closedHH_->reset(); break;
    case InstrumentId::Tom1: loTom_->reset(); break;
    case InstrumentId::OpenHH: openHH_->reset(); break;
    case InstrumentId::Tom2: hiTom_->reset(); break;
    case InstrumentId::Bash: bash_->reset(); break;
    case InstrumentId::Cowbell: cowbell_->reset(); break;
    case InstrumentId::Clave: clave_->reset(); break;
    case InstrumentId::Count: break;
    }
}

void Engine::rebuildVoices()
{
    kick_ = std::make_unique<KickVoice>(sampleRate_);
    snare_ = std::make_unique<SnareVoice>(sampleRate_);
    clap_ = std::make_unique<ClapVoice>(sampleRate_);
    loTom_ = std::make_unique<TomVoice>(sampleRate_, 80.0f);
    hiTom_ = std::make_unique<TomVoice>(sampleRate_, 200.0f);
    closedHH_ = std::make_unique<HiHatVoice>(sampleRate_, true);
    openHH_ = std::make_unique<HiHatVoice>(sampleRate_, false);
    crash_ = std::make_unique<CrashVoice>(sampleRate_);
    bash_ = std::make_unique<BashVoice>(sampleRate_);
    cowbell_ = std::make_unique<CowbellVoice>(sampleRate_);
    clave_ = std::make_unique<ClaveVoice>(sampleRate_);

    bitcrusherL_ = Bitcrusher {};
    bitcrusherR_ = Bitcrusher {};
    distortionL_ = Distortion {};
    distortionR_ = Distortion {};
    reverbL_ = ReverbModule {sampleRate_};
    reverbR_ = ReverbModule {sampleRate_};
    reverbL_.setSize(0.58f);
    reverbR_.setSize(0.64f);
    dcBlockerL_ = DCBlocker {0.999f};
    dcBlockerR_ = DCBlocker {0.999f};
}

void Engine::applyParameter(const std::uint32_t index, const float value)
{
    switch (index)
    {
    case kParamKickPitch: kick_->setPitch(value); break;
    case kParamKickDecay: kick_->setDecay(value); break;
    case kParamKickDrive: kick_->setDrive(value); break;
    case kParamKickPunch: kick_->setPunch(value); break;
    case kParamKickLevel: kick_->setLevel(value); break;
    case kParamKickTransient: kick_->setTransient(value); break;
    case kParamKickFold: kick_->setFold(value); break;
    case kParamKickShell: kick_->setShell(value); break;
    case kParamKickTunnel: kick_->setTunnel(value); break;
    case kParamSnareTone: snare_->setTone(value); break;
    case kParamSnareSnap: snare_->setSnap(value); break;
    case kParamSnareLevel: snare_->setLevel(value); break;
    case kParamSnareMetal: snare_->setMetal(value); break;
    case kParamSnareDecay: snare_->setDecay(value); break;
    case kParamSnareRattle: snare_->setRattle(value); break;
    case kParamSnareRing: snare_->setRing(value); break;
    case kParamSnareTube: snare_->setTube(value); break;
    case kParamSnareFold: snare_->setFold(value); break;
    case kParamClapDensity: clap_->setDensity(value); break;
    case kParamClapTone: clap_->setTone(value); break;
    case kParamClapLevel: clap_->setLevel(value); break;
    case kParamClapMetal: clap_->setMetal(value); break;
    case kParamClapDecay: clap_->setDecay(value); break;
    case kParamClapScatter: clap_->setScatter(value); break;
    case kParamClapRoom: clap_->setRoom(value); break;
    case kParamClapRing: clap_->setRing(value); break;
    case kParamClapFold: clap_->setFold(value); break;
    case kParamTom1Pitch: loTom_->setPitch(value); break;
    case kParamTom1Decay: loTom_->setDecay(value); break;
    case kParamTom1Level: loTom_->setLevel(value); break;
    case kParamTom1Metal: loTom_->setMetal(value); break;
    case kParamTom1Sweep: loTom_->setSweep(value); break;
    case kParamTom1Head: loTom_->setHead(value); break;
    case kParamTom1Tube: loTom_->setTube(value); break;
    case kParamTom1Buzz: loTom_->setBuzz(value); break;
    case kParamTom1Fold: loTom_->setFold(value); break;
    case kParamTom2Pitch: hiTom_->setPitch(value); break;
    case kParamTom2Decay: hiTom_->setDecay(value); break;
    case kParamTom2Level: hiTom_->setLevel(value); break;
    case kParamTom2Metal: hiTom_->setMetal(value); break;
    case kParamTom2Sweep: hiTom_->setSweep(value); break;
    case kParamTom2Head: hiTom_->setHead(value); break;
    case kParamTom2Tube: hiTom_->setTube(value); break;
    case kParamTom2Buzz: hiTom_->setBuzz(value); break;
    case kParamTom2Fold: hiTom_->setFold(value); break;
    case kParamClosedHHBrightness: closedHH_->setBrightness(value); break;
    case kParamClosedHHDecay: closedHH_->setDecay(value); break;
    case kParamClosedHHLevel: closedHH_->setLevel(value); break;
    case kParamClosedHHMetal: closedHH_->setMetal(value); break;
    case kParamClosedHHPitch: closedHH_->setPitch(value); break;
    case kParamClosedHHSpread: closedHH_->setSpread(value); break;
    case kParamClosedHHBell: closedHH_->setBell(value); break;
    case kParamClosedHHFold: closedHH_->setFold(value); break;
    case kParamClosedHHGrit: closedHH_->setGrit(value); break;
    case kParamOpenHHBrightness: openHH_->setBrightness(value); break;
    case kParamOpenHHDecay: openHH_->setDecay(value); break;
    case kParamOpenHHLevel: openHH_->setLevel(value); break;
    case kParamOpenHHMetal: openHH_->setMetal(value); break;
    case kParamOpenHHPitch: openHH_->setPitch(value); break;
    case kParamOpenHHSpread: openHH_->setSpread(value); break;
    case kParamOpenHHBell: openHH_->setBell(value); break;
    case kParamOpenHHFold: openHH_->setFold(value); break;
    case kParamOpenHHGrit: openHH_->setGrit(value); break;
    case kParamCrashBrightness: crash_->setBrightness(value); break;
    case kParamCrashDecay: crash_->setDecay(value); break;
    case kParamCrashLevel: crash_->setLevel(value); break;
    case kParamCrashMetal: crash_->setMetal(value); break;
    case kParamCrashSwell: crash_->setSwell(value); break;
    case kParamCrashBell: crash_->setBell(value); break;
    case kParamCrashWobble: crash_->setWobble(value); break;
    case kParamCrashSizzle: crash_->setSizzle(value); break;
    case kParamCrashFold: crash_->setFold(value); break;
    case kParamCowbellTone: cowbell_->setTone(value); break;
    case kParamCowbellDecay: cowbell_->setDecay(value); break;
    case kParamCowbellLevel: cowbell_->setLevel(value); break;
    case kParamCowbellMetal: cowbell_->setMetal(value); break;
    case kParamCowbellDetune: cowbell_->setDetune(value); break;
    case kParamCowbellBell: cowbell_->setBell(value); break;
    case kParamCowbellRing: cowbell_->setRing(value); break;
    case kParamCowbellBend: cowbell_->setBend(value); break;
    case kParamCowbellFold: cowbell_->setFold(value); break;
    case kParamClaveTone: clave_->setTone(value); break;
    case kParamClaveDecay: clave_->setDecay(value); break;
    case kParamClaveLevel: clave_->setLevel(value); break;
    case kParamClaveMetal: clave_->setMetal(value); break;
    case kParamClaveWood: clave_->setWood(value); break;
    case kParamClaveRatchet: clave_->setRatchet(value); break;
    case kParamClaveBend: clave_->setBend(value); break;
    case kParamClaveTube: clave_->setTube(value); break;
    case kParamClaveGrit: clave_->setGrit(value); break;
    case kParamBashSize: bash_->setSize(value); break;
    case kParamBashSpread: bash_->setSpread(value); break;
    case kParamBashDecay: bash_->setDecay(value); break;
    case kParamBashDrive: bash_->setDrive(value); break;
    case kParamBashNoise: bash_->setNoise(value); break;
    case kParamBashEdge: bash_->setEdge(value); break;
    case kParamBashGong: bash_->setGong(value); break;
    case kParamBashScream: bash_->setScream(value); break;
    case kParamBashLevel: bash_->setLevel(value); break;
    case kParamBitCrush:
        bitcrusherL_.setAmount(value);
        bitcrusherR_.setAmount(value);
        break;
    case kParamMasterDrive:
        distortionL_.setDrive(1.0f + value * 4.0f);
        distortionR_.setDrive(1.0f + value * 4.0f);
        break;
    case kParamMasterReverb:
        reverbL_.setLevel(value * 0.6f);
        reverbR_.setLevel(value * 0.6f);
        break;
    case kParamMasterGain:
        break;
    default:
        break;
    }
}

} // namespace downspout::drumkit
