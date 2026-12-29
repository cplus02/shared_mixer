#pragma once
#include <shared_mixer.h>
#include <cstdio>
#include <cstdlib>

#define CHECK(expr) do { if (!(expr)) { \
    std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr); \
    std::abort(); } } while (false)

constexpr uint32_t rate = 48000, capacity = 4096;
constexpr sm_settings full = {SM_SETTINGS_VERSION,
    {3,-4,5,-6,4,-2,3,-1,2,-3}, 0.35f, 1.4f, 1.5f, 1, 0.0f};
