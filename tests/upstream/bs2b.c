#include <bs2b.h>
#include <math.h>

int main(void) {
    t_bs2bdp b = bs2b_open();
    if (!b) return 1;
    bs2b_set_srate(b, 48000);
    if (bs2b_get_srate(b) != 48000) {
        bs2b_close(b);
        return 2;
    }
    float small[] = {0.5f, -0.5f}, large[] = {4.f, -4.f};
    bs2b_cross_feed_f(b, small, 1);
    bs2b_clear(b);
    bs2b_cross_feed_f(b, large, 1);
    bs2b_close(b);
    return !(large[0] > 1 && large[1] < -1 &&
             fabsf(large[0] - 8*small[0]) < 1e-6f && fabsf(large[1] - 8*small[1]) < 1e-6f);
}
