#pragma once

// Spherical-head model (Brown & Duda, 1998) for the horizontal plane.
// Each ear gets a delay and a first-order head-shadow shelf. The shelf is
// normalised to the frontal direction, so a source straight ahead passes
// through flat and only the difference from the front colours each ear.

#include <algorithm>
#include <cmath>

namespace space {

constexpr double kPi = 3.14159265358979323846;
constexpr double kSpeedOfSound = 343.0; // m/s
constexpr double kHeadRadius = 0.0875;  // m

// Broadband level drop of the far ear at 90 degrees and full depth.
// It keeps the image readable on loudspeakers, where low frequencies
// otherwise carry no level difference at all.
constexpr double kFarEarDropDb = 6.0;

// The model's shelf boosts the near ear all the way to Nyquist, which a real
// head does not. Only this share of the boost is kept.
constexpr double kNearBoostShare = 0.5;

// Shelf coefficient alpha for an angle theta (radians) between the source
// direction and the ear axis. 2 means +6 dB at high frequencies, 0.1 means -20 dB.
inline double shadowAlpha(double theta)
{
    constexpr double aMin = 0.1;
    constexpr double thetaMin = 150.0 * kPi / 180.0;
    return (1.0 + aMin / 2.0) + (1.0 - aMin / 2.0) * std::cos(theta / thetaMin * kPi);
}

// Arrival time at the ear relative to the head centre, in seconds (Woodworth).
inline double earDelaySeconds(double theta)
{
    const double ac = kHeadRadius / kSpeedOfSound;
    if (theta < kPi / 2.0)
        return -ac * std::cos(theta);
    return ac * (theta - kPi / 2.0);
}

inline double frontalAlpha() { return shadowAlpha(kPi / 2.0); }

struct EarPose
{
    double delaySeconds = 0; // relative to head centre, may be negative
    double alpha = 1;        // shelf coefficient, frontalAlpha() means flat
    double gain = 1;         // broadband gain
};

struct HeadPose
{
    EarPose ear[2]; // 0 = left, 1 = right
};

// lateralDeg: -90 (hard left) .. +90 (hard right).
// depth: 0 = no head cues (both ears identical), 1 = full model.
inline HeadPose headPose(double lateralDeg, double depth)
{
    const double phi = std::clamp(lateralDeg, -90.0, 90.0) * kPi / 180.0;
    const double a0 = frontalAlpha();
    const double s = std::sin(phi);

    HeadPose pose;
    for (int e = 0; e < 2; ++e)
    {
        const double earAngle = (e == 0 ? -kPi / 2.0 : kPi / 2.0);
        const double theta = std::abs(phi - earAngle);

        double alpha = shadowAlpha(theta);
        if (alpha > a0)
            alpha = a0 + (alpha - a0) * kNearBoostShare;

        const double awayFromEar = (e == 0 ? s : -s); // > 0 when this is the far ear
        const double dropDb = depth * kFarEarDropDb * std::max(0.0, awayFromEar);

        pose.ear[e].delaySeconds = depth * earDelaySeconds(theta);
        pose.ear[e].alpha = a0 + depth * (alpha - a0);
        pose.ear[e].gain = std::pow(10.0, -dropDb / 20.0);
    }
    return pose;
}

// First-order head-shadow shelf, bilinear transform of
// H(s) = (1 + alpha s / beta) / (1 + alpha0 s / beta), beta = 2c/a.
// Unity at DC; alpha/alpha0 at Nyquist.
struct ShelfCoeffs
{
    float b0 = 1, b1 = 0, a1 = 0;

    static ShelfCoeffs make(double alpha, double sampleRate)
    {
        const double beta = 2.0 * kSpeedOfSound / kHeadRadius;
        const double k = 2.0 * sampleRate / beta;
        const double na = alpha * k;
        const double nb = frontalAlpha() * k;
        ShelfCoeffs c;
        c.b0 = (float) ((1.0 + na) / (1.0 + nb));
        c.b1 = (float) ((1.0 - na) / (1.0 + nb));
        c.a1 = (float) ((1.0 - nb) / (1.0 + nb));
        return c;
    }
};

} // namespace space
