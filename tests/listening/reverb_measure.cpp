/* Measures the reverb's RT60 and full-wet loudness at 48 kHz, one line per setting:
 *   reverb_measure ROOM_MS RT20 [ROOM_MS RT20 ...]
 * RT60 is in seconds. The other columns are full-wet output minus dry input in LU,
 * for pink noise (L = R), pink noise (L != R) and white noise (L != R).
 *
 *   reverb_measure --c80 ROOM_MS RT20 [ROOM_MS RT20 ...]
 * prints the clarity C80 (ISO 3382-1) in dB of the dry/wet blend the core uses,
 * dry*(1-MIX) + wet*MIX, for MIX = 0.10 to 0.60, then of the reverb alone (wet_only).
 * The value is broadband (no band filtering). The reverb is modulated, so the impulse
 * response only describes the state right after a reset.
 *
 * Build from the repository root (same floating-point flags as CMakeLists.txt):
 *   cmake -S . -B "$build" -DBUILD_TESTING=OFF -DCMAKE_BUILD_TYPE=Release
 *   cmake --build "$build"
 *   c++ -std=c++17 -O3 -DNDEBUG -fno-fast-math -ffp-contract=off -fwrapv -I include \
 *       -isystem "$build/sm-deps/basics/include" -isystem "$build/sm-deps/dsp/include" \
 *       tests/listening/reverb_measure.cpp "$build/libshared_mixer.a" -o "$build/reverb_measure"
 */
#include "shared_mixer.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include <signalsmith-basics/reverb.h>

namespace {
constexpr size_t kRate = 48000;

// Rejects anything the backend would otherwise accept silently.
bool parse(const char *text, double low, double high, double &out) {
    char *end = nullptr;
    out = std::strtod(text, &end);
    return end != text && !*end && out >= low && out <= high;
}

int fail(const char *message) {
    std::fprintf(stderr, "reverb_measure: %s\n", message);
    return 1;
}

// splitmix64, so the test signals are the same on every run.
struct Noise {
    uint64_t state;
    double next() { // uniform in [-1, 1)
        uint64_t z = state += 0x9E3779B97F4A7C15u;
        z = (z ^ (z >> 30))*0xBF58476D1CE4E5B9u;
        z = (z ^ (z >> 27))*0x94D049BB133111EBu;
        z ^= z >> 31;
        return static_cast<double>(z >> 11)*0x1p-52 - 1;
    }
};

// Signals are interleaved stereo with a sample peak of at most 0.5.
std::vector<float> white(size_t frames, uint64_t seed) { // L != R
    Noise noise{seed};
    std::vector<float> lr(2*frames);
    for (float &v : lr) v = static_cast<float>(0.5*noise.next());
    return lr;
}

// Paul Kellet's refined pink noise filter.
std::vector<float> pink(size_t frames, uint64_t seed, bool mono) {
    Noise noise{seed};
    std::vector<double> x(2*frames);
    double b[2][7] = {};
    double peak = 0;
    for (size_t i = 0; i < frames; ++i) {
        for (int c = 0; c < (mono ? 1 : 2); ++c) {
            const double w = noise.next();
            double *s = b[c];
            s[0] = 0.99886*s[0] + w*0.0555179;
            s[1] = 0.99332*s[1] + w*0.0750759;
            s[2] = 0.96900*s[2] + w*0.1538520;
            s[3] = 0.86650*s[3] + w*0.3104856;
            s[4] = 0.55000*s[4] + w*0.5329522;
            s[5] = -0.7616*s[5] - w*0.0168980;
            x[2*i + c] = s[0] + s[1] + s[2] + s[3] + s[4] + s[5] + s[6] + w*0.5362;
            s[6] = w*0.115926;
            peak = std::max(peak, std::abs(x[2*i + c]));
        }
        if (mono) x[2*i + 1] = x[2*i];
    }
    std::vector<float> lr(2*frames);
    for (size_t i = 0; i < x.size(); ++i) lr[i] = static_cast<float>(x[i]*(0.5/peak));
    return lr;
}

// Full-wet reverb with upstream defaults for everything else.
bool render(double roomMs, double rt20, const std::vector<float> &dry, std::vector<float> &wet) {
    signalsmith::basics::ReverbDouble room;
    room.dry = 0;
    room.wet = 1;
    room.roomMs = roomMs;
    room.rt20 = rt20;
    if (!room.configure(kRate, 1)) return false;
    room.reset();
    wet.resize(dry.size());
    for (size_t i = 0; i < dry.size()/2; ++i) {
        double echoes[] = {dry[2*i], dry[2*i + 1]};
        double *channels[] = {&echoes[0], &echoes[1]};
        room.process(channels, 1); // one frame per call, like the core
        for (int c = 0; c < 2; ++c) wet[2*i + c] = static_cast<float>(echoes[c]);
    }
    return true;
}

// Schroeder backward integration of both channels from frame `start`:
// twice the time taken to fall from -5 to -35 dB.
double rt60(const std::vector<float> &lr, size_t start) {
    std::vector<double> energy(lr.size()/2 - start + 1);
    for (size_t i = energy.size() - 1; i-- > 0;) {
        const double l = lr[2*(start + i)], r = lr[2*(start + i) + 1];
        energy[i] = energy[i + 1] + l*l + r*r;
    }
    const auto reach = [&](double db) {
        const double level = energy[0]*std::pow(10, db/10);
        size_t i = 0;
        while (energy[i] > level) ++i;
        return static_cast<double>(i)/kRate;
    };
    return 2*(reach(-35) - reach(-5));
}

// Energy before 80 ms over energy from 80 ms on, in dB, of (1-mix)*pulse + mix*wet.
// wet[c] is the interleaved stereo response to a unit pulse at frame 0 of channel c.
// Both responses and both output channels are summed.
double c80(const std::vector<float> (&wet)[2], double mix) {
    const size_t split = 2*(kRate*80/1000); // interleaved index of 80 ms
    double early = 0, late = 0;
    for (size_t c = 0; c < 2; ++c)
        for (size_t i = 0; i < wet[c].size(); ++i) {
            double h = mix*wet[c][i];
            if (i == c) h += 1 - mix; // the dry pulse
            (i < split ? early : late) += h*h;
        }
    return 10*std::log10(early/late);
}

bool clarity(double roomMs, double rt20) {
    std::vector<float> wet[2];
    for (size_t c = 0; c < 2; ++c) {
        std::vector<float> pulse(2*static_cast<size_t>(std::max(12.0, 9*rt20)*kRate));
        pulse[c] = 1;
        if (!render(roomMs, rt20, pulse, wet[c])) return false;
    }
    std::printf("roomMs=%g rt20=%g", roomMs, rt20);
    for (int percent = 10; percent <= 60; percent += 5)
        std::printf(" %.2f=%.1f", percent/100.0, c80(wet, percent/100.0));
    std::printf(" wet_only=%.1f\n", c80(wet, 1));
    return true;
}

// Integrated loudness, skipping the first 5 s while the reverb builds up.
bool loudness(const std::vector<float> &lr, float &lufs) {
    const size_t skip = 5*kRate;
    sm_meter *meter = nullptr;
    if (sm_meter_create(kRate, &meter) != SM_OK) return false;
    float peak;
    const bool ok =
        sm_meter_add(meter, lr.data() + 2*skip, static_cast<uint32_t>(lr.size()/2 - skip)) == SM_OK
        && sm_meter_read(meter, &lufs, &peak) == SM_OK && std::isfinite(lufs);
    sm_meter_destroy(meter);
    return ok;
}

bool difference(const std::vector<float> &dry, const std::vector<float> &wet, double &lu) {
    float in, out;
    if (!loudness(dry, in) || !loudness(wet, out)) return false;
    lu = static_cast<double>(out) - in;
    return true;
}
} // namespace

int main(int argc, char **argv) {
    const char *usage =
        "usage: reverb_measure [--c80] ROOM_MS(10..200) RT20(0.01..30) [ROOM_MS RT20 ...]";
    const bool clarityOnly = argc > 1 && !std::strcmp(argv[1], "--c80");
    if (clarityOnly) --argc, ++argv;
    if (argc < 3 || argc % 2 == 0) return fail(usage);
    std::vector<double> args(argc - 1);
    for (int i = 0; i < argc - 1; i += 2)
        if (!parse(argv[i + 1], 10, 200, args[i]) || !parse(argv[i + 2], 0.01, 30, args[i + 1]))
            return fail(usage);

    if (clarityOnly) {
        for (size_t i = 0; i < args.size(); i += 2)
            if (!clarity(args[i], args[i + 1])) return fail("cannot configure reverb");
        if (std::fflush(stdout)) return fail("cannot write output");
        return 0;
    }

    const std::vector<float> signals[] = {
        pink(20*kRate, 1, true), pink(20*kRate, 2, false), white(20*kRate, 3)};
    const std::vector<float> burst = white(2*kRate, 4);
    std::vector<float> wet;
    for (size_t i = 0; i < args.size(); i += 2) {
        const double roomMs = args[i], rt20 = args[i + 1];
        // At least 12 s of silence; longer for long decays, so the tail is not cut off.
        std::vector<float> decay = burst;
        decay.resize(burst.size() + 2*static_cast<size_t>(std::max(12.0, 9*rt20)*kRate));
        if (!render(roomMs, rt20, decay, wet)) return fail("cannot configure reverb");
        const double seconds = rt60(wet, burst.size()/2 + kRate/50); // 20 ms after the noise

        double lu[3];
        for (int s = 0; s < 3; ++s) {
            if (!render(roomMs, rt20, signals[s], wet)) return fail("cannot configure reverb");
            if (!difference(signals[s], wet, lu[s])) return fail("cannot measure loudness");
        }
        std::printf("roomMs=%g rt20=%g RT60=%.3f pink_mono=%.3f pink_stereo=%.3f white_stereo=%.3f\n",
                    roomMs, rt20, seconds, lu[0], lu[1], lu[2]);
    }
    if (std::fflush(stdout)) return fail("cannot write output");
    return 0;
}
