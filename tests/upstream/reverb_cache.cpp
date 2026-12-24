// Built twice, against reverb.h with and without patches/basics-cache.patch.
// Writes every output sample to argv[1]; CTest requires both files to be identical.
#include <signalsmith-basics/reverb.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>

namespace {

constexpr int maxBlock = 333;

template<class Reverb, class Sample>
struct Run {
    using Param = typename Reverb::ParamRange Reverb::*;

    Reverb reverb;
    std::FILE *file;
    int block, rate = 0;
    std::uint32_t seed = 0x9E3779B9u;
    bool audible = false, ok = true;

    Run(std::FILE *file, int block) : file(file), block(block) {
        reverb.dry = 0;
        reverb.wet = 1;
    }

    void configure(int hz) {
        rate = hz;
        ok = reverb.configure(hz, maxBlock) && ok;
    }

    void process(int ms) {
        Sample data[2][maxBlock];
        Sample *channels[2] = {data[0], data[1]};
        for (int left = rate*ms/1000; left > 0;) {
            const int length = std::min(left, block);
            for (int i = 0; i < length; ++i) {
                for (auto &channel : data) {
                    seed = seed*1664525u + 1013904223u;
                    channel[i] = Sample(int(seed >> 16) - 32768)/Sample(65536);
                }
            }
            reverb.process(channels, length);
            for (auto &channel : data) {
                for (int i = 0; i < length; ++i) {
                    ok = std::isfinite(channel[i]) && ok;
                    audible = audible || channel[i] != 0;
                }
                ok = std::fwrite(channel, sizeof(Sample), length, file) == std::size_t(length) && ok;
            }
            left -= length;
        }
    }

    bool scenario(int hz, int otherHz) {
        configure(hz);
        process(250);

        // One parameter at a time: change, outlast the 20 ms fade, restore.
        const struct { Param param; double value; } changes[] = {
            {&Reverb::roomMs, 55}, {&Reverb::rt20, 3},
            {&Reverb::lowCutHz, 250}, {&Reverb::highCutHz, 4000},
            {&Reverb::lowDampRate, 4}, {&Reverb::highDampRate, 6}
        };
        for (auto &change : changes) {
            const double original = reverb.*change.param;
            reverb.*change.param = change.value;
            process(50);
            reverb.*change.param = original;
            process(50);
        }

        // Retarget while a fade is still running.
        reverb.rt20 = 4;
        process(10);
        reverb.rt20 = 0.5;
        reverb.roomMs = 120;
        process(70);
        reverb.rt20 = 1;
        reverb.roomMs = 80;
        process(70);

        // reset() in steady state, then in the middle of a fade.
        reverb.reset();
        process(100);
        reverb.rt20 = 2.5;
        reverb.highCutHz = 6000;
        process(10);
        reverb.reset();
        process(100);

        // Same instance, same parameters, different sample rate.
        configure(otherHz);
        process(250);
        return ok && audible;
    }
};

template<class Reverb, class Sample>
bool runAll(std::FILE *file) {
    const int rates[] = {44100, 48000, 96000};
    for (int r = 0; r < 3; ++r) {
        for (int block : {1, 64, maxBlock}) {
            Run<Reverb, Sample> run(file, block);
            if (!run.scenario(rates[r], rates[(r + 1)%3])) return false;
        }
    }
    return true;
}

} // namespace

int main(int argc, char **argv) {
    if (argc != 2) return 1;
    std::FILE *file = std::fopen(argv[1], "wb");
    if (!file) return 2;
    bool ok = runAll<signalsmith::basics::ReverbDouble, double>(file);
    ok = ok && runAll<signalsmith::basics::ReverbFloat, float>(file);
    ok = !std::fclose(file) && ok;
    return ok ? 0 : 3;
}
