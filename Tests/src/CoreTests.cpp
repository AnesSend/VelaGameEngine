#include "VelaTest.h"

#include "Vela/Core/FileSystem.h"
#include "Vela/Core/Json.h"
#include "Vela/Core/Log.h"
#include "Vela/Core/UUID.h"
#include "Vela/Math/Math.h"

#include <fstream>
#include <iterator>
#include <unordered_set>

using namespace Vela;

namespace
{
    std::filesystem::path CreateTempDirectory()
    {
        const std::filesystem::path directory =
            std::filesystem::temp_directory_path() / ("vela_test_" + UUID::Generate().ToString());
        FileSystem::CreateDirectories(directory);
        return directory;
    }
}

VELA_TEST(Core, UuidGenerateIsUniqueAndValid)
{
    std::unordered_set<uint64_t> values;
    for (int i = 0; i < 256; ++i)
    {
        const UUID uuid = UUID::Generate();
        VELA_EXPECT_TRUE(uuid.IsValid());
        VELA_EXPECT_TRUE(values.insert(uuid.Value()).second);
    }
}

VELA_TEST(Core, UuidStringRoundTrip)
{
    const UUID uuid = UUID::Generate();
    const std::string text = uuid.ToString();
    VELA_EXPECT_EQ(text.size(), 16u);
    VELA_EXPECT_EQ(UUID::FromString(text), uuid);
    VELA_EXPECT_EQ(UUID::FromString("0x" + text), uuid);
}

VELA_TEST(Core, UuidUninitializedIsNil)
{
    const UUID uuid;
    VELA_EXPECT_FALSE(uuid.IsValid());
    VELA_EXPECT_EQ(uuid.Value(), 0u);
    VELA_EXPECT_EQ(UUID::FromString("not-a-uuid").Value(), 0u);
    VELA_EXPECT_EQ(UUID::FromString("").Value(), 0u);
}

VELA_TEST(Core, UuidHashMatchesValue)
{
    const UUID uuid(0xDEADBEEF);
    VELA_EXPECT_EQ(std::hash<UUID>{}(uuid), std::hash<uint64_t>{}(0xDEADBEEF));
}

VELA_TEST(Core, FileSystemTextRoundTrip)
{
    const std::filesystem::path directory = CreateTempDirectory();
    const std::filesystem::path file = directory / "nested" / "file.txt";

    VELA_EXPECT_FALSE(FileSystem::Exists(file));
    VELA_EXPECT_TRUE(FileSystem::WriteTextFile(file, "hello vela\n"));
    VELA_EXPECT_TRUE(FileSystem::Exists(file));

    std::string contents;
    VELA_EXPECT_TRUE(FileSystem::ReadTextFile(file, contents));
    VELA_EXPECT_EQ(contents, std::string("hello vela\n"));

    FileSystem::Remove(directory);
}

VELA_TEST(Core, FileSystemBinaryRoundTrip)
{
    const std::filesystem::path directory = CreateTempDirectory();
    const std::filesystem::path file = directory / "data.bin";

    const std::array<uint8_t, 5> data{1, 2, 3, 250, 255};
    VELA_EXPECT_TRUE(FileSystem::WriteBinaryFile(file, data));

    std::vector<uint8_t> readBack;
    VELA_EXPECT_TRUE(FileSystem::ReadBinaryFile(file, readBack));
    VELA_REQUIRE_EQ(readBack.size(), data.size());
    for (size_t i = 0; i < data.size(); ++i)
        VELA_EXPECT_EQ(readBack[i], data[i]);

    FileSystem::Remove(directory);
}

VELA_TEST(Core, FileSystemMissingFile)
{
    std::string contents;
    VELA_EXPECT_FALSE(FileSystem::ReadTextFile("this/does/not/exist.txt", contents));
    VELA_EXPECT_FALSE(FileSystem::Exists("this/does/not/exist.txt"));
    VELA_EXPECT_FALSE(FileSystem::ReadTextFile("this/does/not/exist.txt").has_value());
}

VELA_TEST(Core, FileSystemDirectoryListingAndCopy)
{
    const std::filesystem::path directory = CreateTempDirectory();
    FileSystem::WriteTextFile(directory / "a.txt", "a");
    FileSystem::WriteTextFile(directory / "b.txt", "b");
    FileSystem::CreateDirectories(directory / "sub");
    FileSystem::WriteTextFile(directory / "sub" / "c.txt", "c");

    const auto flat = FileSystem::ListDirectory(directory, false);
    VELA_EXPECT_EQ(flat.size(), 3u);
    const auto recursive = FileSystem::ListDirectory(directory, true);
    VELA_EXPECT_EQ(recursive.size(), 4u);

    const std::filesystem::path copy = directory / "copy";
    VELA_EXPECT_TRUE(FileSystem::CopyDirectory(directory / "sub", copy));
    VELA_EXPECT_TRUE(FileSystem::Exists(copy / "c.txt"));

    FileSystem::Remove(directory);
}

VELA_TEST(Core, FileSystemExtensions)
{
    VELA_EXPECT_EQ(FileSystem::GetExtension("Assets/Model.GLTF"), std::string(".gltf"));
    VELA_EXPECT_EQ(FileSystem::GetFileName("Assets/Scene.velascene"), std::string("Scene.velascene"));
    VELA_EXPECT_EQ(FileSystem::GetFileNameWithoutExtension("Assets/Scene.velascene"), std::string("Scene"));
    VELA_EXPECT_EQ(FileSystem::ToGenericString(std::filesystem::path("a") / "b"), std::string("a/b"));
}

VELA_TEST(Core, VfsResolvesAgainstAssetRoot)
{
    const std::filesystem::path relative = VFS::Resolve("Scenes/Demo.velascene");
    VELA_EXPECT_TRUE(relative.is_absolute());
    VELA_EXPECT_FALSE(VFS::Exists("Scenes/ThisFileDoesNotExist.velascene"));
}

VELA_TEST(Core, LogSinkReceivesFormattedMessages)
{
    Test::LogCapture capture;
    VELA_CORE_INFO("number %d and %s", 42, "text");
    VELA_REQUIRE_EQ(capture.GetMessages().size(), 1u);
    VELA_EXPECT_TRUE(capture.Contains("number 42 and text"));
    VELA_EXPECT_EQ(capture.GetLevels()[0], LogLevel::Info);
}

VELA_TEST(Core, LogLevelFiltering)
{
    Test::LogCapture capture;
    Log::SetLevel(LogLevel::Warn);
    VELA_CORE_INFO("hidden message");
    VELA_CORE_WARN("visible message");
    Log::SetLevel(LogLevel::Trace);

    VELA_REQUIRE_EQ(capture.GetMessages().size(), 1u);
    VELA_EXPECT_TRUE(capture.Contains("visible message"));
}

VELA_TEST(Core, LogFileFlushesErrorsImmediately)
{
    // A crash must not swallow the diagnostics, so errors reach the file before
    // Log::Shutdown flushes the stream.
    const LogLevel previousLevel = Log::GetLevel();
    const std::filesystem::path path = std::filesystem::temp_directory_path() / "VelaLogFileTest.log";
    std::error_code ec;
    std::filesystem::remove(path, ec);

    Log::Shutdown();
    Log::Init(path);
    Log::SetLevel(LogLevel::Trace);

    VELA_CORE_ERROR("error reaches the file %d", 7);

    std::ifstream file(path, std::ios::binary);
    const std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    file.close();

    VELA_EXPECT_TRUE(content.find("Vela engine log") != std::string::npos);
    VELA_EXPECT_TRUE(content.find("error reaches the file 7") != std::string::npos);

    Log::Shutdown();
    Log::Init();
    Log::SetLevel(previousLevel);
    std::filesystem::remove(path, ec);
}

VELA_TEST(Math, TransformMatrixRoundTrip)
{
    Transform transform;
    transform.Translation = Vector3(1.0f, 2.0f, 3.0f);
    transform.Rotation = Vector3(15.0f, 40.0f, 5.0f);
    transform.Scale = Vector3(2.0f, 0.5f, 1.5f);

    Transform decomposed;
    decomposed.SetFromMatrix(transform.GetMatrix());

    VELA_EXPECT_TRUE(Math::NearlyEqual(decomposed.Translation, transform.Translation));
    VELA_EXPECT_TRUE(Math::NearlyEqual(decomposed.Scale, transform.Scale));

    const Vector3 forwardA = transform.GetForward();
    const Vector3 forwardB = decomposed.GetForward();
    VELA_EXPECT_NEAR(glm::dot(forwardA, forwardB), 1.0f, 1e-4f);
}

VELA_TEST(Math, TransformDirectionVectorsAreOrthonormal)
{
    Transform transform;
    transform.Rotation = Vector3(20.0f, 35.0f, 10.0f);

    const Vector3 forward = transform.GetForward();
    const Vector3 right = transform.GetRight();
    const Vector3 up = transform.GetUp();

    VELA_EXPECT_NEAR(glm::length(forward), 1.0f, 1e-4f);
    VELA_EXPECT_NEAR(glm::dot(forward, right), 0.0f, 1e-4f);
    VELA_EXPECT_NEAR(glm::dot(forward, up), 0.0f, 1e-4f);
    VELA_EXPECT_NEAR(glm::dot(right, up), 0.0f, 1e-4f);
}

VELA_TEST(Math, TransformDefaultIdentity)
{
    Transform transform;
    const Matrix4 matrix = transform.GetMatrix();
    for (int column = 0; column < 4; ++column)
    {
        for (int row = 0; row < 4; ++row)
            VELA_EXPECT_NEAR(matrix[column][row], column == row ? 1.0f : 0.0f, 1e-6f);
    }
}

VELA_TEST(Math, AxisAlignedBoxTransform)
{
    const AxisAlignedBox local = AxisAlignedBox::FromCenterExtents(Vector3(0.0f), Vector3(1.0f));

    Matrix4 transform = glm::translate(Matrix4(1.0f), Vector3(5.0f, 0.0f, 0.0f));
    transform = glm::rotate(transform, Radians(90.0f), Vector3(0.0f, 1.0f, 0.0f));

    const AxisAlignedBox world = AxisAlignedBox::TransformBounds(local, transform);
    VELA_EXPECT_NEAR(world.Center().x, 5.0f, 1e-4f);
    VELA_EXPECT_NEAR(world.Center().z, 0.0f, 1e-4f);
    VELA_EXPECT_NEAR(world.Extents().x, 1.0f, 1e-4f);
    VELA_EXPECT_TRUE(world.Contains(Vector3(5.0f, 0.0f, 0.0f)));
    VELA_EXPECT_FALSE(world.Contains(Vector3(5.0f, 5.0f, 0.0f)));
}

VELA_TEST(Math, RayPlaneIntersection)
{
    Ray ray;
    ray.Origin = Vector3(0.0f, 0.0f, 5.0f);
    ray.Direction = Vector3(0.0f, 0.0f, -1.0f);

    // Plane z = 0, normal (0,0,1), w = 0.
    const float distance = Math::IntersectRayPlane(ray, Vector4(0.0f, 0.0f, 1.0f, 0.0f));
    VELA_EXPECT_NEAR(distance, 5.0f, 1e-5f);
    VELA_EXPECT_NEAR(ray.At(distance).z, 0.0f, 1e-5f);

    ray.Direction = Vector3(0.0f, 0.0f, 1.0f);
    VELA_EXPECT_NEAR(Math::IntersectRayPlane(ray, Vector4(0.0f, 0.0f, 1.0f, 0.0f)), -1.0f, 1e-6f);
}

VELA_TEST(Math, SafeNormalizeHandlesZero)
{
    VELA_EXPECT_TRUE(Math::NearlyEqual(Math::SafeNormalize(Vector3(0.0f)), Vector3(0.0f)));
    VELA_EXPECT_TRUE(Math::NearlyEqual(Math::SafeNormalize(Vector3(0.0f, 0.0f, 0.0f), Vector3(0.0f, 1.0f, 0.0f)),
        Vector3(0.0f, 1.0f, 0.0f)));
    VELA_EXPECT_NEAR(glm::length(Math::SafeNormalize(Vector3(3.0f, 4.0f, 0.0f))), 1.0f, 1e-5f);
}

VELA_TEST(Json, ParseAndRoundTrip)
{
    json document = json::object();
    document["name"] = "Vela";
    document["values"] = json::array({1, 2, 3});
    document["transform"]["position"] = json::array({1.0f, 2.0f, 3.0f});

    const std::string text = Json::Serialize(document);
    json parsed;
    std::string error;
    VELA_REQUIRE(Json::Parse(text, parsed, &error));
    VELA_EXPECT_EQ(parsed["name"].get<std::string>(), std::string("Vela"));
    VELA_EXPECT_EQ(parsed["values"].size(), 3u);

    json invalid;
    VELA_EXPECT_FALSE(Json::Parse("{ not json", invalid, &error));
    VELA_EXPECT_FALSE(error.empty());
}

VELA_TEST(Json, VectorHelpers)
{
    json object = json::object();
    const Vector3 position(1.5f, -2.0f, 3.25f);
    Json::WriteVector3(object, "position", position);

    const Vector3 read = Json::ReadVector3(object, "position");
    VELA_EXPECT_TRUE(Math::NearlyEqual(read, position));
    VELA_EXPECT_TRUE(Math::NearlyEqual(Json::ReadVector3(object, "missing", Vector3(9.0f)), Vector3(9.0f)));

    const Vector4 color(0.1f, 0.2f, 0.3f, 1.0f);
    Json::WriteVector4(object, "color", color);
    VELA_EXPECT_NEAR(Json::ReadVector4(object, "color").w, 1.0f, 1e-6f);
}
