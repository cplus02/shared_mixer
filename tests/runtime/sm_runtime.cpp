#include "common.h"
#include <algorithm>
#include <chrono>
#include <new>
#include <vector>
#ifdef SM_ZONE
#include <malloc/malloc.h>
#endif

// Single-threaded test. Never log or allocate from inside a hook.
namespace {
struct Counts { unsigned calls, releases, failAt, cCalls; } counts;
bool active;
bool fail(bool c) {
    if (!active) return false;
    counts.cCalls += c;
    return ++counts.calls == counts.failAt;
}
void release(void *p) { if (active && p) ++counts.releases; }
}

#ifdef SM_ZONE
#define HOOK(name) name
static void *raw_malloc(size_t n) { return malloc_zone_malloc(malloc_default_zone(), n); }
static void raw_free(void *p) { if (p) malloc_zone_free(malloc_zone_from_ptr(p), p); }
static void *raw_calloc(size_t n, size_t size) {
    return malloc_zone_calloc(malloc_default_zone(), n, size);
}
static void *raw_realloc(void *p, size_t n) {
    return p ? malloc_zone_realloc(malloc_zone_from_ptr(p), p, n) : raw_malloc(n);
}
#elif defined(SM_WRAP)
#define HOOK(name) __wrap_ ## name
extern "C" {
void *__real_malloc(size_t);
void *__real_calloc(size_t, size_t);
void *__real_realloc(void *, size_t);
void __real_free(void *);
}
#define raw_malloc __real_malloc
#define raw_calloc __real_calloc
#define raw_realloc __real_realloc
#define raw_free __real_free
#else
#define raw_malloc std::malloc
#define raw_free std::free
#endif

#ifdef HOOK
extern "C" void *HOOK(malloc)(size_t n) { return fail(true) ? nullptr : raw_malloc(n); }
extern "C" void *HOOK(calloc)(size_t n, size_t s) { return fail(true) ? nullptr : raw_calloc(n,s); }
extern "C" void *HOOK(realloc)(void *p, size_t n) {
    if (fail(true)) return nullptr;
    void *q = raw_realloc(p,n);
    if (q || !n) release(p);
    return q;
}
extern "C" void HOOK(free)(void *p) { release(p); raw_free(p); }
#endif

void *operator new(size_t n) {
    if (!fail(false)) if (void *p = raw_malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void *operator new[](size_t n) { return ::operator new(n); }
void operator delete(void *p) noexcept { release(p); raw_free(p); }
void operator delete[](void *p) noexcept { ::operator delete(p); }
void operator delete(void *p, size_t) noexcept { ::operator delete(p); }
void operator delete[](void *p, size_t) noexcept { ::operator delete(p); }

void *operator new(size_t n, const std::nothrow_t &) noexcept {
    try { return ::operator new(n); } catch (...) { return nullptr; }
}
void *operator new[](size_t n, const std::nothrow_t &tag) noexcept {
    return ::operator new(n, tag);
}
void operator delete(void *p, const std::nothrow_t &) noexcept { ::operator delete(p); }
void operator delete[](void *p, const std::nothrow_t &) noexcept { ::operator delete(p); }

#if defined(__cpp_aligned_new) && (defined(__APPLE__) || defined(__linux__))
void *operator new(size_t n, std::align_val_t alignment) {
    void *p = nullptr;
    if (fail(false) || posix_memalign(&p, size_t(alignment), n ? n : 1)) throw std::bad_alloc();
    return p;
}
void *operator new[](size_t n, std::align_val_t a) { return ::operator new(n, a); }
void operator delete(void *p, std::align_val_t) noexcept { ::operator delete(p); }
void operator delete[](void *p, std::align_val_t) noexcept { ::operator delete(p); }
void operator delete(void *p, size_t, std::align_val_t) noexcept { ::operator delete(p); }
void operator delete[](void *p, size_t, std::align_val_t) noexcept { ::operator delete(p); }
#endif

static void creation() {
    unsigned total = 0;
    for (unsigned i = 0; i <= total; ++i) {
        sm_mixer *m = reinterpret_cast<sm_mixer *>(&counts);
        counts = {0,0,i,0};
        active = true;
        const auto result = sm_create(SM_API_VERSION, rate, capacity, 0, &full, &m);
        if (!i) {
            CHECK(result == SM_OK && m);
            total = counts.calls;
            CHECK(total > counts.cCalls);
#ifdef HOOK
            CHECK(counts.cCalls > 0); // bs2b_open
#endif
            sm_destroy(m);
        }
        active = false;
        if (!i) std::printf("create: %u allocations (%u C)\n", total, counts.cCalls);
        if (i && (counts.calls < i || result != SM_ERR_MEMORY || m)) {
            std::fprintf(stderr, "failure #%u returned %d, out=%p\n", i, int(result), (void *)m);
            std::abort();
        }
        CHECK(counts.calls == counts.releases + (i != 0));
    }
    std::printf("%u failure injections passed\n", total);
}

// Both ends of the space range.
constexpr sm_reverb_space smallSpace = {SM_REVERB_VERSION, 10, 0.3f};
constexpr sm_reverb_space hugeSpace = {SM_REVERB_VERSION, 200, 4};

static void playback(uint32_t bypass) {
    sm_mixer *m = nullptr;
    const sm_settings flat = SM_SETTINGS_DEFAULT;
    CHECK(sm_create(SM_API_VERSION, rate, capacity, bypass, &flat, &m) == SM_OK && m);
    float pcm[2*capacity] = {};
    sm_settings lifted = SM_SETTINGS_DEFAULT;
    lifted.output_ceiling_db = -6;
    counts = {};
    active = true;
    const auto delay = sm_delay_frames(m), tail = sm_max_tail_frames(m);
    CHECK(tail <= 4*rate);
    uint32_t written, done;
    for (int i = 0; i < 8; ++i) {
        pcm[0] = 2;
        CHECK(sm_set_settings(m, &full) == SM_OK);
        CHECK(sm_process_planar(m, pcm, pcm+capacity, 64) == SM_OK);
        CHECK(sm_set_reverb_space(m, &smallSpace) == SM_OK);
        CHECK(sm_process_planar(m, pcm, pcm+capacity, 64) == SM_OK);
        CHECK(sm_set_reverb_space(m, &hugeSpace) == SM_OK); // during the 20 ms fade
        CHECK(sm_set_settings(m, &flat) == SM_OK);
        CHECK(sm_process_interleaved(m, pcm, 333) == SM_OK);
        // Ceiling on, mid-ramp change and back: still realtime-safe.
        CHECK(sm_set_settings(m, &lifted) == SM_OK);
        CHECK(sm_process_interleaved(m, pcm, 333) == SM_OK);
        CHECK(sm_set_settings(m, &flat) == SM_OK);
        CHECK(sm_process_planar(m, pcm, pcm+capacity, 64) == SM_OK);
        for (uint32_t preset = 0; preset <= SM_REVERB_LARGE_HALL; ++preset) {
            sm_reverb_space space;
            float mix;
            CHECK(sm_reverb_preset(preset, &space, &mix) == SM_OK);
            CHECK(sm_set_reverb_space(m, &space) == SM_OK);
            CHECK(sm_process_interleaved(m, pcm, capacity) == SM_OK);
        }
        CHECK(sm_set_settings(m, &full) == SM_OK);
        CHECK(sm_process_interleaved(m, pcm, capacity) == SM_OK);
        CHECK(sm_drain_planar(m, pcm, pcm+capacity, 1, &written, &done) == SM_OK);
        CHECK(sm_update_settings(m, &flat) == SM_OK);
        CHECK(sm_set_reverb_space(m, &smallSpace) == SM_OK);
        CHECK(sm_reset(m) == SM_OK);
        CHECK(sm_process_planar(m, pcm, pcm+capacity, capacity) == SM_OK);
        CHECK(sm_set_settings(m, &flat) == SM_OK);
        uint64_t drained = 0;
        do {
            CHECK(sm_update_settings(m, drained%999 == 1 ? &lifted :
                drained%666 ? &full : &flat) == SM_OK);
            CHECK(sm_set_reverb_space(m, drained%666 ? &hugeSpace : &smallSpace) == SM_OK);
            CHECK(sm_drain_interleaved(m, pcm, 333, &written, &done) == SM_OK);
            CHECK(written <= 333 && (done || written == 333));
            drained += written;
            CHECK(drained <= uint64_t(delay)+tail);
        } while (!done);
        CHECK(drained >= delay);
        CHECK(sm_process_interleaved(m, pcm, 1) == SM_ERR_STATE);
        CHECK(sm_set_settings(m, &full) == SM_ERR_STATE);
        CHECK(sm_update_settings(m, &full) == SM_OK);
        CHECK(sm_set_reverb_space(m, &hugeSpace) == SM_OK); // after the drain completed
        CHECK(sm_reset(m) == SM_OK);
    }
    active = false;
    std::printf("bypass=%u: %u allocations, %u releases\n", bypass, counts.calls, counts.releases);
    CHECK(!counts.calls && !counts.releases);
    sm_destroy(m);
}

// Upstream rebuilds its delay tables in the first frame after a space change.
// Printed only: machine speed is not a pass criterion.
static void spaceSwitchCost() {
    sm_mixer *m = nullptr;
    CHECK(sm_create(SM_API_VERSION, rate, capacity, 0, &full, &m) == SM_OK && m);
    float pcm[2*capacity] = {};
    std::vector<double> us(1000);
    for (size_t i = 0; i < us.size(); ++i) {
        // Longer than the fade, so that the next change starts a new one at once.
        CHECK(sm_process_interleaved(m, pcm, capacity) == SM_OK);
        CHECK(sm_set_reverb_space(m, i%2 ? &hugeSpace : &smallSpace) == SM_OK);
        pcm[0] = pcm[1] = 0.25f;
        const auto begin = std::chrono::steady_clock::now();
        const auto status = sm_process_interleaved(m, pcm, 1);
        const auto end = std::chrono::steady_clock::now();
        CHECK(status == SM_OK);
        us[i] = std::chrono::duration<double, std::micro>(end - begin).count();
    }
    sm_destroy(m);
    std::sort(us.begin(), us.end());
    std::printf("first frame after a space change: median %.3f us, max %.3f us (%zu changes)\n",
        (us[us.size()/2 - 1] + us[us.size()/2])/2, us.back(), us.size());
}

int main() {
    creation();
    playback(0);
    playback(1);
    spaceSwitchCost();
    return 0;
}
