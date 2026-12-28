#include "VelaPch.h"

#include "Vela/Renderer/OpenGL/GLShader.h"

#include "Vela/Core/FileSystem.h"
#include "Vela/Core/Log.h"

#include <glm/gtc/type_ptr.hpp>

namespace Vela
{
    namespace
    {
        // Guards against an include cycle turning into an infinite loop.
        constexpr int MaxIncludeDepth = 8;

        bool ResolveIncludes(const std::filesystem::path& path, std::string& outSource, int depth)
        {
            if (depth > MaxIncludeDepth)
            {
                VELA_CORE_ERROR("Shader include depth exceeded at %s", path.string().c_str());
                return false;
            }

            std::string source;
            if (!FileSystem::ReadTextFile(path, source))
            {
                VELA_CORE_ERROR("Failed to read shader source %s", path.string().c_str());
                return false;
            }

            std::string result;
            result.reserve(source.size());

            size_t cursor = 0;
            while (cursor < source.size())
            {
                const size_t lineEnd = source.find('\n', cursor);
                const size_t end = lineEnd == std::string::npos ? source.size() : lineEnd;
                const std::string_view line(source.data() + cursor, end - cursor);

                const size_t includeStart = line.find("#include");
                size_t includeEnd = 0;
                if (includeStart != std::string_view::npos)
                {
                    const size_t quoteStart = line.find('"', includeStart);
                    const size_t quoteEnd = quoteStart == std::string_view::npos
                        ? std::string_view::npos
                        : line.find('"', quoteStart + 1);
                    if (quoteStart != std::string_view::npos && quoteEnd != std::string_view::npos)
                        includeEnd = quoteEnd;
                }

                if (includeEnd != 0)
                {
                    const size_t quoteStart = line.find('"', includeStart);
                    const std::string includeName(line.substr(quoteStart + 1, includeEnd - quoteStart - 1));
                    const std::filesystem::path includePath = path.parent_path() / includeName;

                    std::string included;
                    if (!ResolveIncludes(includePath, included, depth + 1))
                        return false;

                    result += included;
                    result += '\n';
                }
                else
                {
                    result.append(line);
                    if (lineEnd != std::string::npos)
                        result += '\n';
                }

                cursor = end + 1;
            }

            outSource = std::move(result);
            return true;
        }
    }

    GLShader::~GLShader()
    {
        Destroy();
    }

    bool GLShader::ReadSource(const std::filesystem::path& path, std::string& outSource)
    {
        return ResolveIncludes(path, outSource, 0);
    }

    bool GLShader::LoadFromFiles(std::string_view vertexPath, std::string_view fragmentPath)
    {
        const std::filesystem::path vertexFile = VFS::Resolve(vertexPath);
        const std::filesystem::path fragmentFile = VFS::Resolve(fragmentPath);

        std::string vertexSource;
        std::string fragmentSource;
        if (!ReadSource(vertexFile, vertexSource) || !ReadSource(fragmentFile, fragmentSource))
            return false;

        return LoadFromSource(std::string(vertexPath), vertexSource, fragmentSource);
    }

    bool GLShader::LoadFromSource(std::string_view name, std::string_view vertexSource,
        std::string_view fragmentSource)
    {
        Destroy();
        m_Name = std::string(name);

        const GLuint vertex = Compile(GL_VERTEX_SHADER, vertexSource);
        if (vertex == 0)
            return false;

        const GLuint fragment = Compile(GL_FRAGMENT_SHADER, fragmentSource);
        if (fragment == 0)
        {
            glDeleteShader(vertex);
            return false;
        }

        const GLuint program = glCreateProgram();
        glAttachShader(program, vertex);
        glAttachShader(program, fragment);
        glLinkProgram(program);

        glDeleteShader(vertex);
        glDeleteShader(fragment);

        GLint linked = GL_FALSE;
        glGetProgramiv(program, GL_LINK_STATUS, &linked);
        if (linked != GL_TRUE)
        {
            GLint length = 0;
            glGetProgramiv(program, GL_INFO_LOG_LENGTH, &length);
            std::string log(static_cast<size_t>(std::max(length, 1)), '\0');
            glGetProgramInfoLog(program, length, nullptr, log.data());
            VELA_CORE_ERROR("Failed to link shader '%s': %s", m_Name.c_str(), log.c_str());
            glDeleteProgram(program);
            return false;
        }

        m_Program = program;
        m_Uniforms.clear();
        return true;
    }

    GLuint GLShader::Compile(GLenum stage, std::string_view source) const
    {
        const GLuint shader = glCreateShader(stage);
        const char* sourcePointer = source.data();
        const GLint sourceLength = static_cast<GLint>(source.size());
        glShaderSource(shader, 1, &sourcePointer, &sourceLength);
        glCompileShader(shader);

        GLint compiled = GL_FALSE;
        glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
        if (compiled != GL_TRUE)
        {
            GLint length = 0;
            glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
            std::string log(static_cast<size_t>(std::max(length, 1)), '\0');
            glGetShaderInfoLog(shader, length, nullptr, log.data());
            VELA_CORE_ERROR("Failed to compile %s shader '%s': %s",
                stage == GL_VERTEX_SHADER ? "vertex" : "fragment", m_Name.c_str(), log.c_str());
            glDeleteShader(shader);
            return 0;
        }

        return shader;
    }

    void GLShader::Destroy()
    {
        if (m_Program != 0)
            glDeleteProgram(m_Program);

        m_Program = 0;
        m_Uniforms.clear();
    }

    void GLShader::Bind() const
    {
        glUseProgram(m_Program);
    }

    GLint GLShader::FindUniform(std::string_view name)
    {
        const std::string key(name);
        const auto it = m_Uniforms.find(key);
        if (it != m_Uniforms.end())
            return it->second;

        const GLint location = glGetUniformLocation(m_Program, key.c_str());
        m_Uniforms.emplace(key, location);
        return location;
    }

    void GLShader::SetInt(std::string_view name, int value)
    {
        const GLint location = FindUniform(name);
        if (location >= 0)
            glUniform1i(location, value);
    }

    void GLShader::SetFloat(std::string_view name, float value)
    {
        const GLint location = FindUniform(name);
        if (location >= 0)
            glUniform1f(location, value);
    }

    void GLShader::SetVector3(std::string_view name, const Vector3& value)
    {
        const GLint location = FindUniform(name);
        if (location >= 0)
            glUniform3fv(location, 1, glm::value_ptr(value));
    }

    void GLShader::SetVector4(std::string_view name, const Vector4& value)
    {
        const GLint location = FindUniform(name);
        if (location >= 0)
            glUniform4fv(location, 1, glm::value_ptr(value));
    }

    void GLShader::SetMatrix3(std::string_view name, const Matrix3& value)
    {
        const GLint location = FindUniform(name);
        if (location >= 0)
            glUniformMatrix3fv(location, 1, GL_FALSE, glm::value_ptr(value));
    }

    void GLShader::SetMatrix4(std::string_view name, const Matrix4& value)
    {
        const GLint location = FindUniform(name);
        if (location >= 0)
            glUniformMatrix4fv(location, 1, GL_FALSE, glm::value_ptr(value));
    }
}
