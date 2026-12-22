#include "machine_part.h"
#include "runtime.h"
#include "scene_recorder.h"

#include <kf/platform/game_hooks.h>
#include <kf/platform/host.h>
#include <kf/platform/settings.h>
#include <kf/psx/sdk.h>
#include <kf/renderer/frontend.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <cstdint>
#include <cstdio>
#include <vector>

// Geometry library calls evaluated on the host with the coprocessor's
// fixed-point stages: Q12 matrices, 16-bit intermediate saturation, the
// seeded reciprocal used by perspective division and depth-cue interpolation.
// The sine and square-root samples and the reciprocal, projection, lighting and
// matrix arithmetic are carried over from the King's Field port.

namespace kf::psx {
namespace {
using std::int64_t;

GeometryState gte;
// The last point RotTrans moved, and exactly: the game makes a model's translation of it.
struct Moved {
    std::array<s32, 3> rounded;
    std::array<double, 3> exact;
};
Moved last_moved;

constexpr std::array<s16, 1024> quarter_sine = {
    0, 6, 13, 19, 25, 31, 38, 44, 50, 57, 63, 69, 75, 82, 88, 94,
    101, 107, 113, 119, 126, 132, 138, 144, 151, 157, 163, 170, 176, 182, 188, 195,
    201, 207, 214, 220, 226, 232, 239, 245, 251, 257, 264, 270, 276, 283, 289, 295,
    301, 308, 314, 320, 326, 333, 339, 345, 351, 358, 364, 370, 376, 383, 389, 395,
    401, 408, 414, 420, 426, 433, 439, 445, 451, 458, 464, 470, 476, 483, 489, 495,
    501, 508, 514, 520, 526, 533, 539, 545, 551, 557, 564, 570, 576, 582, 589, 595,
    601, 607, 613, 620, 626, 632, 638, 644, 651, 657, 663, 669, 675, 682, 688, 694,
    700, 706, 713, 719, 725, 731, 737, 744, 750, 756, 762, 768, 774, 781, 787, 793,
    799, 805, 811, 818, 824, 830, 836, 842, 848, 854, 861, 867, 873, 879, 885, 891,
    897, 904, 910, 916, 922, 928, 934, 940, 946, 953, 959, 965, 971, 977, 983, 989,
    995, 1001, 1007, 1014, 1020, 1026, 1032, 1038, 1044, 1050, 1056, 1062, 1068, 1074, 1080, 1086,
    1092, 1099, 1105, 1111, 1117, 1123, 1129, 1135, 1141, 1147, 1153, 1159, 1165, 1171, 1177, 1183,
    1189, 1195, 1201, 1207, 1213, 1219, 1225, 1231, 1237, 1243, 1249, 1255, 1261, 1267, 1273, 1279,
    1285, 1291, 1297, 1303, 1309, 1315, 1321, 1327, 1332, 1338, 1344, 1350, 1356, 1362, 1368, 1374,
    1380, 1386, 1392, 1398, 1404, 1409, 1415, 1421, 1427, 1433, 1439, 1445, 1451, 1457, 1462, 1468,
    1474, 1480, 1486, 1492, 1498, 1503, 1509, 1515, 1521, 1527, 1533, 1538, 1544, 1550, 1556, 1562,
    1567, 1573, 1579, 1585, 1591, 1596, 1602, 1608, 1614, 1620, 1625, 1631, 1637, 1643, 1648, 1654,
    1660, 1666, 1671, 1677, 1683, 1689, 1694, 1700, 1706, 1711, 1717, 1723, 1729, 1734, 1740, 1746,
    1751, 1757, 1763, 1768, 1774, 1780, 1785, 1791, 1797, 1802, 1808, 1813, 1819, 1825, 1830, 1836,
    1842, 1847, 1853, 1858, 1864, 1870, 1875, 1881, 1886, 1892, 1898, 1903, 1909, 1914, 1920, 1925,
    1931, 1936, 1942, 1947, 1953, 1958, 1964, 1970, 1975, 1981, 1986, 1992, 1997, 2002, 2008, 2013,
    2019, 2024, 2030, 2035, 2041, 2046, 2052, 2057, 2062, 2068, 2073, 2079, 2084, 2090, 2095, 2100,
    2106, 2111, 2117, 2122, 2127, 2133, 2138, 2143, 2149, 2154, 2159, 2165, 2170, 2175, 2181, 2186,
    2191, 2197, 2202, 2207, 2213, 2218, 2223, 2228, 2234, 2239, 2244, 2249, 2255, 2260, 2265, 2270,
    2276, 2281, 2286, 2291, 2296, 2302, 2307, 2312, 2317, 2322, 2328, 2333, 2338, 2343, 2348, 2353,
    2359, 2364, 2369, 2374, 2379, 2384, 2389, 2394, 2399, 2405, 2410, 2415, 2420, 2425, 2430, 2435,
    2440, 2445, 2450, 2455, 2460, 2465, 2470, 2475, 2480, 2485, 2490, 2495, 2500, 2505, 2510, 2515,
    2520, 2525, 2530, 2535, 2540, 2545, 2550, 2555, 2559, 2564, 2569, 2574, 2579, 2584, 2589, 2594,
    2598, 2603, 2608, 2613, 2618, 2623, 2628, 2632, 2637, 2642, 2647, 2652, 2656, 2661, 2666, 2671,
    2675, 2680, 2685, 2690, 2694, 2699, 2704, 2709, 2713, 2718, 2723, 2727, 2732, 2737, 2741, 2746,
    2751, 2755, 2760, 2765, 2769, 2774, 2779, 2783, 2788, 2792, 2797, 2802, 2806, 2811, 2815, 2820,
    2824, 2829, 2833, 2838, 2843, 2847, 2852, 2856, 2861, 2865, 2870, 2874, 2878, 2883, 2887, 2892,
    2896, 2901, 2905, 2910, 2914, 2918, 2923, 2927, 2932, 2936, 2940, 2945, 2949, 2953, 2958, 2962,
    2967, 2971, 2975, 2979, 2984, 2988, 2992, 2997, 3001, 3005, 3009, 3014, 3018, 3022, 3026, 3031,
    3035, 3039, 3043, 3048, 3052, 3056, 3060, 3064, 3068, 3073, 3077, 3081, 3085, 3089, 3093, 3097,
    3102, 3106, 3110, 3114, 3118, 3122, 3126, 3130, 3134, 3138, 3142, 3146, 3150, 3154, 3158, 3162,
    3166, 3170, 3174, 3178, 3182, 3186, 3190, 3194, 3198, 3202, 3206, 3210, 3214, 3217, 3221, 3225,
    3229, 3233, 3237, 3241, 3244, 3248, 3252, 3256, 3260, 3264, 3267, 3271, 3275, 3279, 3282, 3286,
    3290, 3294, 3297, 3301, 3305, 3309, 3312, 3316, 3320, 3323, 3327, 3331, 3334, 3338, 3342, 3345,
    3349, 3352, 3356, 3360, 3363, 3367, 3370, 3374, 3378, 3381, 3385, 3388, 3392, 3395, 3399, 3402,
    3406, 3409, 3413, 3416, 3420, 3423, 3426, 3430, 3433, 3437, 3440, 3444, 3447, 3450, 3454, 3457,
    3461, 3464, 3467, 3471, 3474, 3477, 3481, 3484, 3487, 3490, 3494, 3497, 3500, 3504, 3507, 3510,
    3513, 3516, 3520, 3523, 3526, 3529, 3532, 3536, 3539, 3542, 3545, 3548, 3551, 3555, 3558, 3561,
    3564, 3567, 3570, 3573, 3576, 3579, 3582, 3585, 3588, 3591, 3594, 3597, 3600, 3603, 3606, 3609,
    3612, 3615, 3618, 3621, 3624, 3627, 3630, 3633, 3636, 3639, 3642, 3644, 3647, 3650, 3653, 3656,
    3659, 3661, 3664, 3667, 3670, 3673, 3675, 3678, 3681, 3684, 3686, 3689, 3692, 3695, 3697, 3700,
    3703, 3705, 3708, 3711, 3713, 3716, 3719, 3721, 3724, 3727, 3729, 3732, 3734, 3737, 3739, 3742,
    3745, 3747, 3750, 3752, 3755, 3757, 3760, 3762, 3765, 3767, 3770, 3772, 3775, 3777, 3779, 3782,
    3784, 3787, 3789, 3791, 3794, 3796, 3798, 3801, 3803, 3805, 3808, 3810, 3812, 3815, 3817, 3819,
    3822, 3824, 3826, 3828, 3831, 3833, 3835, 3837, 3839, 3842, 3844, 3846, 3848, 3850, 3852, 3854,
    3857, 3859, 3861, 3863, 3865, 3867, 3869, 3871, 3873, 3875, 3877, 3879, 3881, 3883, 3885, 3887,
    3889, 3891, 3893, 3895, 3897, 3899, 3901, 3903, 3905, 3907, 3909, 3910, 3912, 3914, 3916, 3918,
    3920, 3921, 3923, 3925, 3927, 3929, 3930, 3932, 3934, 3936, 3937, 3939, 3941, 3943, 3944, 3946,
    3948, 3949, 3951, 3953, 3954, 3956, 3958, 3959, 3961, 3962, 3964, 3965, 3967, 3969, 3970, 3972,
    3973, 3975, 3976, 3978, 3979, 3981, 3982, 3984, 3985, 3987, 3988, 3989, 3991, 3992, 3994, 3995,
    3996, 3998, 3999, 4001, 4002, 4003, 4005, 4006, 4007, 4008, 4010, 4011, 4012, 4014, 4015, 4016,
    4017, 4019, 4020, 4021, 4022, 4023, 4024, 4026, 4027, 4028, 4029, 4030, 4031, 4032, 4034, 4035,
    4036, 4037, 4038, 4039, 4040, 4041, 4042, 4043, 4044, 4045, 4046, 4047, 4048, 4049, 4050, 4051,
    4052, 4053, 4053, 4054, 4055, 4056, 4057, 4058, 4059, 4060, 4060, 4061, 4062, 4063, 4064, 4064,
    4065, 4066, 4067, 4067, 4068, 4069, 4070, 4070, 4071, 4072, 4072, 4073, 4074, 4074, 4075, 4076,
    4076, 4077, 4077, 4078, 4079, 4079, 4080, 4080, 4081, 4081, 4082, 4082, 4083, 4083, 4084, 4084,
    4085, 4085, 4086, 4086, 4087, 4087, 4088, 4088, 4088, 4089, 4089, 4089, 4090, 4090, 4090, 4091,
    4091, 4091, 4092, 4092, 4092, 4092, 4093, 4093, 4093, 4093, 4094, 4094, 4094, 4094, 4094, 4095,
    4095, 4095, 4095, 4095, 4095, 4095, 4096, 4096, 4096, 4096, 4096, 4096, 4096, 4096, 4096, 4096,
};

constexpr std::array<u16, 192> roots = {
    4096, 4127, 4159, 4190, 4222, 4252, 4283, 4314, 4344, 4374, 4404, 4434, 4463, 4492, 4521, 4550,
    4579, 4608, 4636, 4664, 4692, 4720, 4748, 4775, 4802, 4830, 4857, 4884, 4910, 4937, 4964, 4990,
    5016, 5042, 5068, 5094, 5120, 5145, 5170, 5196, 5221, 5246, 5271, 5296, 5320, 5345, 5369, 5394,
    5418, 5442, 5466, 5490, 5514, 5538, 5561, 5585, 5608, 5632, 5655, 5678, 5701, 5724, 5747, 5769,
    5792, 5815, 5837, 5860, 5882, 5904, 5926, 5948, 5970, 5992, 6014, 6036, 6058, 6079, 6101, 6122,
    6144, 6165, 6186, 6207, 6228, 6249, 6270, 6291, 6312, 6333, 6353, 6374, 6394, 6415, 6435, 6456,
    6476, 6496, 6516, 6536, 6556, 6576, 6596, 6616, 6636, 6656, 6675, 6695, 6714, 6734, 6753, 6773,
    6792, 6811, 6830, 6850, 6869, 6888, 6907, 6926, 6945, 6963, 6982, 7001, 7020, 7038, 7057, 7075,
    7094, 7112, 7131, 7149, 7168, 7186, 7204, 7222, 7240, 7258, 7276, 7294, 7312, 7330, 7348, 7366,
    7384, 7401, 7419, 7437, 7454, 7472, 7489, 7507, 7524, 7542, 7559, 7576, 7594, 7611, 7628, 7645,
    7662, 7680, 7697, 7714, 7731, 7747, 7764, 7781, 7798, 7815, 7832, 7848, 7865, 7882, 7898, 7915,
    7931, 7948, 7964, 7981, 7997, 8014, 8030, 8046, 8062, 8079, 8095, 8111, 8127, 8143, 8159, 8175,
    };

s32 sine(s32 angle) {
    const u32 magnitude = (angle < 0 ? 0u - static_cast<u32>(angle) : static_cast<u32>(angle)) & 4095;
    const u32 offset = magnitude & 1023;
    s32 value = 0;
    switch (magnitude >> 10) {
    case 0: value = quarter_sine[offset]; break;
    case 1: value = quarter_sine[1023 - offset]; break;
    case 2: value = -quarter_sine[offset]; break;
    default: value = -quarter_sine[1023 - offset]; break;
    }
    return angle < 0 ? -value : value;
}

s32 cosine(s32 angle) {
    const u32 magnitude = (angle < 0 ? 0u - static_cast<u32>(angle) : static_cast<u32>(angle)) & 4095;
    const u32 offset = magnitude & 1023;
    switch (magnitude >> 10) {
    case 0: return quarter_sine[1023 - offset];
    case 1: return -quarter_sine[offset];
    case 2: return -quarter_sine[1023 - offset];
    default: return quarter_sine[offset];
    }
}

u32 square_root_scaled(u32 value, unsigned result_shift) {
    if (value == 0)
        return 0;
    const unsigned leading = std::countl_zero(value) & ~1u;
    const u32 mantissa = leading >= 24 ? value << (leading - 24) : value >> (24 - leading);
    const unsigned exponent = (31 - leading) / 2;
    return (u32(roots[mantissa - 64]) << exponent) >> result_shift;
}

s16 saturate16(int64_t value) {
    return static_cast<s16>(std::clamp<int64_t>(value, -32768, 32767));
}

u32 projection_scale_q16(u16 distance, u16 depth) {
    constexpr u32 maximum_scale = 0x1ffff;
    if (u32(distance) >= u32(depth) * 2)
        return maximum_scale;
    static constexpr auto seeds = [] {
        std::array<u8, 257> table{};
        for (u32 index = 0; index < table.size(); ++index) {
            const s32 seed = static_cast<s32>((0x40000u / (index + 0x100u) + 1) / 2) - 0x101;
            table[index] = static_cast<u8>(std::max(seed, 0));
        }
        return table;
    }();
    const unsigned shift = std::countl_zero(depth);
    const u32 normalized = u32(depth) << shift;
    const u32 seed = seeds[(normalized - 0x7fc0) >> 7] + 0x101;
    const u32 correction = (0x2000080 - normalized * seed) >> 8;
    const u32 reciprocal = (0x80 + correction * seed) >> 8;
    const uint64_t scaled = uint64_t(u32(distance) << shift) * reciprocal;
    return static_cast<u32>(std::min<uint64_t>((scaled + 0x8000) >> 16, maximum_scale));
}

std::array<s32, 3> rotate(const MATRIX &matrix, const SVECTOR &vector) {
    std::array<s32, 3> result;
    for (int row = 0; row < 3; ++row)
        result[row] = static_cast<s32>((int64_t(matrix.m[row][0]) * vector.vx + int64_t(matrix.m[row][1]) * vector.vy +
                                        int64_t(matrix.m[row][2]) * vector.vz) >> 12);
    return result;
}

void multiply(const MATRIX &left, const MATRIX &right, MATRIX &output) {
    short result[3][3];
    for (int row = 0; row < 3; ++row)
        for (int column = 0; column < 3; ++column)
            result[row][column] = saturate16((int64_t(left.m[row][0]) * right.m[0][column] +
                                              int64_t(left.m[row][1]) * right.m[1][column] +
                                              int64_t(left.m[row][2]) * right.m[2][column]) >> 12);
    for (int row = 0; row < 3; ++row)
        for (int column = 0; column < 3; ++column)
            output.m[row][column] = result[row][column];
}

u8 depth_cue_channel(int64_t color_q16, s32 far_color, s16 depth_cue) {
    const int64_t far_q16 = int64_t(static_cast<s32>(static_cast<u32>(far_color) << 4)) * 4096;
    const auto difference = std::clamp<int64_t>((far_q16 - color_q16) >> 12, -32768, 32767);
    const int64_t result_q4 = (color_q16 + difference * depth_cue) >> 12;
    return static_cast<u8>(std::clamp<int64_t>(result_q4 >> 4, 0, 255));
}

// Coprocessor FLAG bits used by the library's transform results.
constexpr u32 flag_ir1 = 1u << 24, flag_ir2 = 1u << 23, flag_ir3 = 1u << 22;
constexpr u32 flag_mac_positive[3] = {1u << 30, 1u << 29, 1u << 28};
constexpr u32 flag_mac_negative[3] = {1u << 27, 1u << 26, 1u << 25};
constexpr u32 flag_sz = 1u << 18, flag_divide = 1u << 17;
constexpr u32 flag_mac0_positive = 1u << 16, flag_mac0_negative = 1u << 15;
constexpr u32 flag_sx = 1u << 14, flag_sy = 1u << 13, flag_ir0 = 1u << 12;
constexpr u32 flag_error_mask = 0x7f87e000;

u32 finish_flags(u32 flags) {
    return (flags & flag_error_mask) ? flags | 0x80000000u : flags;
}

// Rotation plus translation with 44-bit accumulator flags and IR saturation
// flags, as the coprocessor's RT stage reports them (sf=1, lm=0).
std::array<s32, 3> transform(const SVECTOR &vector, u32 &flags) {
    const s16 components[3] = {vector.vx, vector.vy, vector.vz};
    std::array<s32, 3> result{};
    constexpr u32 ir_flags[3] = {flag_ir1, flag_ir2, flag_ir3};
    for (int row = 0; row < 3; ++row) {
        int64_t accumulator = int64_t(gte.rotation.t[row]) << 12;
        for (int column = 0; column < 3; ++column)
            accumulator += int64_t(gte.rotation.m[row][column]) * components[column];
        if (accumulator > (int64_t(1) << 43) - 1)
            flags |= flag_mac_positive[row];
        if (accumulator < -(int64_t(1) << 43))
            flags |= flag_mac_negative[row];
        result[row] = static_cast<s32>(accumulator >> 12);
        if (result[row] < -32768 || result[row] > 32767)
            flags |= ir_flags[row];
    }
    return result;
}

// Wrapped numerator, signed division and a 16-bit coefficient, as retail.
s16 fog_slope(int near, int projection) {
    const s32 numerator = static_cast<s32>(static_cast<u32>(near) * (0u - 320u));
    return static_cast<s16>(projection ? numerator / projection : 0);
}

// As tmd_project_vertices_with_fog and fog_set_near read a light record's word.
Fog tile_fog(u16 word, bool near_tile) {
    constexpr int clear_from = 32000, distance_mask = 0x7fff, projection = 200;
    constexpr u16 shifted = 0x8000;
    // Signed there: a word with the top bit set is below clear_from.
    const FogCurve curve = static_cast<s16>(word) >= clear_from ? FogCurve::none
                           : (word & shifted) && !near_tile     ? FogCurve::shifted
                                                                : FogCurve::bent;
    return {curve, static_cast<float>(fog_slope((word & distance_mask) >> 1, projection))};
}

struct Projected {
    s16 x, y;
    u16 depth;
    s32 depth_cue;
    u32 flag;
};

Projected project_camera(const std::array<s32, 3> &camera, u32 flags) {
    if (camera[2] < 0 || camera[2] > 65535)
        flags |= flag_sz;
    const u16 depth = static_cast<u16>(std::clamp<s32>(camera[2], 0, 65535));
    if (u32(gte.screen) >= u32(depth) * 2)
        flags |= flag_divide;
    const u32 scale = projection_scale_q16(gte.screen, depth);
    const auto screen = [scale, &flags](s32 value, s32 offset, u32 saturation_flag) {
        const int64_t position = (int64_t(saturate16(value)) * scale + offset) >> 16;
        if (position < -1024 || position > 1023)
            flags |= saturation_flag;
        return static_cast<s16>(std::clamp<int64_t>(position, -1024, 1023));
    };
    const s16 x = screen(camera[0], gte.offset_x, flag_sx);
    const s16 y = screen(camera[1], gte.offset_y, flag_sy);
    const int64_t mac0 = int64_t(scale) * gte.depth_a + gte.depth_b;
    if (mac0 > 0x7fffffff)
        flags |= flag_mac0_positive;
    if (mac0 < -int64_t(0x80000000))
        flags |= flag_mac0_negative;
    const int64_t cue = mac0 >> 12;
    if (cue < 0 || cue > 4096)
        flags |= flag_ir0;
    return {x, y, depth, static_cast<s32>(std::clamp<int64_t>(cue, 0, 4096)), finish_flags(flags)};
}

std::array<double, 3> exact_transform(const SVECTOR &vector) {
    const std::array<double, 3> components = {double(vector.vx), double(vector.vy), double(vector.vz)};
    std::array<double, 3> out = gte.translation;
    for (std::size_t row = 0; row < 3; ++row)
        for (std::size_t column = 0; column < 3; ++column)
            out[row] += gte.rotation.m[row][column] * components[column] / 4096.0;
    return out;
}

// The point as the scene recorder keeps it. seen: as the library projected it,
// which stands where the exact projection is too near to be one.
ScenePoint scene_point(const SVECTOR &vector, const Projected &seen) {
    const auto camera = exact_transform(vector);
    ScenePoint out;
    for (std::size_t axis = 0; axis < 3; ++axis)
        out.camera[axis] = static_cast<float>(camera[axis]);
    out.local = {static_cast<float>(vector.vx), static_cast<float>(vector.vy), static_cast<float>(vector.vz)};
    out.x = seen.x;
    out.y = seen.y;
    out.depth_cue = seen.depth_cue;
    constexpr double q16 = 65536.0;
    const bool saturated = seen.x == -1024 || seen.x == 1023 || seen.y == -1024 || seen.y == 1023;
    if (!saturated && camera[2] * 2 > gte.screen) {
        out.x = static_cast<float>(camera[0] * gte.screen / camera[2] + gte.offset_x / q16);
        out.y = static_cast<float>(camera[1] * gte.screen / camera[2] + gte.offset_y / q16);
    }
    return out;
}

Projected perspective_transform(const SVECTOR &vector) {
    u32 flags = 0;
    const auto camera = transform(vector, flags);
    return project_camera(camera, flags);
}

// Near-plane and window clipping for the library's Clip*FTP functions.
struct ClipSetup {
    EVECTOR *buffer;
    s32 half_width, half_height, distance, near_z, far_z;
};
ClipSetup clip_setup;

struct ClipVertex {
    double x, y, z, u, v;
};

std::vector<ClipVertex> clip_against(const std::vector<ClipVertex> &input, double (*distance)(const ClipVertex &)) {
    std::vector<ClipVertex> output;
    for (std::size_t i = 0; i < input.size(); ++i) {
        const auto &current = input[i];
        const auto &next = input[(i + 1) % input.size()];
        const double a = distance(current), b = distance(next);
        if (a >= 0)
            output.push_back(current);
        if ((a >= 0) != (b >= 0)) {
            const double t = a / (a - b);
            output.push_back({current.x + (next.x - current.x) * t, current.y + (next.y - current.y) * t,
                              current.z + (next.z - current.z) * t, current.u + (next.u - current.u) * t,
                              current.v + (next.v - current.v) * t});
        }
    }
    return output;
}

int clip_polygon(const SVECTOR *const *vertices, const short *const *uvs, int count, EVECTOR **evmx) {
    if (!clip_setup.buffer)
        return 0;
    std::vector<ClipVertex> polygon;
    for (int i = 0; i < count; ++i) {
        u32 flags = 0;
        const auto camera = transform(*vertices[i], flags);
        const u16 uv = static_cast<u16>(*uvs[i]);
        polygon.push_back({double(camera[0]), double(camera[1]), double(camera[2]), double(uv & 0xff),
                           double(uv >> 8)});
    }
    static double near_z, far_z, slope_x, slope_y;
    near_z = std::max(1, clip_setup.near_z);
    far_z = clip_setup.far_z;
    // Widescreen: the window takes in the picture's margins, which can change in play.
    slope_x = double(clip_setup.half_width + kf::renderer_extra_columns()) / clip_setup.distance;
    slope_y = double(clip_setup.half_height) / clip_setup.distance;
    const std::vector<ClipVertex> whole = polygon;
    polygon = clip_against(polygon, [](const ClipVertex &p) { return p.z - near_z; });
    polygon = clip_against(polygon, [](const ClipVertex &p) { return far_z - p.z; });
    polygon = clip_against(polygon, [](const ClipVertex &p) { return p.z * slope_x - p.x; });
    polygon = clip_against(polygon, [](const ClipVertex &p) { return p.z * slope_x + p.x; });
    polygon = clip_against(polygon, [](const ClipVertex &p) { return p.z * slope_y - p.y; });
    polygon = clip_against(polygon, [](const ClipVertex &p) { return p.z * slope_y + p.y; });
    // The view may turn to what is outside before the next update, and the water shows it. The recorder draws it whole.
    if (polygon.size() < 3 && scene_recorder().draws_beyond_view())
        polygon = whole;
    const std::size_t output_count = std::min<std::size_t>(polygon.size(), 16);
    for (std::size_t i = 0; i < output_count; ++i) {
        const auto &point = polygon[i];
        const std::array<s32, 3> camera = {static_cast<s32>(std::lround(point.x)), static_cast<s32>(std::lround(point.y)),
                                           static_cast<s32>(std::lround(point.z))};
        const auto projected = project_camera(camera, 0);
        auto &out = clip_setup.buffer[i];
        out.sxyz.vx = camera[0];
        out.sxyz.vy = camera[1];
        out.sxyz.vz = projected.depth;
        // The consumer halves this field to obtain the depth-cue factor.
        out.sxyz.pad = projected.depth_cue << 1;
        out.sxy.vx = projected.x;
        out.sxy.vy = projected.y;
        const int u = std::clamp(static_cast<int>(std::lround(point.u)), 0, 255);
        const int v = std::clamp(static_cast<int>(std::lround(point.v)), 0, 255);
        out.txuv = static_cast<short>(u | (v << 8));
        evmx[i] = &out;
    }
    return static_cast<int>(output_count);
}

// The polygon handed to the library to cut, its corners in the order of a quad's.
void record_clipped(std::span<const SVECTOR *const> vertices, std::span<const short *const> uvs) {
    if (!scene_recorder().enabled())
        return;
    std::array<ScenePoint, 4> points;
    std::array<std::array<float, 2>, 4> texels;
    const std::size_t count = std::min({vertices.size(), uvs.size(), points.size()});
    for (std::size_t i = 0; i < count; ++i) {
        points[i] = scene_point(*vertices[i], perspective_transform(*vertices[i]));
        const auto uv = static_cast<u16>(*uvs[i]);
        texels[i] = {static_cast<float>(uv & 0xff) / 256.0f, static_cast<float>(uv >> 8) / 256.0f};
    }
    scene_recorder().clipped(vertices, std::span{points}.first(count), std::span{texels}.first(count));
}

struct Lit {
    std::array<u8, 3> clear, color; // before and after its depth cue
};
Lit light_colors(const SVECTOR &normal, const CVECTOR &base, s16 depth_cue) {
    std::array<s32, 3> illumination;
    const auto dots = rotate(gte.light, normal);
    for (int row = 0; row < 3; ++row)
        illumination[row] = std::clamp<s32>(dots[row], 0, 32767);
    const u8 tint[3] = {base.r, base.g, base.b};
    Lit out{};
    for (int channel = 0; channel < 3; ++channel) {
        int64_t dot = int64_t(static_cast<s32>(static_cast<u32>(gte.back[channel]) << 4)) * 4096;
        for (int light = 0; light < 3; ++light)
            dot += int64_t(gte.color.m[channel][light]) * illumination[light];
        const auto intensity_q4 = std::clamp<int64_t>(dot >> 12, 0, 32767);
        const int64_t color_q16 = int64_t(tint[channel]) * intensity_q4 * 16;
        out.clear[channel] = depth_cue_channel(color_q16, gte.far[channel], 0);
        out.color[channel] = depth_cue_channel(color_q16, gte.far[channel], depth_cue);
    }
    return out;
}

void light_normal(const SVECTOR &normal, const CVECTOR &base, s16 depth_cue, CVECTOR &out) {
    const Lit lit = light_colors(normal, base, depth_cue);
    const std::array<u8, 3> tint = {base.r, base.g, base.b};
    out = {lit.color[0], lit.color[1], lit.color[2], base.cd};
    if (scene_recorder().enabled())
        scene_recorder().lit(&out, {{static_cast<float>(normal.vx), static_cast<float>(normal.vy),
                                     static_cast<float>(normal.vz)}, tint, lit.clear});
}
}

void geometry_blend_light_colors(const LightColors &toward, s32 share_q12) {
    for (std::size_t channel = 0; channel < toward.size(); ++channel)
        for (std::size_t light = 0; light < toward[channel].size(); ++light) {
            const s32 from = gte.color.m[channel][light];
            gte.color.m[channel][light] = static_cast<s16>(from + (((toward[channel][light] - from) * share_q12) >> 12));
        }
}

namespace {
std::string capture_geometry(verdite::ByteWriter &out) {
    out.value(gte);
    return "";
}

std::function<void()> read_geometry(verdite::ByteReader &in) {
    const auto saved = in.value<GeometryState>();
    if (!saved)
        return nullptr;
    return [geometry = *saved] { gte = geometry; };
}
}

const MachinePart geometry_part = {"geometry", capture_geometry, read_geometry};
}

using namespace kf;
using namespace kf::psx;

extern "C" {
void InitGeom(void) {
    gte = {};
    gte.offset_x = 160 << 16;
    gte.offset_y = 120 << 16;
    gte.screen = 1000;
}
void SetGeomOffset(int ofx, int ofy) {
    gte.offset_x = static_cast<s32>(static_cast<u32>(ofx) << 16);
    gte.offset_y = static_cast<s32>(static_cast<u32>(ofy) << 16);
}
void SetGeomScreen(int h) { gte.screen = static_cast<u16>(h); }
void SetTransMatrix(MATRIX *m) {
    for (int i = 0; i < 3; ++i)
        gte.rotation.t[i] = m->t[i];
    const bool moved = std::ranges::equal(last_moved.rounded, gte.rotation.t);
    for (std::size_t i = 0; i < 3; ++i)
        gte.translation[i] = moved ? last_moved.exact[i] : gte.rotation.t[i];
}
void SetRotMatrix(MATRIX *m) {
    gte.rotation = *m;
    SetTransMatrix(m);
}
void SetLightMatrix(MATRIX *m) { gte.light = *m; }
void SetColorMatrix(MATRIX *m) { gte.color = *m; }
void SetBackColor(int r, int g, int b) {
    gte.back[0] = static_cast<s32>(r);
    gte.back[1] = static_cast<s32>(g);
    gte.back[2] = static_cast<s32>(b);
}
void SetFarColor(int r, int g, int b) {
    gte.far[0] = static_cast<s32>(r);
    gte.far[1] = static_cast<s32>(g);
    gte.far[2] = static_cast<s32>(b);
}
void SetFogNear(int a, int h) {
    gte.depth_a = fog_slope(a, h);
    gte.depth_b = 0x01400000;
}

int RotTransPers(SVECTOR *v0, int *sxy, int *p, int *flag) {
    const auto result = perspective_transform(*v0);
    *sxy = static_cast<int>((static_cast<u32>(static_cast<u16>(result.y)) << 16) | static_cast<u16>(result.x));
    *p = result.depth_cue;
    *flag = static_cast<int>(result.flag);
    if (scene_recorder().enabled())
        scene_recorder().projected(sxy, *v0, scene_point(*v0, result));
    return result.depth >> 2;
}

void RotTrans(SVECTOR *v0, VECTOR *v1, int *flag) {
    u32 flags = 0;
    const auto camera = transform(*v0, flags);
    if (scene_recorder().enabled())
        last_moved = {camera, exact_transform(*v0)};
    v1->vx = camera[0];
    v1->vy = camera[1];
    v1->vz = camera[2];
    *flag = static_cast<int>(finish_flags(flags));
}

int NormalClip(int sxy0, int sxy1, int sxy2) {
    const auto x = [](int v) { return int64_t(static_cast<s16>(v & 0xffff)); };
    const auto y = [](int v) { return int64_t(static_cast<s16>((static_cast<u32>(v) >> 16) & 0xffff)); };
    return static_cast<int>(static_cast<s32>(x(sxy0) * y(sxy1) + x(sxy1) * y(sxy2) + x(sxy2) * y(sxy0) -
                                              x(sxy0) * y(sxy2) - x(sxy1) * y(sxy0) - x(sxy2) * y(sxy1)));
}

void DpqColor(CVECTOR *v0, int p, CVECTOR *v1) {
    const auto cue = static_cast<s16>(p);
    *v1 = {depth_cue_channel(int64_t(v0->r) << 16, gte.far[0], cue),
           depth_cue_channel(int64_t(v0->g) << 16, gte.far[1], cue),
           depth_cue_channel(int64_t(v0->b) << 16, gte.far[2], cue), v0->cd};
    if (scene_recorder().enabled())
        scene_recorder().fogged(v0, v1);
}

void NormalColorCol(SVECTOR *v0, CVECTOR *v1, CVECTOR *v2) { light_normal(*v0, *v1, 0, *v2); }
void NormalColorCol3(SVECTOR *v0, SVECTOR *v1, SVECTOR *v2, CVECTOR *v3, CVECTOR *v4, CVECTOR *v5, CVECTOR *v6) {
    light_normal(*v0, *v3, 0, *v4);
    light_normal(*v1, *v3, 0, *v5);
    light_normal(*v2, *v3, 0, *v6);
}
void NormalColorDpq(SVECTOR *v0, CVECTOR *v1, int p, CVECTOR *v2) {
    light_normal(*v0, *v1, static_cast<s16>(p), *v2);
}
void NormalColorDpq3(SVECTOR *v0, SVECTOR *v1, SVECTOR *v2, CVECTOR *v3, int p, CVECTOR *v4, CVECTOR *v5,
                     CVECTOR *v6) {
    light_normal(*v0, *v3, static_cast<s16>(p), *v4);
    light_normal(*v1, *v3, static_cast<s16>(p), *v5);
    light_normal(*v2, *v3, static_cast<s16>(p), *v6);
}

MATRIX *ScaleMatrix(MATRIX *m, VECTOR *v) {
    const s32 axes[3] = {static_cast<s32>(v->vx), static_cast<s32>(v->vy), static_cast<s32>(v->vz)};
    for (int row = 0; row < 3; ++row)
        for (int column = 0; column < 3; ++column) {
            const u32 product = static_cast<u32>(static_cast<s32>(m->m[row][column])) * static_cast<u32>(axes[column]);
            m->m[row][column] = static_cast<short>(static_cast<s32>(product) >> 12);
        }
    return m;
}
MATRIX *MulMatrix0(MATRIX *m0, MATRIX *m1, MATRIX *m2) {
    multiply(*m0, *m1, *m2);
    return m2;
}
MATRIX *MulMatrix(MATRIX *m0, MATRIX *m1) {
    multiply(*m0, *m1, *m0);
    return m0;
}
MATRIX *MulMatrix2(MATRIX *m0, MATRIX *m1) {
    multiply(*m0, *m1, *m1);
    return m1;
}

MATRIX *RotMatrix(SVECTOR *r, MATRIX *m) {
    const s32 cx = cosine(r->vx), cy = cosine(r->vy), cz = cosine(r->vz);
    const s32 sx = sine(r->vx), sy = sine(r->vy), sz = sine(r->vz);
    const s32 negative_cz_sy = (-cz * sy) >> 12;
    const s32 negative_sz_sy = (-sz * sy) >> 12;
    m->m[0][0] = static_cast<short>((cz * cy) >> 12);
    m->m[0][1] = static_cast<short>((-sz * cy) >> 12);
    m->m[0][2] = static_cast<short>(sy);
    m->m[1][0] = static_cast<short>(((sz * cx) >> 12) - ((negative_cz_sy * sx) >> 12));
    m->m[1][1] = static_cast<short>(((cz * cx) >> 12) + ((negative_sz_sy * sx) >> 12));
    m->m[1][2] = static_cast<short>((-cy * sx) >> 12);
    m->m[2][0] = static_cast<short>(((sz * sx) >> 12) + ((negative_cz_sy * cx) >> 12));
    m->m[2][1] = static_cast<short>(((cz * sx) >> 12) - ((negative_sz_sy * cx) >> 12));
    m->m[2][2] = static_cast<short>((cy * cx) >> 12);
    return m;
}

VECTOR *ApplyMatrix(MATRIX *m, SVECTOR *v0, VECTOR *v1) {
    const auto rotated = rotate(*m, *v0);
    v1->vx = rotated[0];
    v1->vy = rotated[1];
    v1->vz = rotated[2];
    return v1;
}

void InitClip(EVECTOR *evbfad, int hw, int vw, int h, int near_z, int far_z) {
    clip_setup = {evbfad, static_cast<s32>(hw / 2), static_cast<s32>(vw / 2), static_cast<s32>(h > 0 ? h : 1),
                  static_cast<s32>(near_z), static_cast<s32>(far_z)};
}

// The library's exact clipping arithmetic is not reproduced: polygons are clipped
// in camera space against the near plane and a window of hw x vw at distance h.
int Clip3FTP(SVECTOR *v0, SVECTOR *v1, SVECTOR *v2, short *uv0, short *uv1, short *uv2, EVECTOR **evmx) {
    const SVECTOR *vertices[3] = {v0, v1, v2};
    const short *uvs[3] = {uv0, uv1, uv2};
    record_clipped(vertices, uvs);
    return clip_polygon(vertices, uvs, 3, evmx);
}

int Clip4FTP(SVECTOR *v0, SVECTOR *v1, SVECTOR *v2, SVECTOR *v3, short *uv0, short *uv1, short *uv2, short *uv3,
              EVECTOR **evmx) {
    const std::array<const SVECTOR *, 4> corners = {v0, v1, v2, v3};
    const std::array<const short *, 4> texels = {uv0, uv1, uv2, uv3};
    record_clipped(corners, texels);
    // Quads use the library's vertex order 0, 1, 3, 2 around the perimeter.
    const SVECTOR *vertices[4] = {v0, v1, v3, v2};
    const short *uvs[4] = {uv0, uv1, uv3, uv2};
    return clip_polygon(vertices, uvs, 4, evmx);
}

int rsin(int a) { return sine(a); }
int rcos(int a) { return cosine(a); }

int catan(int a) {
    // Approximation pending the library's table-driven arctangent.
    return static_cast<int>(std::lround(std::atan(a / 4096.0) * 2048.0 / 3.14159265358979323846));
}

int SquareRoot0(int a) { return static_cast<int>(square_root_scaled(static_cast<u32>(a), 12)); }
int SquareRoot12(int a) { return static_cast<int>(square_root_scaled(static_cast<u32>(a), 6)); }
}

// Game thread: GAME's HUD models (render_active_model_rows).
extern "C" int kf_hook_hud_shift(int x) {
    constexpr int centre_column = 160;
    const int margin = kf::renderer_extra_columns();
    if (margin == 0 || !kf::settings().display.hud_at_edges)
        return 0;
    return x < centre_column ? -margin : margin;
}

// GAME's drawing (kf/platform/game_hooks.h), on the game thread.
extern "C" {
void kf_hook_scene_begin(const void *position, const void *rotation, const void *view) {
    CameraPose camera{};
    camera.position = *static_cast<const VECTOR *>(position);
    camera.rotation = *static_cast<const SVECTOR *>(rotation);
    camera.view = *static_cast<const MATRIX *>(view);
    constexpr float q16 = 65536.0f;
    camera.projection.center_x = static_cast<float>(gte.offset_x) / q16;
    camera.projection.center_y = static_cast<float>(gte.offset_y) / q16;
    camera.projection.distance = static_cast<float>(gte.screen);
    scene_recorder().begin(camera);
}

void kf_hook_drawing(enum KfDrawn what, int slot, int model) {
    const PartOwner owner = part_owner(what, slot, model);
    switch (what) {
    case KF_DRAWN_VIEW: scene_recorder().drawing(DrawnSpace::view, {}); return;
    case KF_DRAWN_SKY: scene_recorder().drawing(DrawnSpace::backdrop, {}); return;
    case KF_DRAWN_MAP: scene_recorder().drawing(DrawnSpace::world, {}); return;
    case KF_DRAWN_WEAPON:
    case KF_DRAWN_HUD: scene_recorder().drawing(DrawnSpace::view, owner); return;
    case KF_DRAWN_CREATURE:
    case KF_DRAWN_OBJECT:
    case KF_DRAWN_EFFECT:
    case KF_DRAWN_PLACED: scene_recorder().drawing(DrawnSpace::world, owner); return;
    }
}

void kf_hook_tile_place(int cell_x, int height, int cell_z, int quarter_turns) {
    constexpr int side = static_cast<int>(map_tile_side);
    scene_recorder().tile_at({{cell_x * side + side / 2, height, cell_z * side + side / 2}, quarter_turns});
}

void kf_hook_tile(const struct KfTileLight *around, int near_tile) {
    std::array<TileLight, 9> lights{};
    for (std::size_t i = 0; i < lights.size(); ++i) {
        const KfTileLight &light = around[i];
        if (!light.record)
            continue;
        MATRIX color{};
        std::memcpy(color.m, light.color_matrix, sizeof color.m); // the record has no translation
        lights[i] = {light.record, color,
                     {light.ambient[0], light.ambient[1], light.ambient[2]}, tile_fog(light.fog_near, near_tile != 0)};
    }
    scene_recorder().tile(lights);
}

void kf_hook_vertices(const void *vertices, int count, enum KfFogCurve fog) {
    const std::span posed(static_cast<const SVECTOR *>(vertices), static_cast<std::size_t>(std::max(count, 0)));
    const FogCurve curve = fog == KF_FOG_BENT ? FogCurve::bent : fog == KF_FOG_SHIFTED ? FogCurve::shifted : FogCurve::none;
    scene_recorder().vertices(posed, curve, gte);
}

void kf_hook_vertices_on_screen(const void *vertices, int count, const void *projected, int stride) {
    scene_recorder().vertices_on_screen({static_cast<const SVECTOR *>(vertices), static_cast<std::size_t>(std::max(count, 0))},
                                        {projected, static_cast<std::size_t>(stride)}, gte);
}

int kf_hook_face_away(const void *a, const void *b, const void *c, const void *d) {
    const std::array<const void *, 4> corners = {a, b, c, d};
    if (const std::optional<bool> away = scene_recorder().turned_away(std::span{corners}.first(d ? 4 : 3)))
        return *away;
    const auto word = [](const void *corner) { // a ScreenVertex starts with its x and y
        int xy;
        std::memcpy(&xy, corner, sizeof xy);
        return xy;
    };
    return NormalClip(word(a), word(b), word(c)) <= 0;
}

int kf_hook_clipped_face_away(int xy0, int xy1, int xy2) {
    return scene_recorder().clipped_turned_away().value_or(NormalClip(xy0, xy1, xy2) <= 0);
}

int kf_hook_model_depth(int depth, int bias) {
    if (depth > 0)
        return depth + bias;
    return scene_recorder().draws_beyond_view() ? std::max(bias, 0) : -1;
}

void kf_hook_face(const void *packet, const void *a, const void *b, const void *c, const void *d) {
    const std::array<const void *, 4> corners = {a, b, c, d};
    scene_recorder().face(packet, std::span{corners}.first(d ? 4 : 3), gte);
}

void kf_hook_clipped_face(const void *packet, int first, const void *shade) {
    if (first)
        scene_recorder().clipped_face(packet, shade, gte);
    else
        scene_recorder().clipped_rest(packet);
}
}
