#pragma once

#include "Vela/Core/Base.h"
#include "Vela/Math/Math.h"

#include <glad/gl.h>

namespace Vela
{
    // A linked OpenGL program. OpenGL 4.0 has no SPIR-V path, so the GL backend
    // compiles GLSL text at runtime and caches uniform locations by name (explicit
    // uniform locations need 4.3, which the target hardware does not have).
    //
    // Sources may use `#include "File.glsl"`, resolved relative to the including
    // file, so shared maths lives in one place.
    class GLShader
    {
    public:
        GLShader() = default;
        ~GLShader();

        GLShader(const GLShader&) = delete;
        GLShader& operator=(const GLShader&) = delete;

        // Paths are logical asset paths, e.g. "Shaders/GL/PBR.vert".
        bool LoadFromFiles(std::string_view vertexPath, std::string_view fragmentPath);
        bool LoadFromSource(std::string_view name, std::string_view vertexSource, std::string_view fragmentSource);
        void Destroy();

        void Bind() const;
        bool IsValid() const { return m_Program != 0; }
        GLuint GetProgram() const { return m_Program; }
        const std::string& GetName() const { return m_Name; }

        void SetInt(std::string_view name, int value);
        void SetFloat(std::string_view name, float value);
        void SetVector3(std::string_view name, const Vector3& value);
        void SetVector4(std::string_view name, const Vector4& value);
        void SetMatrix3(std::string_view name, const Matrix3& value);
        void SetMatrix4(std::string_view name, const Matrix4& value);

        // Reads a shader source and resolves `#include "..."` against the asset root.
        static bool ReadSource(const std::filesystem::path& path, std::string& outSource);

    private:
        GLuint Compile(GLenum stage, std::string_view source) const;
        GLint FindUniform(std::string_view name);

        GLuint m_Program = 0;
        std::string m_Name;
        std::unordered_map<std::string, GLint> m_Uniforms;
    };
}
