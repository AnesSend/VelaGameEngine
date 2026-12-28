#pragma once

#include "Vela/Core/Base.h"
#include "Vela/Math/Math.h"

namespace Vela
{
    // View frustum in clip-space plane form. Shared by every backend so culling is
    // identical whichever API draws the frame.
    struct Frustum
    {
        Vector4 Planes[6];

        static Frustum FromViewProjection(const Matrix4& viewProjection)
        {
            Frustum frustum;
            const Vector4 row0(viewProjection[0][0], viewProjection[1][0], viewProjection[2][0],
                viewProjection[3][0]);
            const Vector4 row1(viewProjection[0][1], viewProjection[1][1], viewProjection[2][1],
                viewProjection[3][1]);
            const Vector4 row2(viewProjection[0][2], viewProjection[1][2], viewProjection[2][2],
                viewProjection[3][2]);
            const Vector4 row3(viewProjection[0][3], viewProjection[1][3], viewProjection[2][3],
                viewProjection[3][3]);

            frustum.Planes[0] = row3 + row0; // left
            frustum.Planes[1] = row3 - row0; // right
            frustum.Planes[2] = row3 + row1; // bottom
            frustum.Planes[3] = row3 - row1; // top
            frustum.Planes[4] = row2;        // near (zero to one depth)
            frustum.Planes[5] = row3 - row2; // far

            for (Vector4& plane : frustum.Planes)
            {
                const float length = glm::length(Vector3(plane));
                if (length > Epsilon)
                    plane /= length;
            }
            return frustum;
        }

        bool Intersects(const Bounds& bounds) const
        {
            if (!bounds.IsValid())
                return true;

            for (const Vector4& plane : Planes)
            {
                const Vector3 positive(
                    plane.x >= 0.0f ? bounds.Max.x : bounds.Min.x,
                    plane.y >= 0.0f ? bounds.Max.y : bounds.Min.y,
                    plane.z >= 0.0f ? bounds.Max.z : bounds.Min.z);

                if (plane.x * positive.x + plane.y * positive.y + plane.z * positive.z + plane.w < 0.0f)
                    return false;
            }
            return true;
        }
    };
}
