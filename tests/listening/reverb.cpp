// Listening-test renderer: render ROOM_MS RT20 MIX WET_DB < in.raw > out.raw
// Output is x*(1 - MIX) + echoes*MIX*10^(WET_DB/20): WET_DB trims the reverb only.
// Raw PCM is 48 kHz interleaved stereo f32. Output has as many frames as input.
#include "shared_mixer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include <signalsmith-basics/reverb.h>

namespace {
// Rejects anything the backend would otherwise accept silently.
bool parse(const char *text, double low, double high, double &out) {
    char *end = nullptr;
    out = std::strtod(text, &end);
    return end != text && !*end && out >= low && out <= high;
}

int fail(const char *message) {
    std::fprintf(stderr, "render: %s\n", message);
    return 1;
}
} // namespace

int main(int argc, char **argv) {
    double roomMs, rt20, amount, wetDb;
    if (argc != 5 || !parse(argv[1], 10, 200, roomMs) || !parse(argv[2], 0.01, 30, rt20)
        || !parse(argv[3], 0, 1, amount) || !parse(argv[4], -12, 12, wetDb))
        return fail("usage: render ROOM_MS(10..200) RT20(0.01..30) MIX(0..1) WET_DB(-12..12)");

    std::vector<char> bytes;
    char chunk[65536];
    while (const size_t n = std::fread(chunk, 1, sizeof chunk, stdin))
        bytes.insert(bytes.end(), chunk, chunk + n);
    if (std::ferror(stdin) || bytes.empty() || bytes.size() % 8)
        return fail("input must be whole stereo f32 frames");
    const size_t frames = bytes.size()/8;
    std::vector<float> lr(2*frames);
    std::memcpy(lr.data(), bytes.data(), bytes.size());
    for (float v : lr)
        if (!std::isfinite(v)) return fail("input has non-finite samples");

    // Default settings: reverb_mix is 0, so the core only adds its protection.
    const sm_settings settings = SM_SETTINGS_DEFAULT;
    sm_mixer *mixer = nullptr;
    if (sm_create(SM_API_VERSION, 48000, 4096, 0, &settings, &mixer) != SM_OK)
        return fail("cannot create mixer");
    const size_t delay = sm_delay_frames(mixer), total = frames + delay;
    lr.resize(2*total); // silence to compensate the latency

    signalsmith::basics::ReverbDouble room;
    room.dry = 0;
    room.wet = 1;
    room.roomMs = roomMs;
    room.rt20 = rt20;
    if (!room.configure(48000, 1)) return fail("cannot configure reverb");
    room.reset();
    const double mix = static_cast<float>(amount); // same precision as sm_settings
    const double wetGain = std::pow(10, wetDb/20);
    for (size_t i = 0; i < total; ++i) {
        const double x[] = {lr[2*i], lr[2*i + 1]};
        double echoes[] = {x[0], x[1]};
        double *channels[] = {&echoes[0], &echoes[1]};
        room.process(channels, 1); // one frame per call, like the core
        for (int c = 0; c < 2; ++c)
            lr[2*i + c] = static_cast<float>(x[c]*(1 - mix) + echoes[c]*mix*wetGain);
    }

    for (size_t start = 0; start < total; start += 4096) {
        const auto n = static_cast<uint32_t>(std::min<size_t>(4096, total - start));
        if (sm_process_interleaved(mixer, lr.data() + 2*start, n) != SM_OK)
            return fail("mixer failed");
    }
    sm_destroy(mixer);
    if (std::fwrite(lr.data() + 2*delay, 8, frames, stdout) != frames || std::fflush(stdout))
        return fail("cannot write output");
    return 0;
}
