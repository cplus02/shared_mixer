// Randomized, reproducible C API v1 sequences. Expected results come from
// docs/API.md and include/shared_mixer.h. Usage: sm_fuzz [seeds] [first_seed]
#include <shared_mixer.h>

#include <algorithm>
#include <cfloat>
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
constexpr float inf = std::numeric_limits<float>::infinity();
constexpr float nanValue = std::numeric_limits<float>::quiet_NaN();
constexpr U maxCapacity = 4096;
constexpr float guard = 99;

unsigned long long currentSeed;
size_t currentStep;

#define CHECK(expr, why) do { if (!(expr)) { \
    std::fprintf(stderr, "sm_fuzz: seed %llu step %zu: %s [%s] (line %d)\n", \
        currentSeed, currentStep, why, #expr, __LINE__); \
    std::exit(1); } } while (false)

// splitmix64: the same sequence on every platform.
struct Rng {
    uint64_t state;
    uint64_t next() {
        uint64_t z = (state += 0x9e3779b97f4a7c15u);
        z = (z ^ (z >> 30))*0xbf58476d1ce4e5b9u;
        z = (z ^ (z >> 27))*0x94d049bb133111ebu;
        return z ^ (z >> 31);
    }
    U below(U n) { return U(next() % n); }
    U between(U low, U high) { return low + below(high - low + 1); }
    bool one(U n) { return !below(n); }
    float range(float low, float high) {
        return low + (high - low)*(float(next() >> 40)/16777216.f);
    }
};

float fromBits(uint32_t bits) {
    float x;
    std::memcpy(&x, &bits, sizeof x);
    return x;
}

float special(Rng &r) {
    const U sign = r.below(2) << 31;
    switch (r.below(6)) {
    case 0: return fromBits(sign | 0x7f800000u | r.between(1, 0x7fffff)); // NaN payloads
    case 1: return fromBits(sign | 0x7f800000u); // infinities
    case 2: return fromBits(sign | 0x7f7fffffu); // +/-FLT_MAX
    case 3: return fromBits(sign); // signed zeros
    case 4: return fromBits(sign | r.between(1, 0x7fffff)); // subnormals
    default: return (sign ? -1.f : 1.f)*r.range(1, 100);
    }
}

PCM audio(Rng &r, U frames) {
    const float amplitude = r.one(8) ? 0 : r.range(0.01f, 0.8f);
    PCM x(2*size_t(frames));
    for (float &sample : x) sample = r.one(256) ? special(r) : amplitude*r.range(-1, 1);
    return x;
}

float field(Rng &r, float low, float high, float standard) {
    switch (r.below(8)) {
    case 0: return low;
    case 1: return high;
    case 2:
    case 3: return standard;
    default: return r.range(low, high);
    }
}

sm_settings validSettings(Rng &r) {
    sm_settings s = SM_SETTINGS_DEFAULT;
    if (r.one(8)) return s;
    for (float &db : s.eq_db) db = field(r, -12, 12, 0);
    s.reverb_mix = field(r, 0, 1, 0);
    s.width = field(r, 0, 2, 1);
    s.master_gain = field(r, 0, 2, 1);
    s.crossfeed = r.below(2);
    s.output_ceiling_db = field(r, -6, 0, 0);
    return s;
}

// About half presets, the rest custom, endpoints included.
sm_reverb_space validSpace(Rng &r) {
    sm_reverb_space s = SM_REVERB_SPACE_DEFAULT;
    if (r.one(2)) {
        float mix;
        CHECK(sm_reverb_preset(r.below(4), &s, &mix) == SM_OK, "preset status");
    } else {
        s.room_ms = field(r, 10, 200, 80);
        s.decay_s = field(r, 0.3f, 4, 3);
    }
    return s;
}

float outside(Rng &r, float low, float high) {
    switch (r.below(7)) {
    case 0: return nanValue;
    case 1: return inf;
    case 2: return -inf;
    case 3: return std::nextafter(low, -inf);
    case 4: return std::nextafter(high, inf);
    case 5: return -FLT_MAX;
    default: return FLT_MAX;
    }
}

enum Kind { process, settings, badSettings, loudness, badLoudness, space, badSpace, reset,
    drainPart, drainUpdate, drainSpace, drainAll };

struct Event {
    Kind kind;
    PCM input{};
    sm_settings snapshot = SM_SETTINGS_DEFAULT;
    bool null = false;
    float measured = 0, target = -18;
    sm_status expected = SM_OK;
    sm_reverb_space room = SM_REVERB_SPACE_DEFAULT; // space, badSpace, drainSpace
    U frames = 0; // drainPart, drainUpdate, drainSpace: frames to drain first
    bool update = false; // settings, badSettings: A uses sm_update_settings
};

void validLoudness(Rng &r, float &measured, float &target) {
    measured = r.one(5) ? -inf : field(r, -70, 60, -23);
    target = field(r, -36, -10, -18);
}

Event makeEvent(Rng &r, Kind kind, U maxProcess) {
    Event e{kind};
    if (kind == process) {
        e.input = audio(r, r.between(1, maxProcess));
    } else if (kind == settings || kind == drainUpdate) {
        e.snapshot = validSettings(r);
        e.update = r.one(2);
    } else if (kind == badSettings) {
        e.update = r.one(2);
        // A rejected snapshot otherwise differs from the current one.
        e.snapshot = validSettings(r);
        e.expected = SM_ERR_ARGUMENT;
        const U what = r.below(16);
        if (what == 0) {
            e.null = true;
        } else if (what <= 2) {
            const U versions[] = {0, 3, UINT32_MAX};
            e.snapshot.version = versions[r.below(3)];
            if (r.one(2)) e.snapshot.width = nanValue;
            e.expected = SM_ERR_VERSION;
        } else if (what == 3) {
            e.snapshot.crossfeed = r.one(2) ? 2 : UINT32_MAX;
        } else {
            const U i = r.below(14);
            auto &s = e.snapshot;
            float &x = i < 10 ? s.eq_db[i] : i == 10 ? s.reverb_mix : i == 11 ? s.width :
                i == 12 ? s.master_gain : s.output_ceiling_db;
            const float low = i < 10 ? -12.f : i == 13 ? -6.f : 0.f;
            const float high = i < 10 ? 12.f : i == 10 ? 1.f : i == 13 ? 0.f : 2.f;
            x = outside(r, low, high);
        }
    } else if (kind == space || kind == drainSpace) {
        e.room = validSpace(r);
    } else if (kind == badSpace) {
        // A rejected space otherwise differs from the current one.
        e.room = validSpace(r);
        e.expected = SM_ERR_ARGUMENT;
        const U what = r.below(8);
        if (what == 0) {
            e.null = true;
        } else if (what == 1) {
            const U versions[] = {0, 2, UINT32_MAX};
            e.room.version = versions[r.below(3)];
            if (r.one(2)) e.room.decay_s = nanValue;
            e.expected = SM_ERR_VERSION;
        } else if (r.one(2)) {
            e.room.room_ms = outside(r, 10, 200);
        } else {
            e.room.decay_s = outside(r, 0.3f, 4);
        }
    } else if (kind == loudness) {
        validLoudness(r, e.measured, e.target);
    } else if (kind == badLoudness) {
        validLoudness(r, e.measured, e.target);
        e.expected = SM_ERR_ARGUMENT;
        if (r.one(2)) {
            do e.measured = outside(r, -70, 60); while (e.measured == -inf);
        } else {
            e.target = outside(r, -36, -10);
        }
    }
    return e;
}

struct Case {
    U rate, capacity, bypass;
    sm_settings initial;
    std::vector<Event> events;
};

Case generate(Rng &r) {
    const U rates[] = {44100, 48000, 96000};
    Case c;
    c.rate = rates[r.below(3)];
    c.capacity = r.one(8) ? r.between(1, 8) : r.between(1, maxCapacity);
    c.bypass = r.one(8);
    c.initial = validSettings(r);

    const U total = r.between(5000, 20000);
    std::vector<Kind> kinds(r.between(30, 60));
    U processes = 0;
    for (Kind &k : kinds) {
        const U x = r.below(100);
        k = x < 38 ? process : x < 50 ? settings : x < 60 ? badSettings :
            x < 70 ? loudness : x < 79 ? badLoudness : x < 86 ? space :
            x < 90 ? badSpace : reset;
        processes += k == process;
    }
    const U maxProcess = 2*total/std::max(processes, 1u);
    for (Kind k : kinds) c.events.push_back(makeEvent(r, k, maxProcess));
    // Retarget while the tail rings: drain a little, then update the settings or space.
    const auto updates = [&] {
        if (r.one(2)) return;
        for (U n = r.between(2, 6); n; --n) {
            Event e = makeEvent(r, r.one(2) ? drainSpace : drainUpdate, maxProcess);
            const U x = r.below(3);
            e.frames = !x ? 1 : x == 1 ? r.between(2, c.rate/200) : // within the delay
                r.between(1000, 8000);
            c.events.push_back(e);
        }
    };
    // Interrupt the drain, play another segment, then drain again.
    for (U i = 0; i < 2 && r.one(3); ++i) {
        Event part{drainPart};
        part.frames = r.one(2) ? r.between(1, c.rate/100) : r.between(1, 20000);
        updates();
        c.events.push_back(part);
        c.events.push_back(makeEvent(r, reset, maxProcess));
        if (r.one(2)) c.events.push_back(makeEvent(r, settings, maxProcess));
        if (r.one(2)) c.events.push_back(makeEvent(r, space, maxProcess));
        c.events.push_back(makeEvent(r, process, maxProcess));
    }
    updates();
    c.events.push_back(Event{drainAll});
    return c;
}

struct Instance {
    Rng rng; // chunking and layout only
    Mixer mixer{nullptr, sm_destroy};
    PCM output{}; // output of the current event
    size_t accepted = 0, drained = 0; // frames since creation or reset
    bool done = false;

    PCM lr = PCM(2*maxCapacity + 2), left = PCM(maxCapacity + 1), right = PCM(maxCapacity + 1);

    // One call with a random layout; the result is left in lr. NULL input drains.
    sm_status call(const float *input, U n, U *written = nullptr, U *finished = nullptr) {
        const bool planar = rng.one(2);
        if (input) std::memcpy(lr.data(), input, 2*size_t(n)*sizeof(float));
        else std::fill_n(lr.begin(), 2*n, guard);
        lr[2*n] = left[n] = right[n] = guard;
        if (planar) for (U i = 0; i < n; ++i) {
            left[i] = lr[2*i];
            right[i] = lr[2*i + 1];
        }
        sm_mixer *m = mixer.get();
        const sm_status status = written
            ? (planar ? sm_drain_planar(m, left.data(), right.data(), n, written, finished)
                      : sm_drain_interleaved(m, lr.data(), n, written, finished))
            : (planar ? sm_process_planar(m, left.data(), right.data(), n)
                      : sm_process_interleaved(m, lr.data(), n));
        CHECK(lr[2*n] == guard && left[n] == guard && right[n] == guard, "buffer overrun");
        if (planar) for (U i = 0; i < n; ++i) {
            lr[2*i] = left[i];
            lr[2*i + 1] = right[i];
        }
        return status;
    }

    void zeros(U from, U to, const char *why) const {
        for (size_t i = 2*size_t(from); i < 2*size_t(to); ++i) CHECK(lr[i] == 0, why);
    }

    U chunk(U capacity, size_t remaining) {
        const U x = rng.below(8);
        const U n = x == 0 ? 1 : x == 1 ? capacity :
            x == 2 ? rng.between(1, std::min(capacity, 8u)) : rng.between(1, capacity);
        return U(std::min<size_t>(n, remaining));
    }

    void play(U capacity, const PCM &input) {
        const size_t frames = input.size()/2;
        for (size_t i = 0; i < frames;) {
            const U n = chunk(capacity, frames - i);
            CHECK(call(input.data() + 2*i, n) == SM_OK, "process status");
            output.insert(output.end(), lr.begin(), lr.begin() + 2*size_t(n));
            i += n;
        }
        accepted += frames;
    }

    // Every mutating call must be refused once draining has started.
    void refused(U capacity, Rng &r) {
        const sm_settings s = validSettings(r);
        float measured, target;
        validLoudness(r, measured, target);
        const U n = r.between(1, capacity);
        const PCM input(2*size_t(n), 0.5f);
        CHECK(call(input.data(), n) == SM_ERR_STATE, "process during drain");
        zeros(0, n, "rejected process must output silence");
        CHECK(sm_set_settings(mixer.get(), &s) == SM_ERR_STATE, "settings during drain");
        CHECK(sm_set_track_loudness(mixer.get(), measured, target) == SM_ERR_STATE,
            "loudness during drain");
        // Accepted while draining, but invalid input is rejected as usual.
        const Event bad = makeEvent(r, badSettings, 1);
        CHECK(sm_update_settings(mixer.get(), bad.null ? nullptr : &bad.snapshot) ==
            bad.expected, "invalid update during drain");
        const Event badRoom = makeEvent(r, badSpace, 1);
        CHECK(sm_set_reverb_space(mixer.get(), badRoom.null ? nullptr : &badRoom.room) ==
            badRoom.expected, "invalid space during drain");
    }

    // A completed drain stays empty, even after a settings or space update.
    void emptyDrain(U n) {
        U written = UINT32_MAX, finished = UINT32_MAX;
        CHECK(call(nullptr, n, &written, &finished) == SM_OK, "drain after done");
        CHECK(!written && finished == 1, "drain after done must be empty");
        zeros(0, n, "drain after done must be silent");
    }

    // Drain up to limit frames, or until done. probe adds rejected calls.
    void drain(U capacity, size_t limit, Rng *probe) {
        const size_t delay = sm_delay_frames(mixer.get());
        const size_t longest = accepted ? delay + sm_max_tail_frames(mixer.get()) : 0;
        size_t got = 0;
        for (bool first = true; !done && got < limit; first = false) {
            const U n = chunk(capacity, limit - got);
            U written = UINT32_MAX, finished = UINT32_MAX;
            CHECK(call(nullptr, n, &written, &finished) == SM_OK, "drain status");
            CHECK(finished <= 1 && written <= n, "drain out parameters");
            CHECK(finished || written == n, "unfinished drain must fill capacity");
            zeros(written, n, "drain padding must be silent");
            output.insert(output.end(), lr.begin(), lr.begin() + 2*size_t(written));
            got += written;
            drained += written;
            done = finished;
            CHECK(drained <= longest, "drained more than D+T");
            CHECK(done || drained < longest, "not done at D+T");
            if (done) {
                CHECK(!accepted || drained >= delay, "drained less than D");
                emptyDrain(n);
            }
            if (probe && (first || done || probe->one(64))) refused(capacity, *probe);
        }
    }

    void restart() {
        CHECK(sm_reset(mixer.get()) == SM_OK, "reset status");
        accepted = drained = 0;
        done = false;
    }
};

void open(Instance &x, const Case &c, const sm_settings &s) {
    sm_mixer *m = nullptr;
    CHECK(sm_create(SM_API_VERSION, c.rate, c.capacity, c.bypass, &s, &m) == SM_OK && m,
        "create status");
    x.mixer.reset(m);
    const U delay = sm_delay_frames(m), tail = sm_max_tail_frames(m);
    CHECK(c.bypass ? !delay && !tail : tail <= 4*c.rate, "delay or tail limit");
}

void same(const PCM &a, const PCM &b, const char *why) {
    if (a.size() != b.size()) {
        std::fprintf(stderr, "%zu vs %zu frames\n", a.size()/2, b.size()/2);
        CHECK(a.size() == b.size(), why);
    }
    for (size_t i = 0; i < a.size(); ++i)
        if (std::memcmp(&a[i], &b[i], sizeof(float))) {
            std::fprintf(stderr, "frame %zu channel %zu: %a vs %a\n", i/2, i%2, a[i], b[i]);
            CHECK(!"bit mismatch", why);
        }
}

sm_status retarget(const Instance &x, bool update, const sm_settings *s) {
    return (update ? sm_update_settings : sm_set_settings)(x.mixer.get(), s);
}

// Spaces applied to non-bypass instances, by the state they arrived in.
struct SpaceCounts {
    unsigned long long processing = 0, draining = 0, drained = 0;
} spaces;

bool sameBits(float x, float y) { return !std::memcmp(&x, &y, sizeof x); }

// Neither loudness nor true peak may depend on how the meter input is split.
void metering(Rng &r, U rate, const PCM &heard) {
    if (heard.empty()) return;
    // Repeated to at least one second: below 400 ms every loudness is -INFINITY.
    PCM track = heard;
    while (track.size() < 2*size_t(rate))
        track.insert(track.end(), heard.begin(), heard.end());
    const size_t frames = track.size()/2;
    float whole = 0;
    CHECK(sm_measure_lufs(rate, track.data(), U(frames), &whole) == SM_OK, "measure status");

    float peaks[2] = {};
    for (float &peak : peaks) {
        sm_meter *created = nullptr;
        CHECK(sm_meter_create(rate, &created) == SM_OK && created, "meter create");
        const std::unique_ptr<sm_meter, decltype(&sm_meter_destroy)> meter(created, sm_meter_destroy);
        for (size_t i = 0; i < frames;) {
            const U x = r.below(8);
            const U n = U(std::min<size_t>(frames - i,
                x == 0 ? 1 : x == 1 ? r.between(1, 8) : r.between(1, 8192)));
            CHECK(sm_meter_add(meter.get(), track.data() + 2*i, n) == SM_OK, "meter add");
            i += n;
        }
        float lufs = 0;
        CHECK(sm_meter_read(meter.get(), &lufs, &peak) == SM_OK, "meter read");
        CHECK(sameBits(lufs, whole), "meter loudness differs from whole measurement");
    }
    CHECK(sameBits(peaks[0], peaks[1]), "true peak depends on chunking");
}

void run(uint64_t seed) {
    currentSeed = seed;
    currentStep = 0;
    Rng generator{seed};
    const Case c = generate(generator);
    // Independent streams, so that call layouts never alter the event sequence.
    Instance a{Rng{generator.next()}}, b{Rng{generator.next()}}, fresh{Rng{generator.next()}};
    Rng probe{generator.next()}, meterLayout{generator.next()};
    PCM heard; // every process input, for the meter
    open(a, c, c.initial);
    open(b, c, c.initial);
    const U delay = sm_delay_frames(a.mixer.get()), tail = sm_max_tail_frames(a.mixer.get());

    // Last accepted targets, used to build the reference instance after reset.
    sm_settings current = c.initial;
    sm_reverb_space currentSpace = SM_REVERB_SPACE_DEFAULT;
    bool hasLoudness = false;
    float measured = 0, target = 0;

    for (; currentStep < c.events.size(); ++currentStep) {
        const Event &e = c.events[currentStep];
        // fresh exists from the first reset on and follows until the next one.
        std::vector<Instance *> live = {&a, &b};
        if (fresh.mixer) live.push_back(&fresh);
        for (Instance *x : {&a, &b, &fresh}) x->output.clear();

        switch (e.kind) {
        case process:
            for (Instance *x : live) x->play(c.capacity, e.input);
            heard.insert(heard.end(), e.input.begin(), e.input.end());
            if (c.bypass) same(e.input, a.output, "bypass output differs from input");
            break;
        case settings: // B takes the other entry point: they must be equivalent
            for (Instance *x : live)
                CHECK(retarget(*x, e.update != (x == &b), &e.snapshot) == SM_OK,
                    "valid settings");
            current = e.snapshot;
            break;
        case badSettings: // A only: B proves that rejection has no effect
            CHECK(retarget(a, e.update, e.null ? nullptr : &e.snapshot) == e.expected,
                "invalid settings status");
            break;
        case loudness:
            for (Instance *x : live)
                CHECK(sm_set_track_loudness(x->mixer.get(), e.measured, e.target) == SM_OK,
                    "valid loudness");
            hasLoudness = true;
            measured = e.measured;
            target = e.target;
            break;
        case badLoudness:
            CHECK(sm_set_track_loudness(a.mixer.get(), e.measured, e.target) == e.expected,
                "invalid loudness status");
            break;
        case space:
            for (Instance *x : live)
                CHECK(sm_set_reverb_space(x->mixer.get(), &e.room) == SM_OK, "valid space");
            currentSpace = e.room;
            spaces.processing += !c.bypass;
            break;
        case badSpace: // A only, as for badSettings
            CHECK(sm_set_reverb_space(a.mixer.get(), e.null ? nullptr : &e.room) == e.expected,
                "invalid space status");
            break;
        case reset:
            a.restart();
            b.restart();
            open(fresh, c, current);
            if (hasLoudness)
                CHECK(sm_set_track_loudness(fresh.mixer.get(), measured, target) == SM_OK,
                    "valid loudness");
            CHECK(sm_set_reverb_space(fresh.mixer.get(), &currentSpace) == SM_OK, "valid space");
            fresh.restart();
            break;
        case drainPart:
        case drainAll: {
            const size_t limit = e.kind == drainAll ? SIZE_MAX : e.frames;
            for (Instance *x : live) x->drain(c.capacity, limit, x == &a ? &probe : nullptr);
            break;
        }
        case drainUpdate:
            for (Instance *x : live) {
                x->drain(c.capacity, e.frames, x == &a ? &probe : nullptr);
                CHECK(sm_update_settings(x->mixer.get(), &e.snapshot) == SM_OK,
                    "settings update during drain");
                if (x == &a) x->refused(c.capacity, probe);
                if (x->done) x->emptyDrain(x->chunk(c.capacity, c.capacity));
            }
            current = e.snapshot;
            break;
        case drainSpace:
            for (Instance *x : live) {
                x->drain(c.capacity, e.frames, x == &a ? &probe : nullptr);
                if (x == &a && !c.bypass) ++(x->done ? spaces.drained : spaces.draining);
                CHECK(sm_set_reverb_space(x->mixer.get(), &e.room) == SM_OK,
                    "space update during drain");
                if (x == &a) x->refused(c.capacity, probe);
                if (x->done) x->emptyDrain(x->chunk(c.capacity, c.capacity));
            }
            currentSpace = e.room;
            break;
        }

        if (!c.bypass)
            for (float x : a.output)
                CHECK(std::isfinite(x) && std::abs(x) <= 1, "unprotected output");
        same(a.output, b.output, "A and B differ");
        if (live.size() == 3) same(a.output, fresh.output, "reset instance differs from new instance");
        for (Instance *x : {&a, &b})
            CHECK(sm_delay_frames(x->mixer.get()) == delay &&
                  sm_max_tail_frames(x->mixer.get()) == tail, "delay or tail changed");
    }
    if (!c.bypass) metering(meterLayout, c.rate, heard);
}

bool parse(const char *text, unsigned long long &value) {
    char *end = nullptr;
    value = std::strtoull(text, &end, 10);
    return *text >= '0' && *text <= '9' && !*end;
}
} // namespace

int main(int argc, char **argv) {
    unsigned long long count = 200, first = 1;
    if (argc > 3 || (argc > 1 && (!parse(argv[1], count) || !count)) ||
        (argc > 2 && !parse(argv[2], first))) {
        std::fprintf(stderr, "usage: sm_fuzz [seeds] [first_seed]\n");
        return 2;
    }
    for (unsigned long long i = 0; i < count; ++i) run(first + i);
    std::printf("sm_fuzz: %llu seeds from %llu passed; spaces applied: %llu processing, "
        "%llu draining, %llu drained\n", count, first, spaces.processing, spaces.draining,
        spaces.drained);
}
