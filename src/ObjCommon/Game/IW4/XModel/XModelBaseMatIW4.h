#pragma once

#include "Game/IW4/IW4.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace IW4::xmodel_base_mat
{
    inline int16_t LinkerQuatW(const int16_t x, const int16_t y, const int16_t z)
    {
        const auto squared = 1073676289 - z * z - y * y - x * x;
        if (squared <= 0)
            return 0;

        const auto root = static_cast<float>(std::sqrt(static_cast<double>(squared)));
        return static_cast<int16_t>(std::floor(static_cast<float>(static_cast<double>(root) + 0.5)));
    }

    inline float LinkerQuatComponent(const int16_t value)
    {
        return static_cast<float>(static_cast<double>(value) * 3.0518509447574615e-05);
    }

    inline float LinkerRound(const double value)
    {
        return static_cast<float>(value);
    }

    struct LinkerRotation
    {
        double m[3][3];
    };

    inline LinkerRotation LinkerParentRotation(const DObjAnimMat& parent)
    {
        const double p[4]{parent.quat.x, parent.quat.y, parent.quat.z, parent.quat.w};
        const double weight = parent.transWeight;
        const double wx = LinkerRound(weight * p[0]);
        const double wy = LinkerRound(weight * p[1]);
        const double wz = LinkerRound(weight * p[2]);
        const double xx = LinkerRound(wx * p[0]);
        const double xy = LinkerRound(wx * p[1]);
        const double xz = LinkerRound(p[2] * wx);
        const double xw = LinkerRound(wx * p[3]);
        const double yy = LinkerRound(wy * p[1]);
        const double yz = LinkerRound(p[2] * wy);
        const double yw = LinkerRound(wy * p[3]);
        const double zz = LinkerRound(p[2] * wz);
        const double zw = LinkerRound(wz * p[3]);

        return LinkerRotation{
            {
             {LinkerRound(1.0 - (yy + zz)), LinkerRound(xy + zw), LinkerRound(xz - yw)},
             {LinkerRound(xy - zw), LinkerRound(1.0 - (zz + xx)), LinkerRound(yz + xw)},
             {LinkerRound(xz + yw), LinkerRound(yz - xw), LinkerRound(1.0 - (xx + yy))},
             }
        };
    }

    inline vec3_t LinkerBoneTrans(const DObjAnimMat& parent, const LinkerRotation& rotation, const float (&trans)[3])
    {
        const double t[3]{trans[0], trans[1], trans[2]};
        const auto& m = rotation.m;

        vec3_t result;
        result.x = LinkerRound(t[1] * m[1][0] + t[0] * m[0][0] + t[2] * m[2][0] + parent.trans.x);
        result.y = LinkerRound(t[1] * m[1][1] + t[0] * m[0][1] + t[2] * m[2][1] + parent.trans.y);
        result.z = LinkerRound(t[1] * m[1][2] + t[0] * m[0][2] + t[2] * m[2][2] + parent.trans.z);
        return result;
    }

    inline DObjAnimMat LinkerRootBaseMat()
    {
        DObjAnimMat mat{};
        mat.quat.w = 1.0f;
        mat.transWeight = 2.0f;
        return mat;
    }

    inline DObjAnimMat LinkerBoneBaseMat(const DObjAnimMat& parent, const XModelQuat& quat, const float (&trans)[3])
    {
        const double l[4]{
            LinkerQuatComponent(quat.v[0]),
            LinkerQuatComponent(quat.v[1]),
            LinkerQuatComponent(quat.v[2]),
            LinkerQuatComponent(quat.v[3]),
        };
        const double p[4]{parent.quat.x, parent.quat.y, parent.quat.z, parent.quat.w};

        DObjAnimMat mat{};
        mat.quat.x = LinkerRound(p[3] * l[0] + l[3] * p[0] + l[2] * p[1] - l[1] * p[2]);
        mat.quat.y = LinkerRound(p[3] * l[1] - l[2] * p[0] + p[1] * l[3] + l[0] * p[2]);
        mat.quat.z = LinkerRound(l[2] * p[3] + l[1] * p[0] - p[1] * l[0] + l[3] * p[2]);
        mat.quat.w = LinkerRound(l[3] * p[3] - l[0] * p[0] - p[1] * l[1] - l[2] * p[2]);

        const double q[4]{mat.quat.x, mat.quat.y, mat.quat.z, mat.quat.w};
        const auto normSquared = LinkerRound(q[1] * q[1] + q[0] * q[0] + q[2] * q[2] + q[3] * q[3]);
        if (normSquared == 0.0f)
        {
            mat.quat.w = 1.0f;
            mat.transWeight = 2.0f;
        }
        else
            mat.transWeight = LinkerRound(2.0 / normSquared);

        mat.trans = LinkerBoneTrans(parent, LinkerParentRotation(parent), trans);
        return mat;
    }

    inline void FindLinkerBoneTrans(const DObjAnimMat& parent, const DObjAnimMat& mat, float (&trans)[3])
    {
        const auto rotation = LinkerParentRotation(parent);
        const auto& m = rotation.m;
        const double target[3]{mat.trans.x, mat.trans.y, mat.trans.z};

        double offset[3]{};
        for (auto iteration = 0u; iteration < 4u; iteration++)
        {
            const float current[3]{LinkerRound(offset[0]), LinkerRound(offset[1]), LinkerRound(offset[2])};
            const auto result = LinkerBoneTrans(parent, rotation, current);
            const double residual[3]{
                target[0] - result.x,
                target[1] - result.y,
                target[2] - result.z,
            };
            if (iteration == 0u)
            {
                for (auto i = 0u; i < 3u; i++)
                    offset[i] = m[i][0] * (target[0] - parent.trans.x) + m[i][1] * (target[1] - parent.trans.y) + m[i][2] * (target[2] - parent.trans.z);
            }
            else
            {
                for (auto i = 0u; i < 3u; i++)
                    offset[i] += m[i][0] * residual[0] + m[i][1] * residual[1] + m[i][2] * residual[2];
            }
        }

        auto magnitude = 0.0;
        for (const auto value : target)
            magnitude = std::max(magnitude, std::abs(value));
        const auto unit = std::max(static_cast<double>(std::nextafter(static_cast<float>(magnitude), INFINITY)) - magnitude, 1e-30) / 4.0;

        constexpr int steps[]{0, -1, 1, -2, 2, -3, 3, -4, 4, -5, 5, -6, 6, -7, 7, -8, 8};
        for (const auto i : steps)
        {
            for (const auto j : steps)
            {
                for (const auto k : steps)
                {
                    const float candidate[3]{
                        LinkerRound(offset[0] + i * unit),
                        LinkerRound(offset[1] + j * unit),
                        LinkerRound(offset[2] + k * unit),
                    };
                    const auto result = LinkerBoneTrans(parent, rotation, candidate);
                    if (result.x == mat.trans.x && result.y == mat.trans.y && result.z == mat.trans.z)
                    {
                        trans[0] = candidate[0];
                        trans[1] = candidate[1];
                        trans[2] = candidate[2];
                        return;
                    }
                }
            }
        }

        trans[0] = LinkerRound(offset[0]);
        trans[1] = LinkerRound(offset[1]);
        trans[2] = LinkerRound(offset[2]);
    }
} // namespace IW4::xmodel_base_mat
