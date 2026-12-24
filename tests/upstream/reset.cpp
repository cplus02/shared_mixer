#include <signalsmith-basics/reverb.h>
#include <signalsmith-basics/limiter.h>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace {

// reset() must discard an unfinished parameter fade: compare with a fresh instance.
// 1: reset mid-fade; 2: retarget mid-fade, then reset; 3: change while idle, then reset.
bool resetMatchesFresh(double rate, int scenario) {
    signalsmith::basics::ReverbDouble used, fresh;
    if (!used.configure(rate, 1)) return false;
    std::uint32_t seed = 1;
    double a[2], b[2];
    double *usedIo[2] = {&a[0], &a[1]}, *freshIo[2] = {&b[0], &b[1]};
    auto input = [&]() {
        for (double &x : a) {
            seed = seed*1664525u + 1013904223u;
            x = int(seed >> 16)/65536.0 - 0.5;
        }
    };
    auto run = [&](int frames) {
        for (int i = 0; i < frames; ++i) {
            input();
            used.process(usedIo, 1);
        }
    };
    run(int(rate/10));

    double roomMs = 55, rt20 = 3;
    if (scenario != 3) {
        used.roomMs = roomMs;
        used.rt20 = rt20;
        run(int(rate/100)); // half of the 20 ms fade
    }
    if (scenario != 1) {
        used.roomMs = roomMs = 120;
        used.rt20 = rt20 = 0.5;
    }
    used.reset();

    fresh.roomMs = roomMs;
    fresh.rt20 = rt20;
    if (!fresh.configure(rate, 1)) return false;
    for (int i = 0; i < int(rate/2); ++i) {
        input();
        std::memcpy(b, a, sizeof a);
        used.process(usedIo, 1);
        fresh.process(freshIo, 1);
        if (std::memcmp(a, b, sizeof a)) return false;
    }
    return true;
}

} // namespace

int main() {
    signalsmith::basics::ReverbFloat used, fresh;
    constexpr int n = 256;
    if (!used.configure(48000, n) || !fresh.configure(48000, n)) return 1;
    float a[2][n], b[2][n];
    for (int block = 0; block < 100; ++block) {
        for (auto &channel : a) for (float &x : channel) x = 0.25f;
        used.process(a, n);
    }
    used.reset();
    for (int block = 0; block < 200; ++block) {
        std::memset(a, 0, sizeof a);
        std::memset(b, 0, sizeof b);
        used.process(a, n);
        fresh.process(b, n);
        if (std::memcmp(a, b, sizeof a)) return 2;
    }

    int status = 0;
    for (double rate : {44100.0, 48000.0, 96000.0}) {
        for (int scenario = 1; scenario <= 3; ++scenario) {
            const bool same = resetMatchesFresh(rate, scenario);
            std::printf("reset scenario %d at %.0f Hz: %s\n", scenario, rate,
                same ? "identical" : "DIFFERENT");
            if (!same) status = 3;
        }
    }
    return status;
}
