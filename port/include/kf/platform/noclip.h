#ifndef KF_PLATFORM_NOCLIP_H
#define KF_PLATFORM_NOCLIP_H

// Noclip flight's arithmetic: where the player goes, and the cinematic camera
// that trails the input. The flight keeps its own position, since the game's
// floor rewrites the player's height every update; debug_tools.h puts it into
// the game. No game or host calls, so it tests on its own.

#include <kf/platform/types.h>

namespace kf {
struct FlightPoint {
    double x, y, z; // the game's units; y grows downward
};
// What the player asks for, each -1..1.
struct FlightInput {
    float forward; // where the camera points, pitch included
    float strafe;  // right, level
    float rise;    // up, whatever the camera does
    bool fast;
};
struct FlightOptions {
    float speed_per_s = 7000.0f; // debug.noclip_speed: units a second
    float fast_multiplier = 4.0f; // debug.noclip_fast
    bool invert_rise = false;    // debug.noclip_invert_vertical
    bool invert_strafe = false;  // debug.noclip_invert_strafe
    float glide_s = 0.35f;       // debug.noclip_glide_s: the cinematic camera's flight, building up and coasting down
    float trail_s = 0.25f;       // debug.noclip_trail_s: and how far its view trails the input
};
// View angles, 4096 a turn, -2048..2047: pitch grows looking down, yaw turning left.
struct ViewAngles {
    s32 pitch, yaw;
};

// The point inside the 80x80 tile map: outside it the game has no floor or
// objects to look up.
FlightPoint flight_bounded(FlightPoint point);

class NoclipFlight {
public:
    // Starts from here with no glide: on taking off, and after anything else
    // moved the player.
    void begin(FlightPoint at);
    // The next position after elapsed_s. glide_s is the time the velocity takes
    // to reach 63% of what the input asks; 0 follows it at once.
    FlightPoint step(const FlightInput &input, ViewAngles view, const FlightOptions &options, double glide_s,
                     double elapsed_s);

private:
    FlightPoint at_{}, velocity_per_s_{};
};

// The view trailing the input. The game adds each update's turn to the angle it
// finds, so the input is the difference from what step last returned.
class TrailingView {
public:
    void reset() { started_ = false; }
    // The angles to show, given the game's angles after its own turn.
    ViewAngles step(ViewAngles turned, double trail_s, double elapsed_s);

private:
    bool started_ = false;
    double target_yaw_ = 0, target_pitch_ = 0, shown_yaw_ = 0, shown_pitch_ = 0;
    ViewAngles last_{};
};
}

#endif // KF_PLATFORM_NOCLIP_H
