#pragma once

// Where the source stands, from the two points A and B and the Position between them.
//   Free:   the source stands at A; Position is not used.
//   Circle: A to B around the listener: azimuth and distance each move evenly.
//   Line:   A to B in a straight line, seen from the listener.
// Azimuth runs -90 (left) .. +90 (right), so both points, and every point between them, stay in front.
// The points are the ear's own, or, with the path kept in the room, about the room's reference point
// (where the ear sits by default; see seenFromEar and space::Room).

#include <algorithm>
#include <cmath>

namespace space {

enum class PathMode { Free = 0, Circle = 1, Line = 2 };

constexpr double kMinDistance = 0.3;  // m, the nearest the source may come
constexpr double kMaxDistance = 20.0; // m

struct PathPoint
{
    double azimuthDeg = 0.0;
    double distance = 1.5;
};

inline PathPoint pointOnPath(PathMode mode, PathPoint a, PathPoint b, double position)
{
    const double t = std::clamp(position, 0.0, 1.0);
    if (mode == PathMode::Free)
        return a;
    if (mode == PathMode::Circle)
        return { a.azimuthDeg + t * (b.azimuthDeg - a.azimuthDeg), a.distance + t * (b.distance - a.distance) };

    constexpr double kDegToRad = 3.14159265358979323846 / 180.0;
    const double ax = a.distance * std::sin(a.azimuthDeg * kDegToRad), ay = a.distance * std::cos(a.azimuthDeg * kDegToRad);
    const double bx = b.distance * std::sin(b.azimuthDeg * kDegToRad), by = b.distance * std::cos(b.azimuthDeg * kDegToRad);
    const double x = ax + t * (bx - ax), y = std::max(0.0, ay + t * (by - ay));
    const double d = std::hypot(x, y);
    if (d < 1e-9)
        return { 0.0, kMinDistance };
    return { std::clamp(std::atan2(x, y) / kDegToRad, -90.0, 90.0), std::clamp(d, kMinDistance, kMaxDistance) };
}

// The point p, given about a reference point that stands dx metres to the right of the ear and dy metres in
// front of it, as the ear sees it. Only the front half exists: a point behind the ear lands on its side.
inline PathPoint seenFromEar(PathPoint p, double dx, double dy)
{
    constexpr double kDegToRad = 3.14159265358979323846 / 180.0;
    const double x = dx + p.distance * std::sin(p.azimuthDeg * kDegToRad);
    const double y = std::max(0.0, dy + p.distance * std::cos(p.azimuthDeg * kDegToRad));
    const double d = std::hypot(x, y);
    if (d < 1e-9)
        return { 0.0, kMinDistance };
    return { std::clamp(std::atan2(x, y) / kDegToRad, -90.0, 90.0), std::clamp(d, kMinDistance, kMaxDistance) };
}

} // namespace space
