#include <shared_mixer.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <vector>

namespace {
using U = uint32_t;
using PCM = std::vector<float>;
using Mixer = std::unique_ptr<sm_mixer, decltype(&sm_destroy)>;
constexpr sm_settings flat = SM_SETTINGS_DEFAULT;
constexpr float inf = std::numeric_limits<float>::infinity();
constexpr float nanSample = std::numeric_limits<float>::quiet_NaN();
constexpr U rates[] = {44100, 48000, 96000};

#define CHECK(expr) do { if (!(expr)) { \
    std::fprintf(stderr, "%s:%d: %s\n", __func__, __LINE__, #expr); \
    std::exit(1); } } while (false)

Mixer open(U rate, sm_settings settings = flat, U bypass = 0, U capacity = 4096) {
    sm_mixer *p = nullptr;
    CHECK(sm_create(SM_API_VERSION, rate, capacity, bypass, &settings, &p) == SM_OK);
    CHECK(p);
    return Mixer(p, sm_destroy);
}

void same(const PCM &a, const PCM &b) {
    CHECK(a.size() == b.size());
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::memcmp(&a[i], &b[i], sizeof(float))) {
            std::fprintf(stderr, "frame %zu channel %zu: %a vs %a\n", i/2, i%2, a[i], b[i]);
            std::exit(1);
        }
    }
}

void near(float actual, double expected, double tolerance = 0.00001) {
    if (!(std::abs(actual - expected) <= tolerance)) {
        std::fprintf(stderr, "got %.9g, expected %.9g +/- %g\n", actual, expected, tolerance);
        std::exit(1);
    }
}

enum Layout { interleaved, planar, alternating };
// One uninterrupted timeline. Each call may switch layout, even during drain.
struct Stream {
    sm_mixer *m;
    U block, delay, tail;
    Layout layout;
    bool split = false;
    PCM output, lr, left, right;

    Stream(const Mixer &p, U n = 4096, Layout format = interleaved)
        : m(p.get()), block(n), delay(sm_delay_frames(m)), tail(sm_max_tail_frames(m)),
          layout(format), lr(2*n+1), left(n+1), right(n+1) {}

    void push(const PCM &input) {
        CHECK(input.size()%2 == 0);
        for (size_t i = 0; i < input.size(); i += 2*block)
            step(input.data()+i, std::min<size_t>(block, (input.size()-i)/2));
    }

    bool step(const float *input, U n) {
        split = layout == planar || (layout == alternating && !split);
        lr[2*n] = left[n] = right[n] = 99;
        if (input) {
            std::memcpy(lr.data(), input, 2*n*sizeof(float));
        } else {
            std::fill_n(lr.data(), 2*n, 99);
        }
        if (split) for (U i = 0; i < n; ++i) {
            left[i] = lr[2*i];
            right[i] = lr[2*i+1];
        }
        U written = n, done = 0;
        if (input) {
            CHECK((split ? sm_process_planar(m, left.data(), right.data(), n)
                         : sm_process_interleaved(m, lr.data(), n)) == SM_OK);
        } else {
            written = done = UINT32_MAX;
            CHECK((split ? sm_drain_planar(m, left.data(), right.data(), n, &written, &done)
                         : sm_drain_interleaved(m, lr.data(), n, &written, &done)) == SM_OK);
            CHECK(done <= 1 && written <= n && (done || written == n));
        }
        CHECK(lr[2*n] == 99 && left[n] == 99 && right[n] == 99);
        if (split) for (U i = 0; i < n; ++i) {
            lr[2*i] = left[i];
            lr[2*i+1] = right[i];
        }
        for (U i = 2*written; i < 2*n; ++i) CHECK(lr[i] == 0);
        output.insert(output.end(), lr.begin(), lr.begin()+2*written);
        return done != 0;
    }

    void finish() {
        size_t start = output.size();
        size_t limit = start ? size_t(delay)+tail : 0;
        bool done;
        do {
            done = step(nullptr, block);
            CHECK((output.size()-start)/2 <= limit);
            if (!done) CHECK((output.size()-start)/2 < limit);
        } while (!done);
        if (start) CHECK((output.size()-start)/2 >= delay);
        size_t end = output.size();
        CHECK(step(nullptr, block) && output.size() == end);
        CHECK(delay == sm_delay_frames(m) && tail == sm_max_tail_frames(m));
    }
};

void rejected(sm_mixer *m) {
    float a[] = {1, 2}, b[] = {3, 4};
    CHECK(sm_process_planar(m, a, b, 2) == SM_ERR_STATE);
    CHECK(a[0] == 0 && a[1] == 0 && b[0] == 0 && b[1] == 0);
    a[0] = a[1] = 1;
    CHECK(sm_process_interleaved(m, a, 1) == SM_ERR_STATE);
    CHECK(a[0] == 0 && a[1] == 0);
    CHECK(sm_set_settings(m, &flat) == SM_ERR_STATE);
}

using Meter = std::unique_ptr<sm_meter, decltype(&sm_meter_destroy)>;

Meter openMeter(U rate) {
    sm_meter *p = nullptr;
    CHECK(sm_meter_create(rate, &p) == SM_OK);
    CHECK(p);
    return Meter(p, sm_meter_destroy);
}

struct Reading { float lufs, truePeak; };

Reading readMeter(const Meter &meter) {
    Reading r{9, 9};
    CHECK(sm_meter_read(meter.get(), &r.lufs, &r.truePeak) == SM_OK);
    return r;
}

bool sameBits(float a, float b) { return !std::memcmp(&a, &b, sizeof a); }

bool sameReading(const Reading &a, const Reading &b) {
    return sameBits(a.lufs, b.lufs) && sameBits(a.truePeak, b.truePeak);
}

void meterErrors() {
    sm_meter_destroy(nullptr);
    CHECK(sm_meter_create(48000, nullptr) == SM_ERR_ARGUMENT);
    auto meter = openMeter(48000), untouched = openMeter(48000);
    for (U rate : {0u, 32000u, 47999u, 88200u, 192000u, UINT32_MAX}) {
        sm_meter *out = meter.get();
        CHECK(sm_meter_create(rate, &out) == SM_ERR_ARGUMENT && !out);
    }
    PCM signal(2*48000);
    for (size_t i = 0; i < signal.size(); ++i) signal[i] = float(int(i%97)-48)/256;
    for (auto *m : {meter.get(), untouched.get()})
        CHECK(sm_meter_add(m, signal.data(), 48000) == SM_OK);
    const Reading before = readMeter(meter);
    CHECK(std::isfinite(before.lufs) && std::isfinite(before.truePeak));

    CHECK(sm_meter_add(nullptr, signal.data(), 1) == SM_ERR_ARGUMENT);
    CHECK(sm_meter_add(meter.get(), nullptr, 1) == SM_ERR_ARGUMENT);
    CHECK(sm_meter_add(meter.get(), signal.data(), 0) == SM_ERR_ARGUMENT);
    float lufs = 9, truePeak = 9;
    CHECK(sm_meter_read(nullptr, &lufs, &truePeak) == SM_ERR_ARGUMENT);
    CHECK(sm_meter_read(meter.get(), nullptr, &truePeak) == SM_ERR_ARGUMENT);
    CHECK(sm_meter_read(meter.get(), &lufs, nullptr) == SM_ERR_ARGUMENT);
    CHECK(lufs == 9 && truePeak == 9);

    // Rejected arguments neither change the measurement nor lock the meter.
    CHECK(sameReading(readMeter(meter), before));
    for (auto *m : {meter.get(), untouched.get()})
        CHECK(sm_meter_add(m, signal.data(), 48000) == SM_OK);
    CHECK(sameReading(readMeter(meter), readMeter(untouched)));
}

void errors() {
    CHECK(flat.version == 2 && flat.master_gain == 1 && flat.width == 1);
    CHECK(flat.crossfeed == 0 && flat.reverb_mix == 0 && flat.output_ceiling_db == 0);
    for (float db : flat.eq_db) CHECK(db == 0);
    CHECK(SM_LIBRARY_VERSION == 0x010400u && sm_library_version() == SM_LIBRARY_VERSION);
    CHECK(SM_API_VERSION == 1 && SM_SETTINGS_VERSION == 2);
    sm_destroy(nullptr);
    meterErrors();
    float frame[2] = {}, lufs = 0;
    CHECK(sm_measure_lufs(0, frame, 1, &lufs) == SM_ERR_ARGUMENT);
    CHECK(sm_measure_lufs(48000, nullptr, 1, &lufs) == SM_ERR_ARGUMENT);
    CHECK(sm_measure_lufs(48000, frame, 1, nullptr) == SM_ERR_ARGUMENT);
    CHECK(sm_set_track_loudness(nullptr, -20, -18) == SM_ERR_ARGUMENT);
    auto track = open(48000);
    for (float measured : {nanSample, inf})
        CHECK(sm_set_track_loudness(track.get(), measured, -18) == SM_ERR_ARGUMENT);
    for (float target : {nanSample, inf, -inf, std::nextafter(-36.f, -inf), std::nextafter(-10.f, inf)})
        CHECK(sm_set_track_loudness(track.get(), -20, target) == SM_ERR_ARGUMENT);
    for (float target : {-36.f, -10.f})
        CHECK(sm_set_track_loudness(track.get(), -20, target) == SM_OK);
    CHECK(sm_reset(nullptr) == SM_ERR_ARGUMENT);
    const auto updates = {sm_set_settings, sm_update_settings};
    for (auto update : updates) CHECK(update(nullptr, &flat) == SM_ERR_ARGUMENT);
    CHECK(sm_create(1, 48000, 2, 0, &flat, nullptr) == SM_ERR_ARGUMENT);
    for (U bypass : {0u, 1u}) {
        auto p = open(48000, flat, bypass, 2);
        auto m = p.get();
        auto fail = [&](U api, U rate, U cap, U mode, const sm_settings *s, sm_status error) {
            sm_mixer *out = m;
            CHECK(sm_create(api, rate, cap, mode, s, &out) == error && !out);
        };
        for (U v : {0u, 3u, UINT32_MAX}) {
            fail(v, 48000, 2, bypass, &flat, SM_ERR_VERSION);
            auto bad = flat;
            bad.version = v;
            bad.width = nanSample;
            fail(1, 48000, 2, bypass, &bad, SM_ERR_VERSION);
            for (auto update : updates) CHECK(update(m, &bad) == SM_ERR_VERSION);
        }
        for (U rate : {0u, 32000u, 47999u, 88200u, 192000u, UINT32_MAX})
            fail(1, rate, 2, bypass, &flat, SM_ERR_ARGUMENT);
        for (U n : {0u, 65537u, UINT32_MAX}) fail(1, 48000, n, bypass, &flat, SM_ERR_ARGUMENT);
        fail(1, 48000, 2, 2, &flat, SM_ERR_ARGUMENT);
        fail(1, 48000, 2, bypass, nullptr, SM_ERR_ARGUMENT);
        for (auto update : updates) CHECK(update(m, nullptr) == SM_ERR_ARGUMENT);
        auto invalid = [&](sm_settings s) {
            fail(1, 48000, 2, bypass, &s, SM_ERR_ARGUMENT);
            for (auto update : updates) CHECK(update(m, &s) == SM_ERR_ARGUMENT);
        };
        for (U i = 0; i < 13; ++i) {
            auto s = flat;
            float &field = i < 10 ? s.eq_db[i] : i == 10 ? s.reverb_mix : i == 11 ? s.width : s.master_gain;
            float low = i < 10 ? -12 : 0, high = i < 10 ? 12 : i == 10 ? 1 : 2;
            for (float x : {nanSample, inf, -inf, std::nextafter(low, -inf), std::nextafter(high, inf)}) {
                field = x;
                invalid(s);
            }
            for (float x : {low, high}) {
                field = x;
                for (auto update : updates) CHECK(update(m, &s) == SM_OK);
            }
        }
        auto bad = flat;
        bad.crossfeed = 2;
        invalid(bad);
        float a[6] = {9,9,9,9,9,9}, b[3] = {9,9,9};
        U w = 5, d = 5;
        for (U n : {0u, 3u, UINT32_MAX}) {
            CHECK(sm_process_planar(m, a, b, n) == SM_ERR_ARGUMENT);
            CHECK(sm_process_interleaved(m, a, n) == SM_ERR_ARGUMENT);
            CHECK(sm_drain_planar(m, a, b, n, &w, &d) == SM_ERR_ARGUMENT && !w && !d);
            w = d = 5;
            CHECK(sm_drain_interleaved(m, a, n, &w, &d) == SM_ERR_ARGUMENT && !w && !d);
            for (float x : a) CHECK(x == 9);
            for (float x : b) CHECK(x == 9);
        }
        CHECK(sm_process_planar(m, nullptr, b, 2) == SM_ERR_ARGUMENT);
        CHECK(sm_process_planar(m, a, nullptr, 2) == SM_ERR_ARGUMENT);
        CHECK(sm_process_interleaved(m, nullptr, 2) == SM_ERR_ARGUMENT);
        CHECK(sm_process_interleaved(nullptr, a, 2) == SM_ERR_ARGUMENT);
        CHECK(sm_process_planar(nullptr, a, b, 2) == SM_ERR_ARGUMENT);
        CHECK(sm_drain_planar(m, nullptr, b, 2, &w, &d) == SM_ERR_ARGUMENT);
        CHECK(sm_drain_planar(m, a, nullptr, 2, &w, &d) == SM_ERR_ARGUMENT);
        CHECK(sm_drain_interleaved(m, nullptr, 2, &w, &d) == SM_ERR_ARGUMENT);
        CHECK(sm_drain_interleaved(nullptr, a, 2, &w, &d) == SM_ERR_ARGUMENT);
        CHECK(sm_drain_planar(nullptr, a, b, 2, &w, &d) == SM_ERR_ARGUMENT);
        for (bool missingDone : {true, false}) {
            std::fill_n(a, 6, 9);
            std::fill_n(b, 3, 9);
            U *wp = missingDone ? &w : nullptr, *dp = missingDone ? nullptr : &d;
            w = d = 9;
            CHECK(sm_drain_planar(m, a, b, 2, wp, dp) == SM_ERR_ARGUMENT);
            CHECK(!(missingDone ? w : d) && !a[0] && !a[1] && !b[0] && !b[1]);
            CHECK(a[2] == 9 && b[2] == 9);
            std::fill_n(a, 6, 9);
            w = d = 9;
            CHECK(sm_drain_interleaved(m, a, 2, wp, dp) == SM_ERR_ARGUMENT);
            CHECK(!(missingDone ? w : d) && !a[0] && !a[1] && !a[2] && !a[3] && a[4] == 9);
        }
        Stream empty(p, 2, alternating);
        empty.finish();
        rejected(m);
        // Argument checks still precede the state check while draining.
        auto stale = flat;
        stale.version = 0;
        for (auto update : updates) {
            CHECK(update(m, nullptr) == SM_ERR_ARGUMENT);
            CHECK(update(m, &stale) == SM_ERR_VERSION);
            CHECK(update(m, &bad) == SM_ERR_ARGUMENT);
        }
        CHECK(sm_update_settings(m, &flat) == SM_OK);
        CHECK(sm_reset(m) == SM_OK);
        CHECK(sm_process_interleaved(m, a, 2) == SM_OK);
        for (U cap : {1u, 65536u}) {
            auto edge = open(48000, flat, bypass, cap);
            Stream(edge, cap).push(PCM(2*cap));
        }
    }
}

sm_settings effects() {
    auto s = flat;
    s.eq_db[1] = -5;
    s.eq_db[7] = 6;
    s.reverb_mix = 0.5f;
    s.width = 1.5f;
    s.crossfeed = 1;
    s.master_gain = 0.75f;
    return s;
}

PCM tone(U rate, U frames, double hz = 500) {
    PCM x(2*frames);
    for (U i = 0; i < frames; ++i)
        x[2*i] = float(0.05*std::sin(6.283185307179586*hz*i/rate));
    return x;
}

void bypass() {
    for (U rate : rates) {
        auto s = effects();
        s.master_gain = 0;
        auto p = open(rate, s, 1);
        PCM signal = {nanSample, -nanSample, inf, -inf, 0.f, -0.f, 100, -200};
        U payload = 0x7fc12345;
        std::memcpy(signal.data(), &payload, sizeof payload);
        for (Layout layout : {planar, interleaved, alternating}) {
            CHECK(sm_reset(p.get()) == SM_OK);
            Stream stream(p, 3, layout);
            CHECK(!stream.delay && !stream.tail);
            stream.push(signal);
            CHECK(sm_set_settings(p.get(), &flat) == SM_OK);
            stream.push(signal);
            stream.finish();
            PCM twice = signal;
            twice.insert(twice.end(), signal.begin(), signal.end());
            same(twice, stream.output);
            rejected(p.get());
            CHECK(sm_update_settings(p.get(), &s) == SM_OK);
            CHECK(stream.step(nullptr, 3));
            same(twice, stream.output);
            rejected(p.get());
        }
    }
}

void bounded(const PCM &x) {
    for (float sample : x) CHECK(std::isfinite(sample) && std::abs(sample) <= 1);
}

void streaming() {
    for (U rate : rates) {
        auto signal = tone(rate, rate/3+11);
        for (size_t i = 1; i < signal.size(); i += 2) signal[i] = float(int(i%23)-11)/32;
        signal.back() = -4;
        auto render = [&](U block, Layout layout, bool injectErrors,
                          decltype(&sm_set_settings) update = sm_set_settings) {
            auto p = open(rate, effects());
            Stream run(p, block, layout);
            CHECK(run.delay > 0 && run.tail <= rate*4);
            run.push(signal);
            auto target = flat;
            target.master_gain = 0;
            CHECK(update(p.get(), &target) == SM_OK);
            run.push(PCM(274, 0.1f));
            if (injectErrors) {
                auto bad = effects();
                bad.master_gain = inf;
                CHECK(sm_set_settings(p.get(), &bad) == SM_ERR_ARGUMENT);
                U written, done;
                float buf[2] = {};
                CHECK(sm_drain_interleaved(p.get(), buf, 0, &written, &done) == SM_ERR_ARGUMENT);
                CHECK(sm_process_planar(p.get(), buf, nullptr, 1) == SM_ERR_ARGUMENT);
            }
            run.push(PCM(100, -0.2f));
            auto next = effects();
            CHECK(update(p.get(), &next) == SM_OK);
            run.push(signal);
            run.finish();
            bounded(run.output);
            rejected(p.get());
            if (!injectErrors && update == sm_set_settings) std::printf("%u Hz D=%u T=%u drained=%zu\n", rate, run.delay,
                run.tail, run.output.size()/2-signal.size()-187);
            return run.output;
        };
        auto reference = render(4096, interleaved, false);
        same(reference, render(1, planar, true));
        same(reference, render(64, alternating, true));
        same(reference, render(333, interleaved, true));
        same(reference, render(4096, interleaved, false, sm_update_settings));

        // Interrupt an active tail and a ramp. The accepted snapshot must be owned.
        auto p = open(rate, effects());
        auto target = effects();
        target.eq_db[4] = 4;
        target.width = 0.6f;
        auto fresh = open(rate, target);
        Stream clean(fresh);
        clean.push(signal);
        clean.finish();
        for (bool drain : {false, true}) {
            CHECK(sm_reset(p.get()) == SM_OK);
            Stream dirty(p);
            dirty.push(signal);
            auto copy = target;
            CHECK(sm_set_settings(p.get(), &flat) == SM_OK);
            dirty.push(PCM(150, 2));
            CHECK(sm_set_settings(p.get(), &copy) == SM_OK);
            copy = flat;
            dirty.push(PCM(22, 3));
            if (drain) {
                CHECK(!dirty.step(nullptr, 1));
                rejected(p.get());
            }
            CHECK(sm_reset(p.get()) == SM_OK);
            Stream again(p, 333, alternating);
            CHECK(again.delay == dirty.delay && again.tail == dirty.tail);
            again.push(signal);
            again.finish();
            same(clean.output, again.output);
        }
    }
}

// Return delay-compensated audio, retaining any effect tail.
PCM audio(U rate, const sm_settings &s, const PCM &input) {
    auto p = open(rate, s);
    Stream run(p);
    run.push(input);
    run.finish();
    bounded(run.output);
    for (size_t i = 0; i < 2ull*run.delay; ++i) CHECK(run.output[i] == 0);
    run.output.erase(run.output.begin(), run.output.begin()+2ull*run.delay);
    return run.output;
}

void loudness(U rate) {
    auto measure = [rate](const PCM &x) {
        float result = 0;
        CHECK(sm_measure_lufs(rate, x.data(), U(x.size()/2), &result) == SM_OK);
        return result;
    };
    CHECK(measure(PCM(2*rate)) == -inf);
    CHECK(measure(tone(rate, rate/4, 1000)) == -inf);

    // A 1 kHz sine at 0.05 peak measures about -29 LUFS on one channel.
    auto input = tone(rate, rate, 1000);
    near(measure(input), -29.03, 0.15);
    for (U i = 0; i < rate; ++i) input[2*i+1] = input[2*i];
    for (float expected : {-26.02f, -13.98f}) {
        float measured = measure(input);
        near(measured, expected, 0.15);
        auto p = open(rate);
        CHECK(sm_set_track_loudness(p.get(), measured, -20) == SM_OK);
        Stream run(p, 333, alternating);
        run.push(input);
        run.finish();
        // Measure the settled second half, excluding the limiter delay.
        auto start = run.output.begin()+2*run.delay+rate;
        near(measure(PCM(start, start+rate)), -20, 0.05);
        for (float &x : input) x *= 4;
    }

    U n = (rate+99)/100;
    PCM dc(2*n, 0.125f);
    auto p = open(rate);
    Stream run(p, 64, alternating);
    run.push(dc);
    CHECK(sm_set_track_loudness(p.get(), -50, -18) == SM_OK);
    run.push(dc);
    CHECK(sm_set_track_loudness(p.get(), -inf, -18) == SM_OK);
    run.push(dc);
    run.finish();
    double peak = 0.125*std::pow(10.0, 12.0/20);
    for (U i = 1; i <= n; ++i) {
        size_t pos = 2*(run.delay+n+i-1);
        near(run.output.at(pos), 0.125+(peak-0.125)*i/n);
        near(run.output.at(pos+2*n), peak+(0.125-peak)*i/n);
    }

    CHECK(sm_reset(p.get()) == SM_OK);
    CHECK(sm_set_track_loudness(p.get(), -50, -18) == SM_OK);
    Stream(p).push(PCM(n/2, 0.125f));
    CHECK(sm_reset(p.get()) == SM_OK);
    Stream reset(p);
    reset.push(dc);
    reset.finish();
    for (U i = 0; i < 2*n; ++i) near(reset.output.at(2*reset.delay+i), peak);
}

// Feed in chunks of the given sizes, cycling through them.
void feed(const Meter &meter, const PCM &x, const std::vector<U> &sizes) {
    size_t at = 0;
    for (size_t k = 0; at < x.size()/2; ++k) {
        const U n = U(std::min<size_t>(sizes[k % sizes.size()], x.size()/2-at));
        CHECK(sm_meter_add(meter.get(), x.data()+2*at, n) == SM_OK);
        at += n;
    }
}

void metering(U rate) {
    auto whole = [rate](const PCM &x) {
        const Meter meter = openMeter(rate);
        feed(meter, x, {U(x.size()/2)});
        return readMeter(meter);
    };

    // Empty and silent meters.
    for (const Reading &r : {readMeter(openMeter(rate)), whole(PCM(2*rate))})
        CHECK(r.lufs == -inf && r.truePeak == -inf);

    // Chunking must not change a bit, and loudness matches the one-shot scan.
    // Noise with loud and quiet stretches exercises the relative gate.
    PCM noise(2*(2*size_t(rate)+7));
    U state = 0x9e3779b9u; // xorshift32
    for (size_t i = 0; i < noise.size(); ++i) {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        const float level = i/rate % 2 ? 1.f/64 : 0.5f;
        noise[i] = level*float(int(state >> 16) - 32768)/32768.f;
    }
    float lufs = 0;
    CHECK(sm_measure_lufs(rate, noise.data(), U(noise.size()/2), &lufs) == SM_OK);
    CHECK(std::isfinite(lufs));
    const Reading reference = whole(noise);
    CHECK(sameBits(reference.lufs, lufs) && std::isfinite(reference.truePeak));
    for (const std::vector<U> &sizes : {std::vector<U>{1}, {64}, {333}, {4096}, {1, 4096, 64, 1025, 333}}) {
        const Meter meter = openMeter(rate);
        feed(meter, noise, sizes);
        CHECK(sameReading(readMeter(meter), reference));
    }

    // Reading midway does not disturb what follows.
    const Meter resumed = openMeter(rate);
    const auto middle = noise.begin() + 2*(rate*7/10);
    feed(resumed, PCM(noise.begin(), middle), {4096});
    CHECK(sameReading(readMeter(resumed), readMeter(resumed)));
    feed(resumed, PCM(middle, noise.end()), {4096});
    CHECK(sameReading(readMeter(resumed), reference));

    // A quarter-rate sine at 45 degrees only samples +-0.7071 (-3.01 dBFS)
    // while the underlying waveform reaches 1.0, i.e. 0 dBTP. Tolerance as in
    // EBU Tech 3341 true-peak cases: +0.2/-0.4 dB. Fade in to avoid overshoot.
    for (U channel : {0u, 1u}) {
        PCM sine(2*size_t(rate));
        float samplePeak = 0;
        for (U i = 0; i < rate; ++i) {
            const U ramp = rate/10;
            const double fade = i < ramp ? 0.5 - 0.5*std::cos(3.141592653589793*i/ramp) : 1;
            sine[2*i+channel] = float(fade*std::sin(1.5707963267948966*(i%4) + 0.7853981633974483));
            samplePeak = std::max(samplePeak, std::abs(sine[2*i+channel]));
        }
        near(float(20*std::log10(samplePeak)), -3.0103, 0.0001);
        const float truePeak = whole(sine).truePeak;
        std::printf("%u Hz channel %u true peak %.4f dBTP\n", rate, channel, truePeak);
        CHECK(truePeak >= -0.4f && truePeak <= 0.2f);
    }

    // Input is sanitized like the protected path, and never modified.
    PCM dirty = noise, safe = noise;
    const float huge = std::numeric_limits<float>::max();
    const float bad[] = {nanSample, inf, -inf, huge, -huge, 17, -17, -nanSample};
    const float fixed[] = {0, 0, 0, 16, -16, 16, -16, 0};
    for (size_t i = 0; i < 8; ++i) {
        dirty[rate+i] = bad[i];
        safe[rate+i] = fixed[i];
    }
    const PCM copy = dirty;
    const Reading cleaned = whole(dirty);
    same(dirty, copy);
    CHECK(std::isfinite(cleaned.lufs) && std::isfinite(cleaned.truePeak));
    CHECK(sameReading(cleaned, whole(safe)));
}

void gain(U rate) {
    U n = (rate+99)/100, cut = n/3;
    auto initial = flat;
    initial.master_gain = 0;
    auto p = open(rate, initial);
    Stream run(p, 64, alternating);
    run.push(PCM(2*n, 0.125f));
    auto loud = flat;
    loud.master_gain = 2;
    CHECK(sm_set_settings(p.get(), &loud) == SM_OK);
    run.push(PCM(2*cut, 0.125f));
    CHECK(sm_set_settings(p.get(), &loud) == SM_OK);
    run.push(PCM(2*n, 0.125f));
    CHECK(sm_set_settings(p.get(), &initial) == SM_OK);
    run.push(PCM(2*cut, 0.125f));
    CHECK(sm_set_settings(p.get(), &flat) == SM_OK);
    run.push(PCM(2*n, 0.125f));
    run.finish();
    size_t frame = run.delay;
    auto ramp = [&](U count, double from, double to) {
        for (U i = 1; i <= count; ++i, ++frame) {
            double value = 0.125*(from+(to-from)*i/n);
            for (U ch : {0u, 1u}) near(run.output.at(2*frame+ch), value);
        }
    };
    ramp(n, 0, 0);
    ramp(n, 0, 2);
    ramp(cut, 2, 2);
    ramp(cut, 2, 0);
    ramp(n, 2-2.0*cut/n, 1);
}

double energy(const PCM &x, size_t begin, size_t end) {
    double sum = 0;
    for (size_t i = begin; i < end; i += 2) sum += double(x.at(i))*x.at(i);
    return sum;
}

// A sustained one-sided signal exposes an abrupt effect switch without
// specifying the interpolation curve or the implementation's filter state.
void transitions(U rate) {
    U n = (rate+99)/100;
    PCM dc(2*n);
    for (U i = 0; i < n; ++i) dc[2*i] = 0.125f;
    for (U effect : {0u, 1u, 2u}) {
        auto p = open(rate);
        Stream run(p, 333, alternating);
        run.push(dc);
        auto s = flat;
        if (effect == 0) s.width = 0;
        if (effect == 1) s.crossfeed = 1;
        if (effect == 2) s.reverb_mix = 1;
        CHECK(sm_set_settings(p.get(), &s) == SM_OK);
        run.push(dc);
        run.push(dc);
        run.finish();
        size_t start = 2*(run.delay+n);
        near(run.output[start], 0.125, 0.01);
        near(run.output[start+1], 0, 0.01);
        CHECK(std::abs(run.output[start+2*n]-0.125f) > 0.01f);
        if (effect == 0) {
            near(run.output[start+2*n-2], 0.0625);
            near(run.output[start+2*n-1], 0.0625);
        }
    }

    // A fade over a ringing tail must advance during drain just as with
    // explicit silence. Compare only the common prefix, not the tail policy.
    auto p = open(rate, effects()), q = open(rate, effects());
    Stream end(p, 333, alternating), zeros(q, 64, planar);
    auto input = tone(rate, rate/4);
    auto muted = effects();
    muted.master_gain = 0;
    for (auto *run : {&end, &zeros}) {
        run->push(input);
        CHECK(sm_set_settings(run->m, &muted) == SM_OK);
        run->push(PCM(2, 0.125f));
    }
    end.finish();
    zeros.push(PCM(2*(zeros.delay+2*n)));
    size_t common = std::min(end.output.size(), zeros.output.size());
    CHECK(common >= input.size()+2*(end.delay+1));
    end.output.resize(common);
    zeros.output.resize(common);
    same(end.output, zeros.output);
    for (size_t i = input.size()+2*(end.delay+n); i < common; ++i) near(end.output[i], 0);
}

void drainFrames(Stream &run, U frames) {
    for (U n; frames; frames -= n) {
        n = std::min(run.block, frames);
        CHECK(!run.step(nullptr, n));
    }
}

// Unlike Stream::finish, this may follow a partial drain that began at `start`.
void drainRest(Stream &run, size_t start) {
    bool done;
    do {
        done = run.step(nullptr, run.block);
        CHECK((run.output.size()-start)/2 <= size_t(run.delay)+run.tail);
    } while (!done);
}

void drainUpdates(U rate) {
    U n = (rate+99)/100;
    auto initial = effects();
    initial.eq_db[1] = 12;
    auto quieter = initial, recut = initial;
    quieter.master_gain = 0.25f;
    recut.eq_db[1] = -12;
    auto input = tone(rate, rate/4, 62.5);

    // A change during drain matches the same change on explicit silence. Cut
    // early for EQ, while its own filter still rings into the reverb tail.
    struct Change { sm_settings target; U cut; };
    for (const Change &change : {Change{quieter, rate/10}, Change{recut, n/2}}) {
        auto p = open(rate, initial), q = open(rate, initial), r = open(rate, initial);
        Stream end(p, 333, alternating), zeros(q, 64, planar), unchanged(r);
        for (auto *run : {&end, &zeros, &unchanged}) run->push(input);
        drainFrames(end, change.cut);
        zeros.push(PCM(2*change.cut));
        CHECK(sm_update_settings(end.m, &change.target) == SM_OK);
        CHECK(sm_set_settings(zeros.m, &change.target) == SM_OK);
        drainRest(end, input.size());
        zeros.push(PCM(2*(size_t(zeros.delay)+zeros.tail-change.cut)));
        unchanged.finish();
        bounded(end.output);
        size_t changed = input.size()+2*size_t(change.cut);
        CHECK(end.output.size() >= changed+2*size_t(end.delay+n));
        CHECK(end.output.size() <= zeros.output.size());
        zeros.output.resize(end.output.size());
        same(end.output, zeros.output);
        // The change must be observable, or the comparison proves nothing.
        CHECK(!std::equal(end.output.begin()+changed,
            end.output.begin()+std::min(end.output.size(), unchanged.output.size()),
            unchanged.output.begin()+changed));
    }

    // Block size and layout change neither the bits nor the drain length.
    auto render = [&](U block, Layout layout, bool injectErrors) {
        auto p = open(rate, initial);
        Stream run(p, block, layout);
        run.push(input);
        drainFrames(run, n/2);
        CHECK(sm_update_settings(p.get(), &recut) == SM_OK);
        drainFrames(run, n/3); // the next change interrupts this ramp
        if (injectErrors) {
            auto bad = flat;
            bad.master_gain = inf;
            CHECK(sm_update_settings(p.get(), &bad) == SM_ERR_ARGUMENT);
        }
        CHECK(sm_update_settings(p.get(), &quieter) == SM_OK);
        drainRest(run, input.size());
        return run.output;
    };
    auto reference = render(4096, interleaved, false);
    same(reference, render(1, planar, true));
    same(reference, render(64, alternating, true));
    same(reference, render(333, interleaved, true));

    // After completion an update is stored, without restarting the drain.
    auto p = open(rate, initial), fresh = open(rate, quieter);
    Stream run(p);
    run.push(input);
    drainFrames(run, 1);
    CHECK(sm_set_settings(p.get(), &quieter) == SM_ERR_STATE);
    CHECK(sm_set_track_loudness(p.get(), -20, -18) == SM_ERR_STATE);
    CHECK(sm_update_settings(p.get(), &recut) == SM_OK);
    rejected(p.get());
    CHECK(sm_set_track_loudness(p.get(), -20, -18) == SM_ERR_STATE);
    drainRest(run, input.size());
    size_t finished = run.output.size();
    CHECK(sm_update_settings(p.get(), &quieter) == SM_OK);
    CHECK(run.step(nullptr, run.block) && run.output.size() == finished);
    rejected(p.get());
    CHECK(sm_reset(p.get()) == SM_OK);
    Stream again(p), clean(fresh);
    for (auto *s : {&again, &clean}) {
        s->push(input);
        s->finish();
    }
    same(clean.output, again.output);
}

// Reverse a 1 kHz boost near a waveform peak, before reaching +12 dB.
void reverseEq(U rate) {
    U n = (rate+99)/100, cut = n*29/40;
    auto s = flat;
    s.eq_db[5] = -12;
    auto p = open(rate, s);
    Stream run(p, 64, alternating);
    auto input = tone(rate, 3*n+cut, 1000);
    auto a = input.begin()+2*n, b = a+2*cut;
    run.push(PCM(input.begin(), a));
    s.eq_db[5] = 12;
    CHECK(sm_set_settings(p.get(), &s) == SM_OK);
    run.push(PCM(a, b));
    s.eq_db[5] = -12;
    CHECK(sm_set_settings(p.get(), &s) == SM_OK);
    run.push(PCM(b, input.end()));
    run.finish();
    size_t at = 2*(run.delay+n+cut);
    auto level = [&](size_t start) {
        size_t count = 2*(n/10); // one cycle
        return 10*std::log10(energy(run.output, start, start+count)/
            energy(input, start-2*run.delay, start-2*run.delay+count));
    };
    near(run.output[at], run.output[at-2], 0.003);
    near(level(at), 5, 2);
    near(level(at+2*(n/2)), -4, 2);
    near(level(at+2*(3*n/2)), -12, 0.5);
}

void tails() {
    float worst = 0;
    for (U rate : rates) {
        const PCM impulse = {0.5f, 0};
        same(audio(rate, flat, impulse), impulse);
        auto wet = flat;
        wet.reverb_mix = 1;
        auto p = open(rate, wet), q = open(rate, wet);
        Stream end(p, 333, alternating), zeros(q);
        end.push(impulse);
        end.finish();
        zeros.push(impulse);
        zeros.push(PCM(2*(zeros.delay+4*rate)));
        bounded(zeros.output);
        CHECK(end.output.size() <= zeros.output.size());
        CHECK(std::equal(end.output.begin(), end.output.end(), zeros.output.begin()));
        float omitted = 0;
        for (size_t i = end.output.size(); i < zeros.output.size(); ++i)
            omitted = std::max(omitted, std::abs(zeros.output[i]));
        std::printf("%u Hz drained=%zu omitted peak=%g\n", rate, end.output.size()/2-1, omitted);
        worst = std::max(worst, omitted);
    }
    CHECK(worst <= 1e-5f);
}

void sound() {
    tails();
    for (U rate : rates) {
        loudness(rate);
        metering(rate);
        gain(rate);
        reverseEq(rate);
        transitions(rate);
        drainUpdates(rate);
        PCM impulse = {0.2f, -0.1f, 0, 0, -0.25f, 0.3f};
        for (float width : {0.f, 1.f, 2.f}) {
            auto s = flat;
            s.width = width;
            auto y = audio(rate, s, impulse);
            for (size_t i = 0; i < impulse.size(); i += 2) {
                float mid = (impulse[i]+impulse[i+1])/2, side = (impulse[i]-impulse[i+1])/2;
                near(y[i], mid+side*width);
                near(y[i+1], mid-side*width);
            }
        }
        auto wet = flat;
        wet.reverb_mix = 1;
        auto tail = audio(rate, wet, {0.5f, 0});
        CHECK(energy(tail, 2, tail.size()) + energy(tail, 3, tail.size()) > 1e-9);
        auto phones = flat;
        phones.crossfeed = 1;
        auto left = tone(rate, rate/10, 150);
        auto mixed = audio(rate, phones, left);
        CHECK(energy(mixed, 1, left.size()) > 1e-5);
        for (float &x : left) x *= 64;
        phones.master_gain = 1.f/64;
        auto attenuated = audio(rate, phones, left);
        for (size_t i = 0; i < left.size(); ++i) near(attenuated[i], mixed[i]);

        for (U band = 0; band < 10; ++band) {
            auto input = tone(rate, rate/2, 31.25*(1u << band));
            for (float db : {-6.f, 6.f}) {
                auto eq = flat;
                eq.eq_db[band] = db;
                auto filtered = audio(rate, eq, input);
                size_t start = input.size()/2;
                double ratio = energy(filtered, start, input.size())/energy(input, start, input.size());
                near(float(10*std::log10(ratio)), db, 0.5);
            }
        }
        auto quiet = flat;
        quiet.master_gain = 1.f/32;
        auto huge = std::numeric_limits<float>::max();
        PCM bad = {nanSample, inf, -inf, huge, -huge, 17, -17, 0.5f};
        PCM safe = {0, 0, 0, 16, -16, 16, -16, 0.5f};
        auto clean = audio(rate, quiet, bad);
        for (size_t i = 0; i < safe.size(); ++i) near(clean[i], safe[i]/32);
        auto stress = effects();
        stress.master_gain = stress.width = 2;
        for (auto &db : stress.eq_db) db = 12;
        bad.resize(2*rate, 0.02f);
        safe.resize(2*rate, 0.02f);
        auto protectedAudio = audio(rate, stress, bad);
        same(protectedAudio, audio(rate, stress, safe));
        CHECK(energy(protectedAudio, rate, 2*rate) > 1e-6);
    }
}

sm_settings ceilingSettings(float db) {
    auto s = flat;
    s.output_ceiling_db = db;
    return s;
}

PCM squareWave(U rate, U frames, double hz = 1000, double amp = 1) {
    PCM x(2*size_t(frames));
    for (U i = 0; i < frames; ++i) {
        const uint64_t phase = uint64_t(i)*uint64_t(hz*1000)/rate % 1000;
        const float v = float(phase < 500 ? amp : -amp);
        x[2*i] = x[2*i+1] = v;
    }
    return x;
}

PCM sineWave(U rate, U frames, double hz, double amp) {
    PCM x(2*size_t(frames));
    for (U i = 0; i < frames; ++i) {
        const float v = float(amp*std::sin(6.283185307179586*hz*i/rate));
        x[2*i] = x[2*i+1] = v;
    }
    return x;
}

double peakAbs(const PCM &x, size_t begin, size_t end) {
    double highest = 0;
    for (size_t i = begin; i < end; ++i) highest = std::max(highest, double(std::abs(x[i])));
    return highest;
}

double adjacentPeak(const PCM &x, size_t frameBegin, size_t frameEnd) {
    double highest = 0;
    for (size_t f = frameBegin; f < frameEnd; ++f)
        for (U ch = 0; ch < 2; ++ch)
            highest = std::max(highest, std::abs(double(x[2*f+ch]) - x[2*(f-1)+ch]));
    return highest;
}

// Peak third difference per channel, as in clickFreeSpaces below.
double thirdDiffPeak(const PCM &x, size_t frameBegin, size_t frameEnd) {
    double highest = 0;
    for (size_t f = frameBegin; f < frameEnd; ++f)
        for (U ch = 0; ch < 2; ++ch) {
            const size_t i = 2*f + ch;
            highest = std::max(highest,
                std::abs(double(x[i]) - 3.0*x[i-2] + 3.0*x[i-4] - x[i-6]));
        }
    return highest;
}

void ceiling() {
    CHECK(SM_SETTINGS_VERSION == 2);
    CHECK(SM_LIBRARY_VERSION == 0x010400u && sm_library_version() == SM_LIBRARY_VERSION);
    CHECK(flat.output_ceiling_db == 0);
    for (U rate : rates) {
        auto a = open(rate, ceilingSettings(0)), b = open(rate, ceilingSettings(-6));
        CHECK(sm_delay_frames(a.get()) == sm_delay_frames(b.get()));
        CHECK(sm_max_tail_frames(a.get()) == sm_max_tail_frames(b.get()));
    }

    // Range: endpoints accepted, everything outside rejected (never clamped).
    auto rangeMixer = open(48000);
    for (float db : {0.0f, -0.0f, -6.0f, -1.0f}) {
        auto s = ceilingSettings(db);
        sm_mixer *out = nullptr;
        CHECK(sm_create(SM_API_VERSION, 48000, 4096, 0, &s, &out) == SM_OK && out);
        sm_destroy(out);
        CHECK(sm_set_settings(rangeMixer.get(), &s) == SM_OK);
        CHECK(sm_update_settings(rangeMixer.get(), &s) == SM_OK);
    }
    for (float db : {0.0001f, -6.0001f, nanSample, inf, -inf}) {
        auto s = ceilingSettings(db);
        sm_mixer *out = rangeMixer.get();
        CHECK(sm_create(SM_API_VERSION, 48000, 4096, 0, &s, &out) == SM_ERR_ARGUMENT && !out);
        CHECK(sm_set_settings(rangeMixer.get(), &s) == SM_ERR_ARGUMENT);
        CHECK(sm_update_settings(rangeMixer.get(), &s) == SM_ERR_ARGUMENT);
    }
    {
        auto s = ceilingSettings(-1);
        s.version = 3;
        sm_mixer *out = rangeMixer.get();
        CHECK(sm_create(SM_API_VERSION, 48000, 4096, 0, &s, &out) == SM_ERR_VERSION && !out);
        CHECK(sm_set_settings(rangeMixer.get(), &s) == SM_ERR_VERSION);
    }

    // v1 snapshot: a struct holding only the v1 fields, trailed by a poison
    // -6 dB value that must never be read (it would change the output).
    struct V1 {
        uint32_t version;
        float eq_db[10];
        float reverb_mix, width, master_gain;
        uint32_t crossfeed;
    };
    struct V1Snapshot { V1 v1; float poison; };
    static_assert(sizeof(V1Snapshot) == sizeof(sm_settings), "v1 fields plus one float");
    auto base = effects();
    V1Snapshot snap{};
    snap.v1.version = 1;
    for (int i = 0; i < 10; ++i) snap.v1.eq_db[i] = base.eq_db[i];
    snap.v1.reverb_mix = base.reverb_mix;
    snap.v1.width = base.width;
    snap.v1.master_gain = base.master_gain;
    snap.v1.crossfeed = base.crossfeed;
    snap.poison = -6.0f;
    const auto *v1ptr = reinterpret_cast<const sm_settings*>(&snap);
    PCM probe(2*8192);
    for (size_t i = 0; i < probe.size(); ++i)
        probe[i] = float(std::sin(0.01*double(i)))*0.75f;
    auto renderV1 = [&] {
        sm_mixer *p = nullptr;
        CHECK(sm_create(SM_API_VERSION, 48000, 4096, 0, v1ptr, &p) == SM_OK && p);
        Mixer holder(p, sm_destroy);
        Stream run(holder);
        run.push(probe);
        run.finish();
        return run.output;
    };
    auto renderV2 = [&] {
        auto p = open(48000, base);
        Stream run(p);
        run.push(probe);
        run.finish();
        return run.output;
    };
    same(renderV2(), renderV1());
    {
        auto p = open(48000);
        CHECK(sm_set_settings(p.get(), v1ptr) == SM_OK);
        CHECK(sm_reset(p.get()) == SM_OK);
        Stream run(p);
        run.push(probe);
        run.finish();
        same(renderV2(), run.output);
    }

    // Ceiling guard: full-scale 1 kHz square at -1 dBFS.
    const double bound = std::pow(10.0, -1.0/20);
    for (U rate : rates) {
        const auto out = audio(rate, ceilingSettings(-1), squareWave(rate, rate));
        for (float sample : out) CHECK(std::abs(sample) <= bound + 1e-6);
        const Meter meter = openMeter(rate);
        CHECK(sm_meter_add(meter.get(), out.data(), U(out.size()/2)) == SM_OK);
        const Reading reading = readMeter(meter);
        std::printf("%u Hz ceiling -1 square true peak %.4f dBTP\n", rate, reading.truePeak);
        CHECK(reading.truePeak <= -0.9f);
        // Quarter-rate sine: samples peak at -3.01 dBFS, the waveform at
        // 0 dBTP, so this isolates the true-peak detector from sample gain.
        {
            PCM quarter(2*size_t(rate));
            for (U i = 0; i < rate; ++i) {
                const float v = float(std::sin(1.5707963267948966*(i%4) + 0.7853981633974483));
                quarter[2*i] = quarter[2*i+1] = v;
            }
            const auto qout = audio(rate, ceilingSettings(-1), quarter);
            const Meter qmeter = openMeter(rate);
            CHECK(sm_meter_add(qmeter.get(), qout.data(), U(qout.size()/2)) == SM_OK);
            const Reading qreading = readMeter(qmeter);
            std::printf("%u Hz ceiling -1 quarter-sine true peak %.4f dBTP\n", rate, qreading.truePeak);
            CHECK(qreading.truePeak <= -0.9f);
        }
        // Below the ceiling nothing is compressed.
        const auto quiet = audio(rate, ceilingSettings(-1), PCM(2*size_t(rate/2), 0.1f));
        const size_t mid = quiet.size()/2;
        near(quiet[mid], 0.1, 0.001);
        near(quiet[mid+1], 0.1, 0.001);
    }

    // Ceiling-level accuracy: a full-scale sine at ceiling -1 dBFS
    // must land at the ceiling, not double-compressed ~1 dB below it
    // (the previous absolute-gain detector measured -1.99 dBFS here).
    for (U rate : rates) {
        const auto out = audio(rate, ceilingSettings(-1), sineWave(rate, rate, 1000, 1));
        const double peakDb = 20*std::log10(peakAbs(out, 0, out.size()));
        std::printf("%u Hz ceiling -1 sine peak %.4f dBFS\n", rate, peakDb);
        CHECK(peakDb >= -1.2 && peakDb <= -0.9);
    }

    // A signal below the ceiling (sample and true peaks) must pass
    // bit-identically at ceiling -1 and at ceiling 0: no overshoot,
    // no detector gain.
    for (U rate : rates) {
        const auto quietSine = sineWave(rate, rate, 1000, std::pow(10.0, -10.0/20));
        same(audio(rate, ceilingSettings(-1), quietSine),
             audio(rate, ceilingSettings(0), quietSine));
        PCM multi(2*size_t(rate));
        const double freqs[4] = {440, 1244, 3400, 7000};
        const double phases[4] = {0, 0.7, 1.3, 2.1};
        for (U i = 0; i < rate; ++i) {
            double v = 0;
            for (int k = 0; k < 4; ++k)
                v += 0.25*std::sin(6.283185307179586*freqs[k]*i/rate + phases[k]);
            multi[2*i] = multi[2*i+1] = float(v);
        }
        const double scale = std::pow(10.0, -10.0/20)/peakAbs(multi, 0, multi.size());
        for (auto &sample : multi) sample = float(sample*scale);
        same(audio(rate, ceilingSettings(-1), multi),
             audio(rate, ceilingSettings(0), multi));
    }

    // Chunking, layout and reset must not change a bit with the detector on.
    {
        auto settings = effects();
        settings.output_ceiling_db = -1;
        PCM signal(2*8192);
        const auto square = squareWave(48000, 8192);
        const auto sine = sineWave(48000, 8192, 1000, 1);
        for (size_t i = 0; i < signal.size(); ++i) signal[i] = i%2 ? sine[i] : square[i];
        auto render = [&](U block, Layout layout, bool dirty) {
            auto p = open(48000, settings);
            if (dirty) {
                Stream d(p, 64);
                d.push(PCM(200, 2.0f));
                CHECK(sm_reset(p.get()) == SM_OK);
            }
            Stream run(p, block, layout);
            run.push(signal);
            run.finish();
            return run.output;
        };
        const PCM reference = render(4096, interleaved, false);
        same(reference, render(1, planar, false));
        same(reference, render(333, alternating, false));
        same(reference, render(4096, interleaved, true));
    }

    // Switching -6 <-> 0 during playback: reaches the new ceiling within
    // 50 ms with no click. The click check uses the third-difference metric
    // of clickFreeSpaces (a raw adjacent-difference limit would flag the
    // legitimate amplitude rise itself); the falling direction also checks
    // the literal adjacent-difference bound.
    for (float from : {-6.0f, 0.0f}) {
        const float to = from == -6.0f ? 0.0f : -6.0f;
        auto p = open(48000, ceilingSettings(from));
        Stream run(p, 333, alternating);
        const U sw = 48000;
        const auto input = sineWave(48000, 2*sw, 200, 1);
        run.push(PCM(input.begin(), input.begin()+2*sw));
        const size_t at = run.output.size()/2;
        CHECK(at == sw);
        const double beforeClick = thirdDiffPeak(run.output, at-4800, at);
        const double beforeAdj = adjacentPeak(run.output, at-4800, at);
        const double levelBefore = peakAbs(run.output, 2*(at-4800), 2*at);
        auto target = ceilingSettings(to);
        CHECK(sm_set_settings(p.get(), &target) == SM_OK);
        run.push(PCM(input.begin()+2*sw, input.end()));
        run.finish();
        const double fade = (48000*20 + 999)/1000;
        const double levelAfter = peakAbs(run.output, 2*(at+24000), 2*(at+28800));
        const double level = std::max(levelBefore, levelAfter);
        const double switchedClick = thirdDiffPeak(run.output, at-480, at+2880);
        std::printf("ceiling %g -> %g click %.6g (before %.6g, allowance %.6g)\n",
            from, to, switchedClick, beforeClick, 8*level/fade);
        CHECK(switchedClick <= beforeClick + 8*level/fade);
        if (to < from) {
            const double switchedAdj = adjacentPeak(run.output, at+1, at+2400);
            CHECK(switchedAdj <= beforeAdj + 1e-9);
        }
        const double peak50 = peakAbs(run.output, 2*(at+1920), 2*(at+2400));
        std::printf("ceiling %g -> %g peak40-50ms %.6f levelAfter %.6f\n", from, to, peak50, levelAfter);
        // Falling: the new bound holds within 50 ms (attack is fast).
        // Rising: the 20 ms ceiling ramp itself completes in that window
        // and the bound holds throughout, but the main limiter's 50 ms
        // release brings the level fully back only later (levelAfter).
        if (to < 0) CHECK(peak50 <= std::pow(10.0, to/20) + 1e-6);
        else {
            CHECK(peak50 <= 1.0 + 1e-6 && peak50 >= levelBefore);
            CHECK(levelAfter >= 0.99);
        }
    }
}

// Reverb space contract, from docs/API.md and the public header only.
struct Preset { U id; float room, decay, mix; };
constexpr Preset presets[] = {
    {SM_REVERB_SMALL_ROOM, 30, 0.51f, 0.37f}, {SM_REVERB_CHAMBER_HALL, 60, 1.2f, 0.38f},
    {SM_REVERB_MEDIUM_HALL, 70, 1.98f, 0.41f}, {SM_REVERB_LARGE_HALL, 80, 3.0f, 0.44f}};

sm_reverb_space space(float room, float decay) { return {SM_REVERB_VERSION, room, decay}; }
sm_reverb_space space(const Preset &p) { return space(p.room, p.decay); }

void useSpace(sm_mixer *m, const sm_reverb_space &s) {
    CHECK(sm_set_reverb_space(m, &s) == SM_OK);
}

// A space set before sm_reset applies from the first frame.
Mixer openSpace(U rate, const sm_settings &s, const sm_reverb_space &room) {
    auto p = open(rate, s);
    useSpace(p.get(), room);
    CHECK(sm_reset(p.get()) == SM_OK);
    return p;
}

sm_settings wetOnly() {
    auto s = flat;
    s.reverb_mix = 1;
    return s;
}

void presetTable() {
    CHECK(SM_REVERB_VERSION == 1);
    CHECK(SM_REVERB_SMALL_ROOM == 0 && SM_REVERB_CHAMBER_HALL == 1);
    CHECK(SM_REVERB_MEDIUM_HALL == 2 && SM_REVERB_LARGE_HALL == 3);
    const sm_reverb_space initial = SM_REVERB_SPACE_DEFAULT;
    CHECK(initial.version == 1 && initial.room_ms == 80 && initial.decay_s == 3);
    for (const Preset &preset : presets) {
        auto s = space(0, 0);
        s.version = 0;
        float mix = -1;
        CHECK(sm_reverb_preset(preset.id, &s, &mix) == SM_OK);
        CHECK(s.version == SM_REVERB_VERSION && s.room_ms == preset.room);
        CHECK(s.decay_s == preset.decay && mix == preset.mix);
    }
    sm_reverb_space s = {7, 8, 9};
    float mix = 10;
    for (U id : {4u, UINT32_MAX})
        CHECK(sm_reverb_preset(id, &s, &mix) == SM_ERR_ARGUMENT);
    CHECK(sm_reverb_preset(0, nullptr, &mix) == SM_ERR_ARGUMENT);
    CHECK(sm_reverb_preset(0, &s, nullptr) == SM_ERR_ARGUMENT);
    CHECK(sm_reverb_preset(0, nullptr, nullptr) == SM_ERR_ARGUMENT);
    CHECK(s.version == 7 && s.room_ms == 8 && s.decay_s == 9 && mix == 10);
}

void spaceErrors() {
    const auto good = space(60, 1.2f);
    for (U bypass : {0u, 1u}) {
        auto p = open(48000, wetOnly(), bypass);
        auto m = p.get();
        for (bool draining : {false, true}) {
            Stream run(p, 64);
            if (draining) {
                run.push(PCM(2*64, 0.1f));
                run.step(nullptr, 1);
                rejected(m);
            }
            auto stale = space(nanSample, nanSample);
            CHECK(sm_set_reverb_space(nullptr, &good) == SM_ERR_ARGUMENT);
            CHECK(sm_set_reverb_space(nullptr, &stale) == SM_ERR_ARGUMENT);
            CHECK(sm_set_reverb_space(nullptr, nullptr) == SM_ERR_ARGUMENT);
            CHECK(sm_set_reverb_space(m, nullptr) == SM_ERR_ARGUMENT);
            for (U version : {0u, 2u, UINT32_MAX}) {
                stale.version = version;
                CHECK(sm_set_reverb_space(m, &stale) == SM_ERR_VERSION);
                auto valid = good;
                valid.version = version;
                CHECK(sm_set_reverb_space(m, &valid) == SM_ERR_VERSION);
            }
            for (bool size : {true, false}) {
                auto s = good;
                float &field = size ? s.room_ms : s.decay_s;
                const float low = size ? 10.f : 0.3f, high = size ? 200.f : 4.f;
                for (float x : {nanSample, inf, -inf, std::nextafter(low, -inf),
                                std::nextafter(high, inf)}) {
                    field = x;
                    CHECK(sm_set_reverb_space(m, &s) == SM_ERR_ARGUMENT);
                }
                for (float x : {low, high}) {
                    field = x;
                    useSpace(m, s);
                }
            }
            CHECK(sm_reset(m) == SM_OK);
        }
    }
}

// Rejected calls leave the sound, the drain length and the accepted space alone.
void rejectedSpaces(U rate) {
    const auto input = tone(rate, rate/10);
    auto render = [&](bool poke) {
        auto p = openSpace(rate, wetOnly(), space(presets[2]));
        auto m = p.get();
        auto reject = [&] {
            if (!poke) return;
            // Each carries a very different size or decay next to the bad value.
            for (auto s : {space(10, nanSample), space(10, 5), space(201, 0.3f),
                           space(nanSample, 0.3f)})
                CHECK(sm_set_reverb_space(m, &s) == SM_ERR_ARGUMENT);
            auto stale = space(10, 0.3f);
            stale.version = 2;
            CHECK(sm_set_reverb_space(m, &stale) == SM_ERR_VERSION);
            CHECK(sm_set_reverb_space(m, nullptr) == SM_ERR_ARGUMENT);
            CHECK(sm_set_reverb_space(nullptr, &stale) == SM_ERR_ARGUMENT);
        };
        Stream run(p, 333, alternating);
        reject();
        run.push(input);
        reject();
        run.push(input);
        drainFrames(run, rate/100);
        reject();
        drainRest(run, 2*input.size());
        reject();
        CHECK(sm_reset(m) == SM_OK);
        Stream again(p);
        again.push(input);
        again.finish();
        run.output.insert(run.output.end(), again.output.begin(), again.output.end());
        return run.output;
    };
    same(render(false), render(true));
}

// With reverb_mix 0 no space is audible; full bypass accepts and ignores it.
void silentSpaces(U rate) {
    auto dry = effects();
    dry.reverb_mix = 0;
    const auto input = tone(rate, rate/10);
    for (U bypass : {0u, 1u}) {
        auto render = [&](bool change) {
            auto p = open(rate, dry, bypass);
            Stream run(p, 333, alternating);
            auto pick = [&](float room, float decay) {
                if (change) useSpace(p.get(), space(room, decay));
            };
            pick(10, 0.3f);
            run.push(input);
            pick(200, 4);
            run.push(PCM(input.begin(), input.begin()+2*(rate/200)));
            pick(30, 0.51f);
            run.push(input);
            const size_t start = run.output.size();
            if (!bypass) drainFrames(run, rate/1000);
            pick(200, 4);
            drainRest(run, start);
            return run.output;
        };
        same(render(false), render(true));
    }
}

// sm_reset at any moment equals a new instance given the last accepted space.
void resetSpaces(U rate) {
    const auto a = space(presets[0]), b = space(200, 1.2f), c = space(10, 0.3f);
    const auto input = tone(rate, rate/20);
    auto render = [&](const Mixer &p) {
        Stream run(p, 333, alternating);
        run.push(input);
        run.finish();
        return run.output;
    };
    const PCM fromB = render(openSpace(rate, effects(), b));
    const PCM fromC = render(openSpace(rate, effects(), c));
    CHECK(fromB != fromC && fromB != render(open(rate, effects())));
    const PCM fade(input.begin(), input.begin()+2*(rate/200)); // 5 ms of a 20 ms fade
    enum Moment { steady, fading, changedAgain, draining };
    for (Moment moment : {steady, fading, changedAgain, draining}) {
        auto p = openSpace(rate, effects(), a);
        Stream dirty(p, 64);
        dirty.push(input);
        if (moment == draining) drainFrames(dirty, rate/200);
        useSpace(p.get(), b);
        if (moment == steady) dirty.push(input);
        if (moment == fading || moment == changedAgain) dirty.push(fade);
        if (moment == draining) drainFrames(dirty, rate/200);
        if (moment == changedAgain) {
            useSpace(p.get(), c);
            dirty.push(fade);
        }
        CHECK(sm_reset(p.get()) == SM_OK);
        same(moment == changedAgain ? fromC : fromB, render(p));
    }
}

void chunkedSpaces(U rate) {
    const auto input = tone(rate, rate/20);
    const PCM brief(input.begin(), input.begin()+2*(rate/200));
    auto render = [&](U block, Layout layout) {
        auto p = openSpace(rate, effects(), space(presets[0]));
        Stream run(p, block, layout);
        run.push(input);
        useSpace(p.get(), space(presets[3]));
        run.push(brief);
        useSpace(p.get(), space(200, 0.3f)); // waits for the running fade
        run.push(brief);
        useSpace(p.get(), space(10, 0.3f));
        run.push(input);
        const size_t start = run.output.size();
        drainFrames(run, rate/200);
        useSpace(p.get(), space(200, 1.2f));
        drainFrames(run, rate/200);
        useSpace(p.get(), space(presets[1]));
        drainFrames(run, rate/50);
        useSpace(p.get(), space(120, 0.6f));
        drainRest(run, start);
        return run.output;
    };
    const PCM reference = render(4096, interleaved);
    same(reference, render(1, planar));
    same(reference, render(64, alternating));
    same(reference, render(333, interleaved));
}

float peakFrom(const PCM &x, size_t begin) {
    float highest = 0;
    for (size_t i = begin; i < x.size(); ++i) highest = std::max(highest, std::abs(x[i]));
    return highest;
}

// Same method and threshold as tails(), per space. A finished drain stays finished.
void spaceTails(U rate) {
    const PCM impulse = {0.5f, 0};
    const sm_reverb_space spaces[] = {space(presets[0]), space(presets[1]), space(presets[2]),
        space(presets[3]), space(10, 0.3f), space(10, 4), space(200, 0.3f), space(200, 4)};
    for (const auto &room : spaces) {
        auto p = openSpace(rate, wetOnly(), room), q = openSpace(rate, wetOnly(), room);
        Stream end(p, 333, alternating), zeros(q);
        end.push(impulse);
        end.finish();
        const size_t limit = size_t(end.delay)+end.tail;
        zeros.push(impulse);
        zeros.push(PCM(2*(limit+rate))); // past the hard limit, to see what it cuts
        bounded(zeros.output);
        CHECK(end.output.size() <= zeros.output.size());
        CHECK(std::equal(end.output.begin(), end.output.end(), zeros.output.begin()));
        const size_t drained = end.output.size()/2-1;
        const float omitted = peakFrom(zeros.output, end.output.size());
        std::printf("%u Hz space %g/%g drained=%zu %s peak=%g\n", rate, room.room_ms, room.decay_s,
            drained, drained == limit ? "at D+T, residual" : "omitted", omitted);
        CHECK(drained <= limit);
        if (drained < limit) CHECK(omitted <= 1e-5f);

        const size_t finished = end.output.size();
        for (const Preset &preset : presets) {
            useSpace(p.get(), space(preset));
            CHECK(end.step(nullptr, end.block) && end.output.size() == finished);
        }
        useSpace(p.get(), space(200, 4));
        CHECK(end.step(nullptr, end.block) && end.output.size() == finished);
    }
}

// Moving to a larger space during drain re-reads older, louder echoes after a
// longer gap. The running quiet countdown must cover it. Explicit silence with
// the same change is the reference.
void grownTails(U rate) {
    const PCM impulse = {0.5f, 0};
    const auto small = space(10, 0.3f), large = space(200, 4);
    size_t unchanged; // only places the changes near the end of the small drain
    {
        auto p = openSpace(rate, wetOnly(), small);
        Stream run(p);
        run.push(impulse);
        run.finish();
        unchanged = run.output.size()/2-1;
    }
    float worst = 0;
    for (U early : {1u, rate/200, rate/100, rate/50, rate/20, rate/10}) {
        const U cut = U(unchanged)-early;
        auto p = openSpace(rate, wetOnly(), small), q = openSpace(rate, wetOnly(), small);
        Stream end(p, 333, alternating), zeros(q);
        end.push(impulse);
        drainFrames(end, cut);
        useSpace(p.get(), large);
        drainRest(end, 2);
        const size_t limit = size_t(end.delay)+end.tail;
        zeros.push(impulse);
        zeros.push(PCM(2*size_t(cut)));
        useSpace(q.get(), large);
        zeros.push(PCM(2*(limit+rate-cut)));
        CHECK(end.output.size() <= zeros.output.size());
        CHECK(std::equal(end.output.begin(), end.output.end(), zeros.output.begin()));
        if (end.output.size()/2-1 < limit)
            worst = std::max(worst, peakFrom(zeros.output, end.output.size()));
    }
    std::printf("%u Hz grown space omitted peak=%g\n", rate, worst);
    CHECK(worst <= 1e-5f);
}

// A different space moves the read points of the delay lines, so older and
// louder echoes can return after the quiet countdown has run out. The window is
// counted again from the change. Explicit silence with the same change is the
// reference. A drain that already finished stays finished.
void changedTails(U rate) {
    struct Move { float room, decay, toRoom, toDecay; };
    const Move moves[] = {{10, 0.3f, 200, 4}, {30, 0.51f, 200, 4}, {10, 0.3f, 80, 3}};
    // When the space changes: after the silence, just before draining; after the
    // silence, early in the drain; or after that much of the drain itself.
    enum Moment { processing, drainStart, drainLater };
    const PCM impulse = {0.5f, 0};
    float worst = 0;
    for (const Move &move : moves)
        for (double seconds : {0.1, 0.2, 0.3, 0.4, 0.525, 0.8})
            for (Moment moment : {processing, drainStart, drainLater}) {
                const auto from = space(move.room, move.decay);
                const auto to = space(move.toRoom, move.toDecay);
                auto p = openSpace(rate, wetOnly(), from), q = openSpace(rate, wetOnly(), from);
                Stream end(p, 333, alternating), zeros(q);
                const U silence = U(std::lround(seconds*rate));
                end.push(impulse);
                zeros.push(impulse);
                if (moment != drainLater) {
                    end.push(PCM(2*size_t(silence)));
                    zeros.push(PCM(2*size_t(silence)));
                }
                const size_t start = end.output.size();
                const U drain = moment == processing ? 0 :
                                moment == drainStart ? end.delay/2 : silence;
                bool finished = false;
                for (U left = drain, n; left && !finished; left -= n) {
                    n = std::min(end.block, left);
                    finished = end.step(nullptr, n);
                }
                const size_t drainedBefore = end.output.size();
                useSpace(p.get(), to);
                if (finished) {
                    CHECK(end.step(nullptr, end.block) && end.output.size() == drainedBefore);
                    continue;
                }
                drainRest(end, start);
                const size_t limit = size_t(end.delay)+end.tail;
                zeros.push(PCM(2*size_t(drain)));
                useSpace(q.get(), to);
                zeros.push(PCM(2*(limit+rate-drain)));
                CHECK(end.output.size() <= zeros.output.size());
                CHECK(std::equal(end.output.begin(), end.output.end(), zeros.output.begin()));
                if ((end.output.size()-start)/2 == limit) continue; // the hard limit cuts here
                const float omitted = peakFrom(zeros.output, end.output.size());
                if (omitted > 1e-5f)
                    std::printf("%u Hz %g/%g -> %g/%g silence %g s moment %d: "
                        "drained=%zu omitted peak=%g\n", rate, move.room, move.decay,
                        move.toRoom, move.toDecay, seconds, int(moment),
                        (end.output.size()-start)/2, omitted);
                worst = std::max(worst, omitted);
            }
    std::printf("%u Hz changed space omitted peak=%g\n", rate, worst);
    CHECK(worst <= 1e-5f);
}

// Repeating the accepted space changes nothing: not one bit and not one frame.
void repeatedSpaces(U rate) {
    const auto input = tone(rate, rate/10);
    const sm_reverb_space spaces[] = {space(presets[0]), space(10, 0.3f), space(200, 4)};
    for (const auto &room : spaces) {
        auto render = [&](bool repeat) {
            // Start large, so the kept window can be longer than this space needs.
            auto p = openSpace(rate, wetOnly(), space(200, 1.2f));
            Stream run(p, 64, alternating);
            run.push(input);
            useSpace(p.get(), room);
            auto again = [&] { if (repeat) useSpace(p.get(), room); };
            for (U i = 0; i < rate/5/run.block; ++i) {
                again();
                run.push(PCM(2*size_t(run.block)));
            }
            const size_t start = run.output.size();
            bool done;
            do {
                again();
                done = run.step(nullptr, run.block);
                CHECK((run.output.size()-start)/2 <= size_t(run.delay)+run.tail);
            } while (!done);
            const size_t finished = run.output.size();
            again();
            CHECK(run.step(nullptr, run.block) && run.output.size() == finished);
            return run.output;
        };
        same(render(false), render(true));
    }
}

// Schroeder backward integration with a T30 line fit (-5 to -35 dB), as in ISO 3382.
double decayTime(U rate, const PCM &x) {
    std::vector<double> remaining(x.size()/2);
    double sum = 0;
    for (size_t i = remaining.size(); i--;) {
        sum += double(x[2*i])*x[2*i] + double(x[2*i+1])*x[2*i+1];
        remaining[i] = sum;
    }
    CHECK(sum > 0);
    double n = 0, st = 0, sy = 0, stt = 0, sty = 0;
    bool reached = false;
    for (size_t i = 0; i < remaining.size(); ++i) {
        const double db = 10*std::log10(remaining[i]/sum), t = double(i)/rate;
        if (db > -5) continue;
        if (db < -35) { reached = true; break; }
        n += 1; st += t; sy += db; stt += t*t; sty += t*db;
    }
    CHECK(reached && n > 1);
    return -60*(n*stt - st*st)/(n*sty - st*sy);
}

void customDecay(U rate) {
    double previous = 0;
    for (float nominal : {0.6f, 1.2f, 2.4f}) {
        auto p = openSpace(rate, wetOnly(), space(60, nominal));
        Stream run(p);
        run.push({0.5f, 0});
        run.push(PCM(2*size_t(rate*(2*nominal+0.5))));
        const double measured = decayTime(rate, run.output);
        std::printf("%u Hz decay %g measured %.3f s (%.2f)\n", rate, nominal, measured,
            measured/nominal);
        CHECK(measured > previous);
        CHECK(measured >= 0.75*nominal && measured <= 1.1*nominal);
        previous = measured;
    }
}

// Peak third difference. Its gain |2 sin(pi f/fs)|^3 is below -80 dB for the
// 200 Hz programme (under 2e-5) but -12 dB or more from 5 kHz up, so what is
// left is the high frequency burst of a click.
double clickPeak(const PCM &x, size_t begin, size_t end) {
    double highest = 0;
    for (size_t i = begin; i < end; ++i)
        highest = std::max(highest,
            std::abs(double(x.at(i)) - 3.0*x.at(i-2) + 3.0*x.at(i-4) - x.at(i-6)));
    return highest;
}

void clickFreeSpaces(U rate) {
    const U warm = rate, window = rate*60/1000, fade = rate/50;
    const auto input = tone(rate, warm+window, 200);
    const auto split = input.begin()+2*size_t(warm);
    const PCM head(input.begin(), split), rest(split, input.end());
    std::vector<PCM> steady;
    for (const Preset &preset : presets) {
        auto p = openSpace(rate, wetOnly(), space(preset));
        Stream run(p);
        run.push(input);
        steady.push_back(run.output);
    }
    const size_t at = 2*size_t(warm), end = at+2*size_t(window), before = at-2*size_t(rate/10);
    double worst = 0, weakest = std::numeric_limits<double>::infinity();
    for (U from = 0; from < 4; ++from) for (U to = 0; to < 4; ++to) {
        if (from == to) continue;
        auto p = openSpace(rate, wetOnly(), space(presets[from]));
        Stream run(p, 333, alternating);
        run.push(head);
        useSpace(p.get(), space(presets[to]));
        run.push(rest);
        double level = 0;
        for (size_t i = before; i < at; ++i)
            level = std::max({level, std::abs(double(steady[from][i])),
                              std::abs(double(steady[to][i]))});
        // A linear crossfade over N samples between outputs within +-A bends the
        // slope by at most 2A/N at each end. The fade runs inside a feedback
        // network with several delay stages, so allow four times that.
        const double limit = clickPeak(steady[from], before, at) + 8*level/fade;
        const double switched = clickPeak(run.output, at, end);
        // Control: the same two steady outputs joined with no fade at all.
        PCM jump = steady[from];
        std::copy(steady[to].begin()+at, steady[to].end(), jump.begin()+at);
        const double jumped = clickPeak(jump, at, end);
        worst = std::max(worst, switched/limit);
        weakest = std::min(weakest, jumped/limit);
        CHECK(switched <= limit);
        CHECK(jumped > limit);
    }
    std::printf("%u Hz space switch / limit %.3g, hard cut / limit %.3g\n", rate, worst, weakest);
}

void reverb() {
    presetTable();
    spaceErrors();
    for (U rate : rates) {
        rejectedSpaces(rate);
        silentSpaces(rate);
        resetSpaces(rate);
        chunkedSpaces(rate);
        spaceTails(rate);
        grownTails(rate);
        changedTails(rate);
        repeatedSpaces(rate);
        customDecay(rate);
        clickFreeSpaces(rate);
    }
}
} // namespace

int main(int argc, char **argv) {
    CHECK(argc == 2);
    if (!std::strcmp(argv[1], "errors")) errors();
    else if (!std::strcmp(argv[1], "bypass")) bypass();
    else if (!std::strcmp(argv[1], "streaming")) streaming();
    else if (!std::strcmp(argv[1], "sound")) sound();
    else if (!std::strcmp(argv[1], "reverb")) reverb();
    else if (!std::strcmp(argv[1], "ceiling")) ceiling();
    else return 2;
}
