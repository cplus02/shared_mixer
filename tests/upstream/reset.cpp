#include <signalsmith-basics/reverb.h>
#include <signalsmith-basics/limiter.h>
#include <cstring>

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
}
