#include "common.h"
#include <chrono>
#include <cmath>

int main(int argc, char **argv) {
    const long seconds = argc == 2 ? std::strtol(argv[1], nullptr, 10) : 60;
    CHECK(argc <= 2 && seconds > 0 && seconds <= 86400);
    sm_mixer *m = nullptr;
    CHECK(sm_create(SM_API_VERSION, rate, capacity, 0, &full, &m) == SM_OK);
    float pcm[2*capacity];
    constexpr uint32_t sizes[] = {1,64,333,4096,333,64,1,4096};
    uint32_t seed = 13;
    uint64_t blocks = 0, remaining = uint64_t(seconds)*rate;
    double energy = 0;
    const auto start = std::chrono::steady_clock::now();
    while (remaining) {
        uint32_t n = sizes[blocks % 8];
        if (remaining < n) n = uint32_t(remaining);
        for (uint32_t i = 0; i < 2*n; ++i) {
            seed = seed*1664525u + 1013904223u;
            pcm[i] = float(seed >> 8)/8388608.f - 1.f;
        }
        CHECK((blocks % 2 ? sm_process_interleaved(m, pcm, n)
                          : sm_process_planar(m, pcm, pcm+n, n)) == SM_OK);
        for (uint32_t i = 0; i < 2*n; ++i) {
            CHECK(std::isfinite(pcm[i]) && std::abs(pcm[i]) <= 1);
            energy += double(pcm[i])*pcm[i];
        }
        remaining -= n;
        ++blocks;
    }
    const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
    CHECK(energy > 0 && elapsed > 0);
    std::printf("%ld s audio, %llu blocks, %.4f s elapsed, %.2fx realtime, RMS %.6f\n",
        seconds, (unsigned long long)blocks, elapsed, seconds/elapsed,
        std::sqrt(energy/(2.0*rate*seconds)));
    sm_destroy(m);
}
