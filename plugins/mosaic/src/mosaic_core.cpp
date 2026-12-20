#include "mosaic_core.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
namespace downspout::mosaic {
namespace {

// Snap a frame index to the nearest zero-crossing within a search window.
// For forward playback, rising crossings (negative→positive) are preferred.
// For reverse playback, pass wantRising=false to prefer falling crossings.
// Falls back to any crossing direction if preferred type not found.
// Returns the original frame if no crossing is found in the window.
std::uint32_t snapToZeroCrossing(const float* data, std::uint32_t channels,
                                  std::uint32_t frames, std::uint32_t target,
                                  std::uint32_t window, bool wantRising) noexcept {
    if (frames < 2 || channels == 0 || data == nullptr) return target;
    const std::uint32_t lo = target > window ? target - window : 0u;
    const std::uint32_t hi = frames >= 1 ? std::min(target + window, frames - 1u) : 0u;

    std::uint32_t best = target;
    std::uint32_t bestDist = window + 1u;

    auto check = [&](std::uint32_t f, bool rising) {
        if ((rising == wantRising) || bestDist > window) {
            const std::uint32_t dist = f > target ? f - target : target - f;
            if (dist < bestDist || (dist == bestDist && rising == wantRising)) {
                bestDist = dist;
                best = f;
            }
        }
    };

    for (std::uint32_t f = lo; f < hi; ++f) {
        const float v0 = data[f * channels];
        const float v1 = data[(f + 1u) * channels];
        if (v0 <= 0.0f && v1 > 0.0f) check(f, true);
        else if (v0 >= 0.0f && v1 < 0.0f) check(f, false);
    }
    return best;
}

float pv(const std::array<float,kParameterCount>&p,Param id){return downspout::generative::clampParam(p[id],kParameterSpecs[id]);}int iv(const std::array<float,kParameterCount>&p,Param id){return static_cast<int>(std::lround(pv(p,id)));}
std::uint32_t u32(const unsigned char*p){return p[0]|p[1]<<8|p[2]<<16|p[3]<<24;}std::uint16_t u16(const unsigned char*p){return static_cast<std::uint16_t>(p[0]|p[1]<<8);}
void trigger(State&s,const std::array<float,kParameterCount>&p,const Pool*pool,int note,int velocity,double sr,int channel=0){if(!pool)return;std::array<int,kPoolSize>loaded{};int count=0;for(int i=0;i<kPoolSize;++i)if(!pool->samples[i].data.empty())loaded[count++]=i;if(count==0)return;const std::uint64_t serial=s.triggerSerial++;const int slot=loaded[downspout::generative::randomInt(iv(p,kSeed),serial,0,count-1)];const Sample&sample=pool->samples[slot];Voice*voice=nullptr;for(auto&v:s.voices)if(!v.active){voice=&v;break;}if(!voice)voice=&s.voices[serial%s.voices.size()];const std::uint32_t frames=static_cast<std::uint32_t>(sample.data.size()/std::max(1u,sample.channels));const std::uint32_t slice=std::max(1u,static_cast<std::uint32_t>(frames*pv(p,kSliceSize)));const std::uint32_t start=frames>slice?static_cast<std::uint32_t>(downspout::generative::randomUnit(iv(p,kSeed),serial+33)*(frames-slice)):0;const int range=iv(p,kPitchRange);const int transpose=range>0?downspout::generative::randomInt(iv(p,kSeed),serial+49,-range,range):note-60;voice->sample=&sample;voice->reverse=downspout::generative::randomUnit(iv(p,kSeed),serial+77)<pv(p,kReverseChance);
const std::uint32_t zcWindow=static_cast<std::uint32_t>(sample.sampleRate*0.003);
const std::uint32_t snappedStart=snapToZeroCrossing(sample.data.data(),sample.channels,frames,start,zcWindow,!voice->reverse);
voice->start=snappedStart;voice->end=std::min(frames,snappedStart+slice);voice->position=voice->reverse?voice->end-1:snappedStart;voice->increment=std::pow(2.0,transpose/12.0)*sample.sampleRate/std::max(1.0,sr);voice->envelope=0;voice->pan=(downspout::generative::randomUnit(iv(p,kSeed),serial+91)*2-1)*pv(p,kStereoSpread);voice->active=true;voice->releasing=false;voice->velocity=0.25f+0.75f*std::clamp(static_cast<float>(velocity)/127.0f,0.0f,1.0f);voice->channel=static_cast<std::uint8_t>(channel&15);}
}
// WAV reader: RIFF/WAVE with PCM 8 (unsigned), 16, 24 or 32 bit, or IEEE float 32 or 64 bit, including the
// WAVE_FORMAT_EXTENSIBLE header that DAWs and converters write for 24-bit, float and multichannel files. Files
// with more than two channels keep the first two (front left and right). A chunk size past the end of the file
// (a streamed or truncated recording) reads what is there instead of allocating the claimed size.
LoadResult loadWav(const std::string& path)
{
    LoadResult out;
    const auto fail = [&out](const LoadStatus status, const char* message) {
        out.status = status;
        out.error = message;
        return out;
    };
    std::ifstream f(path, std::ios::binary);
    if (!f)
        return fail(LoadStatus::openFailed, "open failed");
    f.seekg(0, std::ios::end);
    const auto fileSize = static_cast<std::uint64_t>(std::max<std::streamoff>(0, f.tellg()));
    f.seekg(0, std::ios::beg);
    std::array<unsigned char, 12> h {};
    f.read(reinterpret_cast<char*>(h.data()), h.size());
    if (f.gcount() != 12 || std::memcmp(h.data(), "RIFF", 4) != 0 || std::memcmp(h.data() + 8, "WAVE", 4) != 0)
        return fail(LoadStatus::notWav, "not RIFF/WAVE");

    std::uint16_t format = 0, channels = 0, bits = 0;
    std::uint32_t rate = 0;
    bool haveFormat = false;
    std::vector<unsigned char> bytes;
    while (f) {
        std::array<unsigned char, 8> chunk {};
        f.read(reinterpret_cast<char*>(chunk.data()), 8);
        if (f.gcount() != 8)
            break;
        const auto here = static_cast<std::uint64_t>(f.tellg());
        const std::uint64_t claimed = u32(chunk.data() + 4);
        const std::uint64_t size = std::min(claimed, fileSize > here ? fileSize - here : 0);
        const bool isFormat = std::memcmp(chunk.data(), "fmt ", 4) == 0;
        const bool isData = std::memcmp(chunk.data(), "data", 4) == 0;
        if (isFormat || isData) {
            std::vector<unsigned char> data(static_cast<std::size_t>(size));
            f.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(size));
            data.resize(static_cast<std::size_t>(std::max<std::streamsize>(0, f.gcount())));
            if (isFormat && data.size() >= 16) {
                format = u16(data.data());
                channels = u16(data.data() + 2);
                rate = u32(data.data() + 4);
                bits = u16(data.data() + 14);
                if (format == 0xfffe && data.size() >= 26)
                    format = u16(data.data() + 24);   // the sub-format GUID starts with the plain format tag
                haveFormat = true;
            } else if (isData) {
                bytes = std::move(data);
            }
        } else {
            f.seekg(static_cast<std::streamoff>(size), std::ios::cur);
        }
        if (claimed & 1u)
            f.get();
    }

    const bool pcm = format == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32);
    const bool ieee = format == 3 && (bits == 32 || bits == 64);
    if (!haveFormat || !(pcm || ieee) || channels < 1 || rate < 8000 || rate > 384000)
        return fail(LoadStatus::unsupported, "unsupported WAV");
    const std::uint32_t bytesPerSample = bits / 8u;
    const std::uint64_t frames = bytes.size() / (static_cast<std::uint64_t>(bytesPerSample) * channels);
    if (frames == 0)
        return fail(LoadStatus::unsupported, "no audio data");
    if (frames > static_cast<std::uint64_t>(rate) * 60u)
        return fail(LoadStatus::tooLong, "sample exceeds 60 seconds");

    const std::uint32_t kept = std::min<std::uint32_t>(channels, 2u);
    out.sample.channels = kept;
    out.sample.sampleRate = rate;
    out.sample.data.resize(static_cast<std::size_t>(frames) * kept);
    for (std::uint64_t frame = 0; frame < frames; ++frame) {
        for (std::uint32_t c = 0; c < kept; ++c) {
            const unsigned char* q = bytes.data() + (frame * channels + c) * bytesPerSample;
            float v = 0.0f;
            if (format == 1) {
                switch (bits) {
                case 8: v = (static_cast<float>(q[0]) - 128.0f) / 128.0f; break;
                case 16: v = static_cast<float>(static_cast<std::int16_t>(u16(q))) / 32768.0f; break;
                case 24: {
                    const std::int32_t raw = static_cast<std::int32_t>(static_cast<std::uint32_t>(q[0]) << 8 |
                                                                       static_cast<std::uint32_t>(q[1]) << 16 |
                                                                       static_cast<std::uint32_t>(q[2]) << 24) >> 8;
                    v = static_cast<float>(raw) / 8388608.0f;
                    break;
                }
                default: v = static_cast<float>(static_cast<double>(static_cast<std::int32_t>(u32(q))) / 2147483648.0); break;
                }
            } else if (bits == 32) {
                std::memcpy(&v, q, 4);
            } else {
                double d = 0.0;
                std::memcpy(&d, q, 8);
                v = static_cast<float>(d);
            }
            out.sample.data[static_cast<std::size_t>(frame * kept + c)] = std::isfinite(v) ? std::clamp(v, -1.0f, 1.0f) : 0.0f;
        }
    }
    out.status = LoadStatus::loaded;
    return out;
}
void reset(State&s)noexcept{s={};}
void process(State&s,const std::array<float,kParameterCount>&p,const Transport&t,std::uint32_t n,double sr,const Pool*pool,const MidiEvent*events,std::uint32_t count,float*l,float*r)noexcept{
 if(l)std::fill_n(l,n,0);
 if(r)std::fill_n(r,n,0);
 s.statusLoaded=0;if(pool)for(const auto&sample:pool->samples)if(!sample.data.empty())++s.statusLoaded;
 s.statusMissing=s.statusLoaded==0;
 const int mode=iv(p,kMode);if((mode==1||mode==2)&&t.valid&&t.playing){const double start=downspout::generative::absoluteQuarter(t);const std::int64_t step=static_cast<std::int64_t>(std::floor((start+1e-8)/0.25));if(step!=s.lastAutoStep){s.lastAutoStep=step;if(downspout::generative::randomUnit(iv(p,kSeed),step)<pv(p,kDensity))trigger(s,p,pool,60,96,sr);}}
 for(std::uint32_t e=0;e<count;++e){if(events[e].size<3)continue;const int status=events[e].data[0]&0xf0,channel=events[e].data[0]&0x0f;
  if(status==0xe0)s.bend[static_cast<std::size_t>(channel)]=std::clamp((static_cast<float>((events[e].data[1]&0x7f)|((events[e].data[2]&0x7f)<<7))-8192.0f)/8192.0f,-1.0f,1.0f); // per-channel pitch bend, applied to the voices below
  else if((mode==0||mode==2)&&status==0x90&&events[e].data[2]>0)trigger(s,p,pool,events[e].data[1],events[e].data[2],sr,channel);}
 s.statusVoices=0;for(auto&v:s.voices){if(!v.active||!v.sample)continue;++s.statusVoices;const auto&sample=*v.sample;const std::uint32_t frames=sample.data.size()/sample.channels;const double increment=v.increment*std::pow(2.0,static_cast<double>(s.bend[v.channel&15])*pv(p,kBendRange)/12.0);for(std::uint32_t i=0;i<n&&v.active;++i){const auto index=static_cast<std::uint32_t>(std::clamp(v.position,0.0,static_cast<double>(frames-1)));const float a=sample.data[index*sample.channels],b=sample.channels>1?sample.data[index*sample.channels+1]:a;const float attackStep=1.0f/std::max(1.0,pv(p,kAttack)*sr),releaseStep=1.0f/std::max(1.0,pv(p,kRelease)*sr);if(!v.releasing)v.envelope=std::min(1.0f,v.envelope+attackStep);else v.envelope=std::max(0.0f,v.envelope-releaseStep);const float gl=std::sqrt(0.5f*(1-v.pan)),gr=std::sqrt(0.5f*(1+v.pan));if(l)l[i]+=a*v.envelope*v.velocity*gl*0.45f;if(r)r[i]+=b*v.envelope*v.velocity*gr*0.45f;v.position+=v.reverse?-increment:increment;if(v.position<v.start||v.position>=v.end)v.releasing=true;if(v.envelope<=0&&v.releasing)v.active=false;}}
 for(std::uint32_t i=0;i<n;++i){if(l)l[i]=std::tanh(l[i]);if(r)r[i]=std::tanh(r[i]);}
}
} // namespace downspout::mosaic
