#include <kf/platform/icon_pose.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <vector>

namespace kf {
namespace {
constexpr double unity = 4096;
constexpr int full_turn = 4096;
constexpr int item_tip = 0x140;       // what an item is tipped toward the eye (28 degrees)
constexpr int edge_turn = 0xc0;       // a blade turned off flat so its edge shows (17 degrees)
constexpr double weapon_reach = 1.45; // a weapon's length, in the card's diagonals
constexpr double focus_inset = 0.3;   // the point framed, this far along from the naming end
constexpr double focus_shift = 0.05;  // and this far, in diagonals, toward that end's corner
constexpr double item_zoom = 1.3;     // anything else, this much larger than fits

using Direction = std::array<double, 3>;
struct Turned {
    double x, y;
};
struct Range {
    double least = std::numeric_limits<double>::max(), most = std::numeric_limits<double>::lowest();
    void take(double value) {
        least = std::min(least, value);
        most = std::max(most, value);
    }
    [[nodiscard]] double length() const { return most - least; }
    [[nodiscard]] double middle() const { return (least + most) / 2; }
};
struct Extent {
    Range x, y;
};

Turned turned(const TurnMatrix &turn, const ModelPoint &point) {
    return {(turn[0] * point.x + turn[1] * point.y + turn[2] * point.z) / unity,
            (turn[3] * point.x + turn[4] * point.y + turn[5] * point.z) / unity};
}

Extent extent(std::span<const ModelPoint> points, const TurnMatrix &turn) {
    Extent whole;
    for (const ModelPoint &point : points) {
        const Turned at = turned(turn, point);
        whole.x.take(at.x);
        whole.y.take(at.y);
    }
    return whole;
}

int fixed(double value) { return static_cast<int>(std::lround(value * unity)); }

struct Angle {
    int cosine, sine;
    explicit Angle(int angle)
        : cosine(fixed(std::cos(angle * 2 * std::numbers::pi / full_turn))),
          sine(fixed(std::sin(angle * 2 * std::numbers::pi / full_turn))) {}
};
constexpr int one = 4096;
TurnMatrix about_x(int angle) {
    const Angle a(angle);
    return {one, 0, 0, 0, a.cosine, -a.sine, 0, a.sine, a.cosine};
}
TurnMatrix about_y(int angle) {
    const Angle a(angle);
    return {a.cosine, 0, a.sine, 0, one, 0, -a.sine, 0, a.cosine};
}
TurnMatrix about_z(int angle) {
    const Angle a(angle);
    return {a.cosine, -a.sine, 0, a.sine, a.cosine, 0, 0, 0, one};
}

double dot(const Direction &a, const Direction &b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Direction cross(const Direction &a, const Direction &b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
Direction unit(const Direction &a) {
    const double length = std::sqrt(dot(a, a));
    return length == 0 ? Direction{0, 1, 0} : Direction{a[0] / length, a[1] / length, a[2] / length};
}
Direction between(const ModelPoint &from, const ModelPoint &to) {
    return {static_cast<double>(to.x) - from.x, static_cast<double>(to.y) - from.y, static_cast<double>(to.z) - from.z};
}

// The line through the two corners farthest apart: a weapon's length, pommel to point.
Direction longest_line(std::span<const ModelPoint> points) {
    double longest = 0;
    Direction line = {0, 1, 0};
    for (std::size_t i = 0; i < points.size(); ++i)
        for (std::size_t j = i + 1; j < points.size(); ++j) {
            const Direction apart = between(points[i], points[j]);
            if (dot(apart, apart) > longest) {
                longest = dot(apart, apart);
                line = apart;
            }
        }
    return unit(line);
}

// The direction across along in which the corners spread least: a blade's thickness.
Direction thinnest_across(std::span<const ModelPoint> points, const Direction &along) {
    constexpr int steps = 360; // over half a turn, which has every line
    const Direction seed = std::abs(along[0]) < 0.9 ? Direction{1, 0, 0} : Direction{0, 1, 0};
    const Direction a = unit(cross(along, seed)), b = cross(along, a);
    double thinnest = std::numeric_limits<double>::max();
    Direction found = a;
    for (int step = 0; step < steps; ++step) {
        const double angle = step * std::numbers::pi / steps;
        Direction across{};
        for (std::size_t axis = 0; axis < across.size(); ++axis)
            across[axis] = a[axis] * std::cos(angle) + b[axis] * std::sin(angle);
        double sum = 0, squares = 0;
        for (const ModelPoint &point : points) {
            const double at = dot(across, between({}, point));
            sum += at;
            squares += at * at;
        }
        const double spread = squares - sum * sum / static_cast<double>(points.size());
        if (spread < thinnest) {
            thinnest = spread;
            found = across;
        }
    }
    return found;
}

// The turn that stands a weapon on its length, the flat of it to the eye. The models
// are not drawn along their own axes: the dagger lies diagonally in its.
TurnMatrix flat_to_eye(std::span<const ModelPoint> points) {
    const Direction along = longest_line(points), thick = thinnest_across(points, along), across = cross(along, thick);
    return {fixed(across[0]), fixed(across[1]), fixed(across[2]), fixed(along[0]), fixed(along[1]),
            fixed(along[2]),  fixed(thick[0]),  fixed(thick[1]),  fixed(thick[2])};
}

// Whether the stood weapon's wide end is at the top: the end its broadest place is
// nearer, a guard or a head. main compares the two end fifths, but the guards of the
// dagger and most swords are further in, so it stands those on their points.
bool wide_end_at_top(std::span<const ModelPoint> points, const TurnMatrix &stood) {
    const Range height = extent(points, stood).y;
    const auto by_height = [&](const ModelPoint &a, const ModelPoint &b) { return turned(stood, a).y < turned(stood, b).y; };
    const double axis = turned(stood, *std::ranges::min_element(points, by_height)).x;
    const auto out = [&](const ModelPoint &point) { return std::abs(turned(stood, point).x - axis); };
    const ModelPoint broadest = *std::ranges::max_element(points, {}, out);
    return turned(stood, broadest).y < height.middle();
}

double fitting_scale(const Extent &whole, double width, double height) {
    return std::min(width / std::max(1.0, whole.x.length()), height / std::max(1.0, whole.y.length()));
}
} // namespace

TurnMatrix product(const TurnMatrix &a, const TurnMatrix &b) {
    TurnMatrix result{};
    for (std::size_t row = 0; row < 3; ++row)
        for (std::size_t column = 0; column < 3; ++column)
            result[row * 3 + column] = (a[row * 3] * b[column] + a[row * 3 + 1] * b[3 + column] +
                                        a[row * 3 + 2] * b[6 + column]) >> 12;
    return result;
}

IconPose weapon_pose(std::span<const ModelPoint> points, double width, double height, NamingEnd end) {
    const TurnMatrix stood = product(about_y(edge_turn), flat_to_eye(points));
    // Its top laid along the card's diagonal, toward the top right.
    int roll = static_cast<int>(std::lround(std::atan2(width, height) * full_turn / (2 * std::numbers::pi)));
    if (wide_end_at_top(points, stood) != (end == NamingEnd::head))
        roll += full_turn / 2;
    const TurnMatrix turn = product(about_z(roll), stood);

    const double diagonal = std::hypot(width, height);
    const Turned along = {width / diagonal, -height / diagonal}, across = {height / diagonal, width / diagonal};
    Range length, breadth;
    for (const ModelPoint &point : points) {
        const Turned at = turned(turn, point);
        length.take(at.x * along.x + at.y * along.y);
        breadth.take(at.x * across.x + at.y * across.y);
    }
    // As long as weapon_reach, unless it would be too broad for the card's chord across the diagonal.
    const double room = diagonal * std::min(width / height, height / width);
    const double scale = std::max(std::min(weapon_reach * diagonal / std::max(1.0, length.length()),
                                           room / std::max(1.0, breadth.length())),
                                  fitting_scale(extent(points, turn), width, height));
    const double toward = end == NamingEnd::head ? 1 : -1;
    const double focus = end == NamingEnd::head ? length.most - focus_inset * length.length()
                                                : length.least + focus_inset * length.length();
    const double shift = toward * focus_shift * diagonal;
    return {turn, scale, focus * along.x + breadth.middle() * across.x, focus * along.y + breadth.middle() * across.y,
            shift * along.x, shift * along.y};
}

IconPose item_pose(std::span<const ModelPoint> points, double width, double height) {
    constexpr int yaw_step = 0x80;
    TurnMatrix best{};
    double largest = -1;
    for (int yaw = 0; yaw < full_turn; yaw += yaw_step) {
        const TurnMatrix turn = product(about_x(item_tip), about_y(yaw));
        const Extent whole = extent(points, turn);
        const double area = whole.x.length() * whole.y.length();
        if (area > largest + 1e-6) {
            largest = area;
            best = turn;
        }
    }
    const Extent whole = extent(points, best);
    return {best, fitting_scale(whole, width, height) * item_zoom, whole.x.middle(), whole.y.middle(), 0, 0};
}
} // namespace kf
