// SPDX-License-Identifier: Apache-2.0
// How something is turned, without the trouble of its three angles: near the vertical they jump although it hardly moves, and far from
// level what each one adds depends on the others. Angles in radians, in the order of the game: yaw, then pitch, then roll.
#pragma once

#include <algorithm>
#include <cmath>

namespace scarlett::turns {

struct Angles { double pitch = 0, roll = 0, yaw = 0; };
/// Around which line of the world it turns, as long as the angle.
struct Spin {
    double x = 0, y = 0, z = 0;
    double Size() const { return std::sqrt(x * x + y * y + z * z); }
};
/// Where its right, its front and its top point, one in each column.
struct Frame { double m[3][3]; };

inline Frame FrameOf(const Angles& a) {
    const double sp = std::sin(a.pitch), cp = std::cos(a.pitch), sr = std::sin(a.roll), cr = std::cos(a.roll), sy = std::sin(a.yaw), cy = std::cos(a.yaw);
    return Frame{{{cy * cr - sy * sp * sr, -sy * cp, cy * sr + sy * sp * cr},
                  {sy * cr + cy * sp * sr, cy * cp, sy * sr - cy * sp * cr},
                  {-cp * sr, sp, cp * cr}}};
}

inline Angles AnglesOf(const Frame& f) {
    Angles a;
    const double level = std::hypot(f.m[0][1], f.m[1][1]);
    a.pitch = std::atan2(f.m[2][1], level);
    if (level > 1e-4) {
        a.yaw = std::atan2(-f.m[0][1], f.m[1][1]);
        a.roll = std::atan2(-f.m[2][0], f.m[2][2]);
    } else {
        a.yaw = std::atan2(f.m[1][0], f.m[0][0]);  // straight up or down, where turning and rolling are the same
    }
    return a;
}

/// The shortest way from one to the other.
inline Spin Between(const Frame& from, const Frame& to) {
    double d[3][3]{};
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) for (int k = 0; k < 3; ++k) d[i][j] += to.m[i][k] * from.m[j][k];
    Spin s{(d[2][1] - d[1][2]) / 2, (d[0][2] - d[2][0]) / 2, (d[1][0] - d[0][1]) / 2};
    const double sine = s.Size(), cosine = (d[0][0] + d[1][1] + d[2][2] - 1) / 2, angle = std::atan2(sine, cosine);
    if (sine > 1e-6) return Spin{s.x / sine * angle, s.y / sine * angle, s.z / sine * angle};
    if (cosine > 0) return Spin{};
    // Half a turn: any column of the sum says around what.
    int most = 0;
    for (int i = 1; i < 3; ++i) if (d[i][i] > d[most][most]) most = i;
    s = Spin{d[0][most] + (most == 0), d[1][most] + (most == 1), d[2][most] + (most == 2)};
    const double long_ = (std::max)(1e-9, s.Size()), half = 3.14159265358979323846 / long_;
    return Spin{s.x * half, s.y * half, s.z * half};
}

inline Frame Turned(const Frame& f, const Spin& s) {
    const double angle = s.Size();
    if (angle < 1e-9) return f;
    const double x = s.x / angle, y = s.y / angle, z = s.z / angle, c = std::cos(angle), n = std::sin(angle), v = 1 - c;
    const double r[3][3] = {{c + x * x * v, x * y * v - z * n, x * z * v + y * n}, {y * x * v + z * n, c + y * y * v, y * z * v - x * n}, {z * x * v - y * n, z * y * v + x * n, c + z * z * v}};
    Frame out{};
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) for (int k = 0; k < 3; ++k) out.m[i][j] += r[i][k] * f.m[k][j];
    return out;
}

inline Angles Mix(const Angles& a, const Angles& b, double k) {
    const Frame from = FrameOf(a);
    const Spin s = Between(from, FrameOf(b));
    return AnglesOf(Turned(from, Spin{s.x * k, s.y * k, s.z * k}));
}

}  // namespace scarlett::turns
