#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>

#include <algorithm>
#include <array>
#include <optional>

namespace games::nfs::rivals {
    /// Frostbite `LinearTransform`: three basis rows (right, up, forward) and a translation row,
    /// each a 16-byte vector whose fourth lane is padding. Same layout as an entity's root
    /// transform in its component collection.
    struct alignas(16) LinearTransform {
        // NOLINTBEGIN(misc-non-private-member-variables-in-classes)
        std::array<float, 4> right {};
        std::array<float, 4> up {};
        std::array<float, 4> forward {};
        std::array<float, 4> trans {};
        // NOLINTEND(misc-non-private-member-variables-in-classes)
    };
    static_assert(sizeof(LinearTransform) == 64);

    /// Bit pattern the race vehicle stores in the translation's fourth lane of its
    /// `RaceVehicleTransform` property to mark the transform as world space.
    inline constexpr std::uint32_t k_world_space_marker = 0xAFAFAFAF;

    /// Unit quaternion.
    struct Quat {
        // NOLINTBEGIN(misc-non-private-member-variables-in-classes)
        float x {};
        float y {};
        float z {};
        float w {1.0F};
        // NOLINTEND(misc-non-private-member-variables-in-classes)
    };

    /// Rotation of the basis rows of `t` as a unit quaternion. The rows must be orthonormal.
    [[nodiscard]] inline auto quat_from_rows(const LinearTransform &t) -> Quat {
        const float m00   = t.right.at(0);
        const float m01   = t.right.at(1);
        const float m02   = t.right.at(2);
        const float m10   = t.up.at(0);
        const float m11   = t.up.at(1);
        const float m12   = t.up.at(2);
        const float m20   = t.forward.at(0);
        const float m21   = t.forward.at(1);
        const float m22   = t.forward.at(2);
        const float trace = m00 + m11 + m22;
        if (trace > 0.0F) {
            const float s = std::sqrt(trace + 1.0F) * 2.0F;
            return {.x = (m21 - m12) / s, .y = (m02 - m20) / s, .z = (m10 - m01) / s, .w = s / 4.0F};
        }
        if (m00 > m11 && m00 > m22) {
            const float s = std::sqrt(1.0F + m00 - m11 - m22) * 2.0F;
            return {.x = s / 4.0F, .y = (m01 + m10) / s, .z = (m02 + m20) / s, .w = (m21 - m12) / s};
        }
        if (m11 > m22) {
            const float s = std::sqrt(1.0F + m11 - m00 - m22) * 2.0F;
            return {.x = (m01 + m10) / s, .y = s / 4.0F, .z = (m12 + m21) / s, .w = (m02 - m20) / s};
        }
        const float s = std::sqrt(1.0F + m22 - m00 - m11) * 2.0F;
        return {.x = (m02 + m20) / s, .y = (m12 + m21) / s, .z = s / 4.0F, .w = (m10 - m01) / s};
    }

    /// Writes the rotation `q` into the basis rows of `t`, leaving its translation and the
    /// padding lanes alone. Inverse of `quat_from_rows`.
    inline void rows_from_quat(const Quat &q, LinearTransform &t) {
        const float xx  = q.x * q.x;
        const float yy  = q.y * q.y;
        const float zz  = q.z * q.z;
        const float xy  = q.x * q.y;
        const float xz  = q.x * q.z;
        const float yz  = q.y * q.z;
        const float xw  = q.x * q.w;
        const float yw  = q.y * q.w;
        const float zw  = q.z * q.w;
        t.right.at(0)   = 1.0F - (2.0F * (yy + zz));
        t.right.at(1)   = 2.0F * (xy - zw);
        t.right.at(2)   = 2.0F * (xz + yw);
        t.up.at(0)      = 2.0F * (xy + zw);
        t.up.at(1)      = 1.0F - (2.0F * (xx + zz));
        t.up.at(2)      = 2.0F * (yz - xw);
        t.forward.at(0) = 2.0F * (xz - yw);
        t.forward.at(1) = 2.0F * (yz + xw);
        t.forward.at(2) = 1.0F - (2.0F * (xx + yy));
    }

    /// Dot product of two quaternions.
    [[nodiscard]] constexpr auto dot(const Quat &a, const Quat &b) -> float {
        return (a.x * b.x) + (a.y * b.y) + (a.z * b.z) + (a.w * b.w);
    }

    /// Spherical interpolation from `a` (`t` = 0) to `b` (`t` = 1) along the shorter arc,
    /// normalized. `t` is not clamped.
    [[nodiscard]] inline auto slerp(const Quat &a, Quat b, float t) -> Quat {
        float cos_theta = dot(a, b);
        if (cos_theta < 0.0F) {
            b         = {.x = -b.x, .y = -b.y, .z = -b.z, .w = -b.w};
            cos_theta = -cos_theta;
        }
        float wa = 1.0F - t;
        float wb = t;
        // Nearly parallel: the sine below vanishes, and a normalized lerp is exact enough.
        if (cos_theta < 0.9995F) {
            const float theta = std::acos(cos_theta);
            const float sin_t = std::sin(theta);
            wa                = std::sin((1.0F - t) * theta) / sin_t;
            wb                = std::sin(t * theta) / sin_t;
        }
        Quat q {
            .x = (wa * a.x) + (wb * b.x),
            .y = (wa * a.y) + (wb * b.y),
            .z = (wa * a.z) + (wb * b.z),
            .w = (wa * a.w) + (wb * b.w),
        };
        const float len = std::sqrt(dot(q, q));
        q               = {.x = q.x / len, .y = q.y / len, .z = q.z / len, .w = q.w / len};
        return q;
    }

    /// Pose between `prev` (`t` = 0) and `curr` (`t` = 1): translation blended linearly, rotation
    /// along the shorter arc. `t` is clamped to [0, 1], NaN counts as 1, and the endpoints come
    /// back unchanged. The padding lanes, such as `k_world_space_marker`, come from `curr`.
    [[nodiscard]] inline auto
        interpolate(const LinearTransform &prev, const LinearTransform &curr, float t)
            -> LinearTransform {
        if (std::isnan(t) || t >= 1.0F) {
            return curr;
        }
        if (t <= 0.0F) {
            return prev;
        }
        LinearTransform out = curr;
        for (std::size_t i = 0; i < 3; ++i) {
            out.trans.at(i) = prev.trans.at(i) + ((curr.trans.at(i) - prev.trans.at(i)) * t);
        }
        rows_from_quat(slerp(quat_from_rows(prev), quat_from_rows(curr), t), out);
        return out;
    }

    /// Movement per tick beyond which two poses are not blended: 10 m is about 300 m/s at 30 Hz,
    /// far above any car, so only resets and teleports exceed it.
    inline constexpr float k_teleport_distance = 10.0F;
    /// `|dot|` of the two rotations below which they are not blended, cos(22.5 degrees): a turn of
    /// more than 45 degrees in one tick.
    inline constexpr float k_teleport_min_dot = 0.9238795F;

    /// Whether going from `a` to `b` in one tick is a jump (reset, teleport, camera cut) that must
    /// snap rather than be blended.
    [[nodiscard]] inline auto is_teleport(const LinearTransform &a, const LinearTransform &b)
        -> bool {
        const float dx = b.trans.at(0) - a.trans.at(0);
        const float dy = b.trans.at(1) - a.trans.at(1);
        const float dz = b.trans.at(2) - a.trans.at(2);
        if ((dx * dx) + (dy * dy) + (dz * dz) > k_teleport_distance * k_teleport_distance) {
            return true;
        }
        return std::abs(dot(quat_from_rows(a), quat_from_rows(b))) < k_teleport_min_dot;
    }

    /// `local` placed in `parent`, both rigid: its rows turned by `parent`'s rotation and its
    /// translation then moved to `parent`'s (row vectors, so `world = local * parent`). The
    /// fourth lanes are kept from `local`.
    [[nodiscard]] inline auto multiply(const LinearTransform &local, const LinearTransform &parent)
        -> LinearTransform {
        const auto turn = [&parent](const std::array<float, 4> &row) -> std::array<float, 4> {
            std::array<float, 4> out = row;
            for (std::size_t i = 0; i < 3; ++i) {
                out.at(i) = (row.at(0) * parent.right.at(i)) + (row.at(1) * parent.up.at(i)) +
                            (row.at(2) * parent.forward.at(i));
            }
            return out;
        };
        LinearTransform out = local;
        out.right           = turn(local.right);
        out.up              = turn(local.up);
        out.forward         = turn(local.forward);
        out.trans           = turn(local.trans);
        for (std::size_t i = 0; i < 3; ++i) {
            out.trans.at(i) += parent.trans.at(i);
        }
        return out;
    }

    /// Inverse of the rigid transform `t`: its rotation transposed, and its translation undone.
    [[nodiscard]] inline auto rigid_inverse(const LinearTransform &t) -> LinearTransform {
        const std::array rows {t.right, t.up, t.forward};
        LinearTransform  out = t;
        for (std::size_t i = 0; i < 3; ++i) {
            out.right.at(i)   = rows.at(i).at(0);
            out.up.at(i)      = rows.at(i).at(1);
            out.forward.at(i) = rows.at(i).at(2);
        }
        for (std::size_t i = 0; i < 3; ++i) {
            out.trans.at(i) = -((t.trans.at(0) * out.right.at(i)) + (t.trans.at(1) * out.up.at(i)) +
                                (t.trans.at(2) * out.forward.at(i)));
        }
        return out;
    }

    /// `t` expressed in the rigid transform `parent`: the inverse of `multiply(local, parent)`
    /// for `local`. The translations are subtracted before the rotation, so far from the origin
    /// the large coordinates cancel exactly instead of through the rotated inverse translation.
    [[nodiscard]] inline auto relative(const LinearTransform &t, const LinearTransform &parent)
        -> LinearTransform {
        LinearTransform inverse = rigid_inverse(parent);
        inverse.trans           = {0.0F, 0.0F, 0.0F, inverse.trans.at(3)};
        LinearTransform shifted = t;
        for (std::size_t i = 0; i < 3; ++i) {
            shifted.trans.at(i) -= parent.trans.at(i);
        }
        return multiply(shifted, inverse);
    }

    /// `t`, which rides on the rigid transform `from`, moved along as `from` becomes `to`.
    [[nodiscard]] inline auto
        rebase(const LinearTransform &t, const LinearTransform &from, const LinearTransform &to)
            -> LinearTransform {
        return multiply(relative(t, from), to);
    }

    /// The last two simulated poses of one vehicle, from which a pose for any point between
    /// ticks is drawn. Not thread-safe.
    class VehiclePose {
        LinearTransform prev_;
        LinearTransform curr_;
        bool            valid_ {false};

      public:
        /// Records the pose a sim tick produced. The first pose, and one reached by a jump, also
        /// becomes the previous pose, so it is shown without blending.
        void on_tick(const LinearTransform &root) {
            prev_  = valid_ && !is_teleport(curr_, root) ? curr_ : root;
            curr_  = root;
            valid_ = true;
        }

        /// Pose `t` of the way from the previous tick to the latest one.
        [[nodiscard]] auto frame(float t) const -> LinearTransform {
            return interpolate(prev_, curr_, t);
        }

        /// The latest simulated pose.
        [[nodiscard]] auto sim() const -> const LinearTransform & { return curr_; }

        /// The pose blending starts from: the previous tick's, or the latest after a jump.
        [[nodiscard]] auto prev() const -> const LinearTransform & { return prev_; }

        /// Whether a pose has been recorded since construction or the last `reset`.
        [[nodiscard]] auto valid() const -> bool { return valid_; }

        /// Forgets both poses.
        void reset() { valid_ = false; }
    };

    /// A 16-byte vector as the engine stores velocities and accelerations; the fourth lane is
    /// padding.
    struct alignas(16) Vector4 {
        // NOLINTNEXTLINE(misc-non-private-member-variables-in-classes)
        std::array<float, 4> xyzw {};
    };

    /// Value `t` of the way from `a` to `b`. `t` is clamped to [0, 1] and NaN counts as 1.
    [[nodiscard]] inline auto lerp(float a, float b, float t) -> float {
        if (std::isnan(t) || t >= 1.0F) {
            return b;
        }
        if (t <= 0.0F) {
            return a;
        }
        return a + ((b - a) * t);
    }

    /// Vector `t` of the way from `a` to `b` in the first three lanes; the fourth comes from `b`.
    /// `t` is clamped to [0, 1] and NaN counts as 1.
    [[nodiscard]] inline auto lerp(const Vector4 &a, const Vector4 &b, float t) -> Vector4 {
        Vector4 out = b;
        for (std::size_t i = 0; i < 3; ++i) {
            out.xyzw.at(i) = lerp(a.xyzw.at(i), b.xyzw.at(i), t);
        }
        return out;
    }

    /// The last two simulated values of one vector, such as a vehicle's velocity, from which a
    /// value for any point between ticks is drawn. Not thread-safe.
    class VectorHistory {
        Vector4 prev_;
        Vector4 curr_;
        bool    valid_ {false};

      public:
        /// Records the value a sim tick produced; the first one also becomes the previous one.
        void on_tick(const Vector4 &value) {
            prev_  = valid_ ? curr_ : value;
            curr_  = value;
            valid_ = true;
        }

        /// Value `t` of the way from the previous tick to the latest one.
        [[nodiscard]] auto frame(float t) const -> Vector4 { return lerp(prev_, curr_, t); }

        /// Whether a value has been recorded since construction or the last `reset`.
        [[nodiscard]] auto valid() const -> bool { return valid_; }

        /// Forgets both values.
        void reset() { valid_ = false; }
    };

    /// What a camera shows: its world transform and field of view.
    struct CameraShot {
        LinearTransform transform;
        float           fov {};
    };

    /// What the game says about a camera's new shot: nothing, that its mode changed without
    /// blending, which may or may not move the camera (`possible`), or that the camera was just
    /// activated (`certain`).
    enum class CutHint : std::uint8_t {
        none,
        possible,
        certain,
    };

    /// Distance from where the camera's last two shots say it should be beyond which a possible
    /// cut is taken as one. Following a car, the camera ends within a few centimetres of that
    /// line; switching views moves it by a metre or more.
    inline constexpr float k_cut_path_distance = 0.5F;
    /// `|dot|` of two shots' rotations below which a possible cut is taken as one, cos(5
    /// degrees): a turn of more than 10 degrees in one tick.
    inline constexpr float k_cut_min_dot = 0.9961947F;

    /// Whether `next` leaves the path of a camera that showed `prev` and then `curr` on the two
    /// ticks before it: it is far from where moving on as before would take it, or turned
    /// sharply.
    [[nodiscard]] inline auto leaves_path(const LinearTransform &prev,
                                          const LinearTransform &curr,
                                          const LinearTransform &next) -> bool {
        const float dx = next.trans.at(0) - ((2.0F * curr.trans.at(0)) - prev.trans.at(0));
        const float dy = next.trans.at(1) - ((2.0F * curr.trans.at(1)) - prev.trans.at(1));
        const float dz = next.trans.at(2) - ((2.0F * curr.trans.at(2)) - prev.trans.at(2));
        if ((dx * dx) + (dy * dy) + (dz * dz) > k_cut_path_distance * k_cut_path_distance) {
            return true;
        }
        return std::abs(dot(quat_from_rows(curr), quat_from_rows(next))) < k_cut_min_dot;
    }

    /// The shots one camera produced on its last two ticks, from which the shot for any point
    /// between ticks is drawn. Ticks are numbered by the caller; a camera is only blended while it
    /// ticks every tick. Not thread-safe.
    class CameraHistory {
        CameraShot    prev_;
        CameraShot    curr_;
        std::uint64_t tick_ {};
        bool          valid_ {false};
        bool          paired_ {false}; ///< `prev_` and `curr_` are blended shots of two ticks.

      public:
        /// Records the shot the camera produced on tick `tick`. The first shot, one that follows a
        /// missed tick, one far from the last, a certain cut and a possible cut that leaves the
        /// camera's path, or that comes before there is a path to judge it by, also become the
        /// previous shot, so they are shown without blending.
        void on_tick(std::uint64_t          tick,
                     const LinearTransform &transform,
                     float                  fov,
                     CutHint                cut = CutHint::none) {
            const CameraShot shot {.transform = transform, .fov = fov};
            bool             snap = !valid_ || tick != tick_ + 1 || cut == CutHint::certain ||
                                    is_teleport(curr_.transform, transform);
            if (!snap && cut == CutHint::possible) {
                snap = !paired_ || leaves_path(prev_.transform, curr_.transform, transform);
            }
            prev_   = snap ? shot : curr_;
            curr_   = shot;
            tick_   = tick;
            valid_  = true;
            paired_ = !snap;
        }

        /// When the latest shot is a cut, starts it from where its subject is drawn: the shot was
        /// taken of a subject at `from`, but the subject is drawn from `to` at the start of the
        /// tick and only reaches `from` at its end, so the shot blends from itself carried along
        /// from `from` to `to`. Without this a camera that follows the subject holds still while
        /// the subject slides into its frame. Nothing changes when the latest shot is blended or
        /// the subject jumped between the two. Returns whether the shot was moved.
        auto anchor(const LinearTransform &from, const LinearTransform &to) -> bool {
            if (!valid_ || paired_ || is_teleport(to, from)) {
                return false;
            }
            prev_.transform = rebase(curr_.transform, from, to);
            return true;
        }

        /// Whether the latest shot is shown without blending.
        [[nodiscard]] auto snapped() const -> bool { return !paired_; }

        /// Shot `t` of the way from the previous tick to the latest one, or `std::nullopt` unless
        /// the camera ticked on tick `tick`, the latest one.
        [[nodiscard]] auto frame(std::uint64_t tick, float t) const -> std::optional<CameraShot> {
            if (!valid_ || tick != tick_) {
                return std::nullopt;
            }
            const float k = std::isnan(t) ? 1.0F : std::clamp(t, 0.0F, 1.0F);
            return CameraShot {
                .transform = interpolate(prev_.transform, curr_.transform, t),
                .fov       = prev_.fov + ((curr_.fov - prev_.fov) * k),
            };
        }
    };
} // namespace games::nfs::rivals
