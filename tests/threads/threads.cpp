// Concurrent first use of the C API: separate mixers and loudness scans must not
// share unsynchronized state (docs/API.md). The threaded phase runs before any
// other sm_* call, so it covers first-time initialization. Run under TSan too.
#include "../runtime/common.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <thread>
#include <vector>

namespace {
constexpr int threads = 4, rounds = 3;

struct Config {
    uint32_t hz, block;
    sm_settings settings;
};
constexpr Config configs[threads] = {
    {44100, 64, full},
    {48000, 333, {SM_SETTINGS_VERSION, {-6,5,-4,3,-2,1,-1,2,-3,4}, 0.8f, 0.5f, 0.75f, 0}},
    {96000, 1024, {SM_SETTINGS_VERSION, {0,0,6,0,0,-6,0,0,3,0}, 0.15f, 2.0f, 1.0f, 1}},
    {48000, capacity, SM_SETTINGS_DEFAULT},
};

struct Result {
    std::vector<float> pcm; // processed, then drained
    float lufs = 0;
};

Result render(int index) {
    const Config &c = configs[index];
    // One second: long enough for a gated (finite) loudness result.
    Result result{std::vector<float>(2*size_t(c.hz))};
    uint32_t state = 0x9e3779b9u*uint32_t(index + 1); // xorshift32
    for (float &x : result.pcm) {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        x = float(int(state >> 16) - 32768)/65536.f;
    }
    sm_mixer *m = nullptr;
    CHECK(sm_create(SM_API_VERSION, c.hz, capacity, 0, &c.settings, &m) == SM_OK);
    CHECK(sm_measure_lufs(c.hz, result.pcm.data(), c.hz, &result.lufs) == SM_OK);
    CHECK(std::isfinite(result.lufs));
    for (uint32_t i = 0; i < c.hz; i += c.block)
        CHECK(sm_process_interleaved(m, &result.pcm[2*size_t(i)],
                                     std::min(c.block, c.hz - i)) == SM_OK);
    std::vector<float> tail(2*size_t(c.block));
    for (uint32_t written = 0, done = 0; !done;) {
        CHECK(sm_drain_interleaved(m, tail.data(), c.block, &written, &done) == SM_OK);
        result.pcm.insert(result.pcm.end(), tail.begin(), tail.begin() + 2*size_t(written));
    }
    sm_destroy(m);
    return result;
}

bool identical(const Result &a, const Result &b) {
    return a.pcm.size() == b.pcm.size() &&
        !std::memcmp(a.pcm.data(), b.pcm.data(), a.pcm.size()*sizeof(float)) &&
        !std::memcmp(&a.lufs, &b.lufs, sizeof a.lufs);
}
} // namespace

int main() {
    std::array<std::array<Result, rounds>, threads> results;
    std::atomic<bool> go{false};
    std::vector<std::thread> workers;
    for (int t = 0; t < threads; ++t) workers.emplace_back([&, t] {
        while (!go.load()) std::this_thread::yield();
        for (Result &r : results[t]) r = render(t);
    });
    go.store(true);
    for (auto &w : workers) w.join();

    // Single-threaded recomputation is the reference.
    for (int t = 0; t < threads; ++t) {
        const Result reference = render(t);
        for (const Result &r : results[t]) CHECK(identical(r, reference));
    }
    std::printf("sm_threads: %d threads x %d rounds bit-identical\n", threads, rounds);
}
