// Concurrent first use of the C API: separate mixers, loudness scans and meters
// must not share unsynchronized state (docs/API.md). The threaded phase runs
// before any other sm_* call, so it covers first-time initialization. Run under
// TSan too.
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
    {48000, 333, {SM_SETTINGS_VERSION, {-6,5,-4,3,-2,1,-1,2,-3,4}, 0.8f, 0.5f, 0.75f, 0, 0.0f}},
    {96000, 1024, {SM_SETTINGS_VERSION, {0,0,6,0,0,-6,0,0,3,0}, 0.15f, 2.0f, 1.0f, 1, 0.0f}},
    {48000, capacity, SM_SETTINGS_DEFAULT},
};

// Change the space of a playing mixer: presets and custom ranges alternate.
void switchSpace(sm_mixer *m, const Config &c, uint32_t turn) {
    constexpr sm_reverb_space custom[] = {
        {SM_REVERB_VERSION, 10, 0.3f}, {SM_REVERB_VERSION, 200, 4},
        {SM_REVERB_VERSION, 45, 1.5f}, {SM_REVERB_VERSION, 130, 2.5f}};
    sm_reverb_space space = custom[turn/2%4];
    float mix = 0;
    if (turn%2) CHECK(sm_reverb_preset(turn/2%4, &space, &mix) == SM_OK);
    CHECK(sm_set_reverb_space(m, &space) == SM_OK);
    // A dry mixer would hide the change from the output comparison.
    if (mix > 0 && c.settings.reverb_mix == 0) {
        sm_settings wet = c.settings;
        wet.reverb_mix = mix;
        CHECK(sm_set_settings(m, &wet) == SM_OK);
    }
}

struct Result {
    std::vector<float> pcm; // processed, then drained
    float lufs = 0, meterLufs = 0, truePeak = 0; // meter is fed in pieces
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
    // Meter the input before the mixer overwrites it. Keep this loop tight and
    // initialize more meters inside it: TSan can only report an unlocked add
    // while it still has the history of both racing accesses.
    sm_meter *meter = nullptr;
    CHECK(sm_meter_create(c.hz, &meter) == SM_OK);
    for (uint32_t i = 0; i < c.hz; i += c.block) {
        CHECK(sm_meter_add(meter, &result.pcm[2*size_t(i)],
                           std::min(c.block, c.hz - i)) == SM_OK);
        if (i % (c.hz/10) < c.block) {
            sm_meter *other = nullptr;
            CHECK(sm_meter_create(c.hz, &other) == SM_OK);
            sm_meter_destroy(other);
        }
    }
    CHECK(sm_meter_read(meter, &result.meterLufs, &result.truePeak) == SM_OK);
    CHECK(!std::memcmp(&result.meterLufs, &result.lufs, sizeof result.lufs));
    CHECK(std::isfinite(result.truePeak));
    sm_meter_destroy(meter);
    for (uint32_t i = 0; i < c.hz; i += c.block) {
        // Eighths of the second, twice in a row: the second lands in the fade.
        if (i % (c.hz/8) < 2*c.block) switchSpace(m, c, uint32_t(index) + i/c.block);
        CHECK(sm_process_interleaved(m, &result.pcm[2*size_t(i)],
                                     std::min(c.block, c.hz - i)) == SM_OK);
    }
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
        !std::memcmp(&a.lufs, &b.lufs, sizeof a.lufs) &&
        !std::memcmp(&a.meterLufs, &b.meterLufs, sizeof a.meterLufs) &&
        !std::memcmp(&a.truePeak, &b.truePeak, sizeof a.truePeak);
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
