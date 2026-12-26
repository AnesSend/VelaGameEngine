#include "VelaPch.h"

#include "Vela/Asset/GltfImporter.h"

#include "Vela/Asset/AssetManager.h"
#include "Vela/Core/FileSystem.h"

#include <cgltf.h>

namespace Vela
{
    namespace
    {
        struct AccessorReader
        {
            const cgltf_accessor* Accessor = nullptr;

            bool IsValid() const { return Accessor != nullptr && Accessor->count > 0; }

            Vector2 ReadVec2(size_t index) const
            {
                float values[2] = {0.0f, 0.0f};
                cgltf_accessor_read_float(Accessor, index, values, 2);
                return Vector2(values[0], values[1]);
            }

            Vector3 ReadVec3(size_t index) const
            {
                float values[3] = {0.0f, 0.0f, 0.0f};
                cgltf_accessor_read_float(Accessor, index, values, 3);
                return Vector3(values[0], values[1], values[2]);
            }

            Vector4 ReadVec4(size_t index) const
            {
                float values[4] = {0.0f, 0.0f, 0.0f, 1.0f};
                cgltf_accessor_read_float(Accessor, index, values, 4);
                return Vector4(values[0], values[1], values[2], values[3]);
            }
        };

        std::string ResolveImagePath(const std::filesystem::path& gltfDirectory, const std::string& uri)
        {
            if (uri.empty())
                return {};

            if (uri.rfind("data:", 0) == 0)
                return {};

            const std::filesystem::path combined = gltfDirectory / std::filesystem::path(uri);
            const std::filesystem::path relative = std::filesystem::relative(combined, VFS::GetAssetRoot());
            return FileSystem::ToGenericString(relative);
        }

        Ref<Texture2D> LoadGltfTexture(const cgltf_texture_view& view, const std::filesystem::path& gltfDirectory,
            const std::filesystem::path& gltfFile, bool isSRGB)
        {
            if (!view.texture || !view.texture->image)
                return nullptr;

            const cgltf_image& image = *view.texture->image;
            if (image.uri && std::strlen(image.uri) > 0)
            {
                const std::string relativePath = ResolveImagePath(gltfDirectory, image.uri);
                if (!relativePath.empty())
                    return AssetManager::LoadTexture(relativePath, isSRGB);
            }

            if (image.buffer_view && image.buffer_view->buffer && image.buffer_view->buffer->data)
            {
                const auto* base = static_cast<const uint8_t*>(image.buffer_view->buffer->data);
                const std::string cacheKey =
                    std::string("tex:") + FileSystem::ToGenericString(gltfFile) + "#" + std::to_string(image.buffer_view->offset);
                return AssetManager::LoadTextureFromMemory(cacheKey, base + image.buffer_view->offset,
                    image.buffer_view->size, isSRGB);
            }

            return nullptr;
        }

        Ref<Material> CreateMaterialFromGltf(const cgltf_material& material, const std::filesystem::path& gltfDirectory,
            const std::filesystem::path& gltfFile)
        {
            Ref<Material> result = CreateRef<Material>();
            result->Name = material.name ? material.name : "Material";

            if (material.has_pbr_metallic_roughness)
            {
                const cgltf_pbr_metallic_roughness& pbr = material.pbr_metallic_roughness;
                result->Albedo = Vector4(pbr.base_color_factor[0], pbr.base_color_factor[1], pbr.base_color_factor[2],
                    pbr.base_color_factor[3]);
                result->Metallic = pbr.metallic_factor;
                result->Roughness = pbr.roughness_factor;

                result->AlbedoMap = LoadGltfTexture(pbr.base_color_texture, gltfDirectory, gltfFile, true);
                result->MetallicRoughnessMap =
                    LoadGltfTexture(pbr.metallic_roughness_texture, gltfDirectory, gltfFile, false);
            }

            result->Emissive = Vector3(material.emissive_factor[0], material.emissive_factor[1],
                material.emissive_factor[2]);
            result->EmissiveMap = LoadGltfTexture(material.emissive_texture, gltfDirectory, gltfFile, true);
            result->NormalMap = LoadGltfTexture(material.normal_texture, gltfDirectory, gltfFile, false);
            if (material.normal_texture.scale != 0.0f)
                result->NormalStrength = material.normal_texture.scale;

            return result;
        }

        void ApplyNodeTransform(Mesh& mesh, size_t vertexStart, const Matrix4& world)
        {
            const Matrix3 normalMatrix = glm::transpose(glm::inverse(Matrix3(world)));

            for (size_t i = vertexStart; i < mesh.Vertices.size(); ++i)
            {
                Vertex& vertex = mesh.Vertices[i];
                vertex.Position = Vector3(world * Vector4(vertex.Position, 1.0f));
                vertex.Normal = glm::normalize(normalMatrix * vertex.Normal);
                if (glm::length2(Vector3(vertex.Tangent)) > Epsilon)
                {
                    const Vector3 tangent = glm::normalize(normalMatrix * Vector3(vertex.Tangent));
                    vertex.Tangent = Vector4(tangent, vertex.Tangent.w);
                }
            }
        }

        void AppendPrimitive(Mesh& mesh, const cgltf_primitive& primitive, uint32_t materialIndex,
            std::vector<Ref<Material>>& materials)
        {
            AccessorReader positions;
            AccessorReader normals;
            AccessorReader texCoords;
            AccessorReader tangents;

            for (cgltf_size i = 0; i < primitive.attributes_count; ++i)
            {
                const cgltf_attribute& attribute = primitive.attributes[i];
                switch (attribute.type)
                {
                    case cgltf_attribute_type_position: positions.Accessor = attribute.data; break;
                    case cgltf_attribute_type_normal: normals.Accessor = attribute.data; break;
                    case cgltf_attribute_type_texcoord:
                        if (attribute.index == 0)
                            texCoords.Accessor = attribute.data;
                        break;
                    case cgltf_attribute_type_tangent: tangents.Accessor = attribute.data; break;
                    default: break;
                }
            }

            if (!positions.IsValid())
                return;

            const size_t vertexStart = mesh.Vertices.size();
            const size_t vertexCount = positions.Accessor->count;

            for (size_t i = 0; i < vertexCount; ++i)
            {
                Vertex vertex;
                vertex.Position = positions.ReadVec3(i);
                vertex.Normal = normals.IsValid() ? normals.ReadVec3(i) : Vector3(0.0f);
                vertex.TexCoord = texCoords.IsValid() ? texCoords.ReadVec2(i) : Vector2(0.0f);
                vertex.Tangent = tangents.IsValid() ? tangents.ReadVec4(i) : Vector4(0.0f);
                mesh.Vertices.push_back(vertex);
            }

            const size_t indexStart = mesh.Indices.size();
            if (primitive.indices)
            {
                for (size_t i = 0; i < primitive.indices->count; ++i)
                {
                    const cgltf_size index = cgltf_accessor_read_index(primitive.indices, i);
                    mesh.Indices.push_back(static_cast<uint32_t>(index + vertexStart));
                }
            }
            else
            {
                for (size_t i = 0; i < vertexCount; ++i)
                    mesh.Indices.push_back(static_cast<uint32_t>(vertexStart + i));
            }

            MeshPrimitive meshPrimitive;
            meshPrimitive.FirstIndex = static_cast<uint32_t>(indexStart);
            meshPrimitive.IndexCount = static_cast<uint32_t>(mesh.Indices.size() - indexStart);
            meshPrimitive.MaterialIndex = materialIndex;

            if (meshPrimitive.IndexCount > 0)
                mesh.Primitives.push_back(meshPrimitive);

            (void)materials;
        }

        void VisitNode(const cgltf_node& node, const Matrix4& parentTransform, Mesh& mesh,
            std::vector<Ref<Material>>& materials, const void** materialLookup)
        {
            Matrix4 local(1.0f);
            if (node.has_matrix)
            {
                std::memcpy(glm::value_ptr(local), node.matrix, sizeof(float) * 16);
            }
            else
            {
                Vector3 translation(0.0f);
                Quaternion rotation(1.0f, 0.0f, 0.0f, 0.0f);
                Vector3 scale(1.0f);
                if (node.has_translation)
                    translation = Vector3(node.translation[0], node.translation[1], node.translation[2]);
                if (node.has_rotation)
                    rotation = Quaternion(node.rotation[3], node.rotation[0], node.rotation[1], node.rotation[2]);
                if (node.has_scale)
                    scale = Vector3(node.scale[0], node.scale[1], node.scale[2]);

                local = glm::translate(Matrix4(1.0f), translation) * glm::mat4_cast(rotation) * glm::scale(Matrix4(1.0f), scale);
            }

            const Matrix4 world = parentTransform * local;

            if (node.mesh)
            {
                for (cgltf_size i = 0; i < node.mesh->primitives_count; ++i)
                {
                    const cgltf_primitive& primitive = node.mesh->primitives[i];
                    if (primitive.type != cgltf_primitive_type_triangles)
                        continue;

                    uint32_t materialIndex = 0;
                    if (primitive.material)
                    {
                        for (size_t m = 0; m < materials.size(); ++m)
                        {
                            if (materialLookup[m] == primitive.material)
                            {
                                materialIndex = static_cast<uint32_t>(m);
                                break;
                            }
                        }
                    }

                    const size_t vertexStart = mesh.Vertices.size();
                    AppendPrimitive(mesh, primitive, materialIndex, materials);
                    ApplyNodeTransform(mesh, vertexStart, world);
                }
            }

            for (cgltf_size i = 0; i < node.children_count; ++i)
            {
                if (node.children[i])
                    VisitNode(*node.children[i], world, mesh, materials, materialLookup);
            }
        }
    }

    GltfImportResult GltfImporter::Import(const std::filesystem::path& filepath)
    {
        GltfImportResult result;

        cgltf_options options{};
        cgltf_data* data = nullptr;

        cgltf_result parseResult = cgltf_parse_file(&options, filepath.string().c_str(), &data);
        if (parseResult != cgltf_result_success)
        {
            VELA_CORE_ERROR("Failed to parse glTF file '%s' (%d)", filepath.string().c_str(),
                static_cast<int>(parseResult));
            return result;
        }

        const std::filesystem::path gltfDirectory = filepath.parent_path();

        parseResult = cgltf_load_buffers(&options, data, filepath.string().c_str());
        if (parseResult != cgltf_result_success)
        {
            VELA_CORE_ERROR("Failed to load glTF buffers for '%s' (%d)", filepath.string().c_str(),
                static_cast<int>(parseResult));
            cgltf_free(data);
            return result;
        }

        Ref<Mesh> mesh = CreateRef<Mesh>();
        mesh->SetPath(FileSystem::ToGenericString(filepath));

        // Slot 0 is the default material used by primitives without one.
        result.Materials.push_back(AssetManager::CreateDefaultMaterial());

        std::vector<const void*> materialLookup;
        materialLookup.push_back(nullptr);

        for (cgltf_size i = 0; i < data->materials_count; ++i)
        {
            result.Materials.push_back(CreateMaterialFromGltf(data->materials[i], gltfDirectory, filepath));
            materialLookup.push_back(&data->materials[i]);
        }

        bool hasNormals = true;
        bool hasTangents = true;

        for (cgltf_size i = 0; i < data->nodes_count; ++i)
        {
            const cgltf_node& node = data->nodes[i];
            if (!node.parent && node.mesh)
                VisitNode(node, Matrix4(1.0f), *mesh, result.Materials, materialLookup.data());
        }

        // Nodes that are not in any scene still get imported when they have a mesh.
        if (mesh->Primitives.empty())
        {
            for (cgltf_size i = 0; i < data->nodes_count; ++i)
            {
                if (data->nodes[i].mesh)
                    VisitNode(data->nodes[i], Matrix4(1.0f), *mesh, result.Materials, materialLookup.data());
            }
        }

        for (const Vertex& vertex : mesh->Vertices)
        {
            if (glm::length2(vertex.Normal) < Epsilon)
                hasNormals = false;
            const Vector3 tangent = Vector3(vertex.Tangent);
            if (!std::isfinite(tangent.x) || !std::isfinite(tangent.y) || !std::isfinite(tangent.z) ||
                glm::length2(tangent) < Epsilon)
                hasTangents = false;
        }

        if (!mesh->Vertices.empty() && !hasNormals)
        {
            // Accumulate face normals so the mesh is still lit correctly.
            for (Vertex& vertex : mesh->Vertices)
                vertex.Normal = Vector3(0.0f);

            for (size_t i = 0; i + 2 < mesh->Indices.size(); i += 3)
            {
                Vertex& v0 = mesh->Vertices[mesh->Indices[i + 0]];
                Vertex& v1 = mesh->Vertices[mesh->Indices[i + 1]];
                Vertex& v2 = mesh->Vertices[mesh->Indices[i + 2]];
                const Vector3 normal = glm::cross(v1.Position - v0.Position, v2.Position - v0.Position);
                v0.Normal += normal;
                v1.Normal += normal;
                v2.Normal += normal;
            }

            for (Vertex& vertex : mesh->Vertices)
                vertex.Normal = glm::normalize(vertex.Normal);
        }

        if (!mesh->Vertices.empty() && (!hasTangents || !hasNormals))
            mesh->GenerateTangents();

        mesh->RecalculateBounds();

        result.ImportedMesh = mesh;
        result.Success = !mesh->Vertices.empty() && !mesh->Primitives.empty();

        if (!result.Success)
            VELA_CORE_WARN("glTF file '%s' contains no triangle geometry", filepath.string().c_str());
        else
            VELA_CORE_INFO("Imported '%s': %zu vertices, %zu indices, %zu primitives",
                filepath.string().c_str(), mesh->Vertices.size(), mesh->Indices.size(), mesh->Primitives.size());

        cgltf_free(data);
        return result;
    }
}
