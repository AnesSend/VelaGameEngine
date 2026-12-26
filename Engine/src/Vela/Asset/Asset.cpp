#include "VelaPch.h"

#include "Vela/Asset/Asset.h"

namespace Vela
{
    void Mesh::RecalculateBounds()
    {
        LocalBounds = Bounds();
        for (const Vertex& vertex : Vertices)
            LocalBounds.Expand(vertex.Position);

        for (MeshPrimitive& primitive : Primitives)
        {
            primitive.LocalBounds = Bounds();
            for (uint32_t i = 0; i < primitive.IndexCount; ++i)
            {
                const uint32_t index = Indices[primitive.FirstIndex + i];
                if (index < Vertices.size())
                    primitive.LocalBounds.Expand(Vertices[index].Position);
            }
        }
    }

    void Mesh::GenerateTangents()
    {
        if (Vertices.empty() || Indices.size() < 3)
            return;

        std::vector<Vector3> tangentAccumulator(Vertices.size(), Vector3(0.0f));
        std::vector<Vector3> bitangentAccumulator(Vertices.size(), Vector3(0.0f));

        for (size_t i = 0; i + 2 < Indices.size(); i += 3)
        {
            Vertex& v0 = Vertices[Indices[i + 0]];
            Vertex& v1 = Vertices[Indices[i + 1]];
            Vertex& v2 = Vertices[Indices[i + 2]];

            const Vector3 edge1 = v1.Position - v0.Position;
            const Vector3 edge2 = v2.Position - v0.Position;
            const Vector2 deltaUV1 = v1.TexCoord - v0.TexCoord;
            const Vector2 deltaUV2 = v2.TexCoord - v0.TexCoord;

            const float determinant = deltaUV1.x * deltaUV2.y - deltaUV2.x * deltaUV1.y;
            if (std::abs(determinant) < Epsilon)
                continue;

            const float inverse = 1.0f / determinant;
            const Vector3 tangent = (edge1 * deltaUV2.y - edge2 * deltaUV1.y) * inverse;
            const Vector3 bitangent = (edge2 * deltaUV1.x - edge1 * deltaUV2.x) * inverse;

            for (const uint32_t index : {Indices[i + 0], Indices[i + 1], Indices[i + 2]})
            {
                tangentAccumulator[index] += tangent;
                bitangentAccumulator[index] += bitangent;
            }
        }

        for (size_t i = 0; i < Vertices.size(); ++i)
        {
            Vertex& vertex = Vertices[i];
            if (!std::isfinite(vertex.Normal.x) || !std::isfinite(vertex.Normal.y) ||
                !std::isfinite(vertex.Normal.z) || glm::length2(vertex.Normal) < Epsilon)
            {
                vertex.Normal = Vector3(0.0f, 1.0f, 0.0f);
            }

            const Vector3 normal = glm::normalize(vertex.Normal);
            Vector3 tangent = tangentAccumulator[i];
            if (!std::isfinite(tangent.x) || !std::isfinite(tangent.y) || !std::isfinite(tangent.z))
                tangent = Vector3(0.0f);

            if (glm::length2(tangent) < Epsilon)
            {
                // Fall back to an arbitrary perpendicular direction.
                const Vector3 reference = std::abs(normal.y) < 0.99f ? Vector3(0.0f, 1.0f, 0.0f) : Vector3(1.0f, 0.0f, 0.0f);
                tangent = glm::cross(reference, normal);
            }

            tangent = tangent - normal * glm::dot(normal, tangent);
            if (glm::length2(tangent) < Epsilon)
            {
                const Vector3 reference = std::abs(normal.y) < 0.99f ? Vector3(0.0f, 1.0f, 0.0f) : Vector3(1.0f, 0.0f, 0.0f);
                tangent = glm::cross(reference, normal);
            }
            tangent = glm::normalize(tangent);
            const float handedness = glm::dot(glm::cross(normal, tangent), bitangentAccumulator[i]) < 0.0f ? -1.0f : 1.0f;
            vertex.Tangent = Vector4(tangent, handedness);
        }
    }

    Vector4 Texture2D::SampleTexel(uint32_t x, uint32_t y) const
    {
        if (Width == 0 || Height == 0)
            return Vector4(1.0f);

        x = std::min(x, Width - 1);
        y = std::min(y, Height - 1);
        const size_t index = static_cast<size_t>(y) * Width + x;

        if (IsHDR)
        {
            if (Pixels32F.size() < (index + 1) * 4)
                return Vector4(1.0f);
            return Vector4(Pixels32F[index * 4 + 0], Pixels32F[index * 4 + 1], Pixels32F[index * 4 + 2],
                Pixels32F[index * 4 + 3]);
        }

        if (Pixels8.size() < (index + 1) * 4)
            return Vector4(1.0f);
        return Vector4(Pixels8[index * 4 + 0], Pixels8[index * 4 + 1], Pixels8[index * 4 + 2],
                   Pixels8[index * 4 + 3]) /
            255.0f;
    }
}
