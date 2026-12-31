#pragma once

// Four floats at a time. GCC and Clang turn this into SSE or NEON by themselves; any other compiler gets plain loops.

#include <cstring>

namespace downspout::nodal {

#if defined(__GNUC__) || defined(__clang__)
using Vec4 = float __attribute__((vector_size(16)));
[[nodiscard]] inline Vec4 all(const float x) { return Vec4 {x, x, x, x}; }
#else
struct Vec4 { float v[4]; };
[[nodiscard]] inline Vec4 all(const float x) { return {{x, x, x, x}}; }
[[nodiscard]] inline Vec4 operator+(const Vec4 a, const Vec4 b) { Vec4 o; for (int i = 0; i < 4; ++i) o.v[i] = a.v[i] + b.v[i]; return o; }
[[nodiscard]] inline Vec4 operator-(const Vec4 a, const Vec4 b) { Vec4 o; for (int i = 0; i < 4; ++i) o.v[i] = a.v[i] - b.v[i]; return o; }
[[nodiscard]] inline Vec4 operator*(const Vec4 a, const Vec4 b) { Vec4 o; for (int i = 0; i < 4; ++i) o.v[i] = a.v[i] * b.v[i]; return o; }
#endif

[[nodiscard]] inline Vec4 load(const float* p) { Vec4 v; std::memcpy(&v, p, sizeof v); return v; }
inline void store(float* p, const Vec4 v) { std::memcpy(p, &v, sizeof v); }

}  // namespace downspout::nodal
