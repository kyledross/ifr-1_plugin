#include <gtest/gtest.h>
#include <gmock/gmock.h>
#include "ConfigManager.h"
#include <fstream>
#include <filesystem>

namespace fs = std::filesystem;

class MockXPlaneSDK : public IXPlaneSDK {
public:
    MOCK_METHOD(void*, FindDataRef, (const char* name), (override));
    MOCK_METHOD(int, GetDataRefTypes, (void* dataRef), (override));
    MOCK_METHOD(int, GetDatai, (void* dataRef), (override));
    MOCK_METHOD(void, SetDatai, (void* dataRef, int value), (override));
    MOCK_METHOD(float, GetDataf, (void* dataRef), (override));
    MOCK_METHOD(void, SetDataf, (void* dataRef, float value), (override));
    MOCK_METHOD(int, GetDataiArray, (void* dataRef, int index), (override));
    MOCK_METHOD(void, SetDataiArray, (void* dataRef, int value, int index), (override));
    MOCK_METHOD(float, GetDatafArray, (void* dataRef, int index), (override));
    MOCK_METHOD(void, SetDatafArray, (void* dataRef, float value, int index), (override));
    MOCK_METHOD(int, GetDatab, (void* dataRef, void* outData, int offset, int maxLength), (override));
    MOCK_METHOD(void*, FindCommand, (const char* name), (override));
    MOCK_METHOD(void, CommandOnce, (void* commandRef), (override));
    MOCK_METHOD(void, CommandBegin, (void* commandRef), (override));
    MOCK_METHOD(void, CommandEnd, (void* commandRef), (override));
    MOCK_METHOD(void, Log, (LogLevel level, const char* string), (override));
    MOCK_METHOD(void, SetLogLevel, (LogLevel level), (override));
    MOCK_METHOD(LogLevel, GetLogLevel, (), (const, override));
    MOCK_METHOD(float, GetElapsedTime, (), (override));
    MOCK_METHOD(std::string, GetSystemPath, (), (override));
    MOCK_METHOD(bool, FileExists, (const std::string& path), (override));
    MOCK_METHOD(void, PlaySound, (const std::string& path), (override));
    MOCK_METHOD(void, DrawString, (const float color[4], int x, int y, const char* string), (override));
    MOCK_METHOD(void, DrawRectangle, (const float color[4], int l, int t, int r, int b), (override));
    MOCK_METHOD(void, DrawRectangleOutline, (const float color[4], int l, int t, int r, int b), (override));
    MOCK_METHOD(int, MeasureString, (const char* string), (override));
    MOCK_METHOD(int, GetFontHeight, (), (override));
    MOCK_METHOD(void, GetScreenSize, (int* outWidth, int* outHeight), (override));
    MOCK_METHOD(void*, CreateWindowEx, (const WindowCreateParams& params), (override));
    MOCK_METHOD(void, DestroyWindow, (void* windowId), (override));
    MOCK_METHOD(void, SetWindowVisible, (void* windowId, int visible), (override));
    MOCK_METHOD(void, SetWindowGeometry, (void* windowId, int left, int top, int right, int bottom), (override));
    MOCK_METHOD(void, GetWindowGeometry, (void* windowId, int* outLeft, int* outTop, int* outRight, int* outBottom), (override));
    MOCK_METHOD(void, GetScreenBoundsGlobal, (int* outLeft, int* outTop, int* outRight, int* outBottom), (override));
};

class ConfigManagerTest : public ::testing::Test {
protected:
    void SetUp() override {
        testConfigDir = fs::temp_directory_path() / "ifr1flex_test_configs";
        fs::remove_all(testConfigDir);
        fs::create_directories(testConfigDir);
        ON_CALL(mockSdk, Log(::testing::_, ::testing::_)).WillByDefault(::testing::Return());
    }

    void TearDown() override {
        fs::remove_all(testConfigDir);
    }

    void CreateTestConfig(const std::string& filename, const nlohmann::json& content) {
        std::ofstream file(testConfigDir / filename);
        file << content.dump(2);
    }

    fs::path testConfigDir;
    MockXPlaneSDK mockSdk;
};

TEST_F(ConfigManagerTest, LoadConfigs_LoadsMultipleFiles) {
    CreateTestConfig("config1.json", {{"aircraft_relative_path", "Aircraft/A/A.acf"}});
    CreateTestConfig("config2.json", {{"aircraft_relative_path", "Aircraft/B/B.acf"}});
    CreateTestConfig("not_json.txt", {{"not", "json"}});

    ConfigManager manager;
    size_t loaded = manager.LoadConfigs(testConfigDir.string(), mockSdk);
    EXPECT_EQ(loaded, 2);
}

TEST_F(ConfigManagerTest, LoadConfigs_IncludesFallbackInCount) {
    CreateTestConfig("generic.json", {{"fallback", true}, {"modes", nlohmann::json::object()}, {"output", nlohmann::json::object()}});
    CreateTestConfig("specific.json", {{"aircraft_relative_path", "Aircraft/S/S.acf"}});

    ConfigManager manager;
    size_t loaded = manager.LoadConfigs(testConfigDir.string(), mockSdk);
    EXPECT_EQ(loaded, 2);
}

TEST_F(ConfigManagerTest, LoadOrCreateForAircraft_MatchesExistingAndStubsFromGeneric) {
    CreateTestConfig("generic.json", {
        {"name", "Generic Fallback"},
        {"fallback", true},
        {"modes", {{"com1", {{"description", "COM1"}}}}},
        {"output", {{"ap", {{"conditions", nlohmann::json::array()}}}}}
    });
    CreateTestConfig("Cessna_Skyhawk.json", {
        {"name", "Cessna Skyhawk"},
        {"aircraft_name", "Cessna Skyhawk"},
        {"aircraft_relative_path", "Aircraft/Laminar Research/Cessna 172 SP/Cessna_172SP.acf"},
        {"modes", {{"com1", {{"description", "C172"}}}}},
        {"output", nlohmann::json::object()}
    });

    ConfigManager manager;
    manager.LoadConfigs(testConfigDir.string(), mockSdk);

    auto existing = manager.LoadOrCreateForAircraft(
        "Aircraft/Laminar Research/Cessna 172 SP/Cessna_172SP.acf",
        "Cessna Skyhawk",
        mockSdk);
    EXPECT_EQ(existing["modes"]["com1"]["description"], "C172");

    auto created = manager.LoadOrCreateForAircraft(
        "Aircraft/Laminar Research/New Plane/NewPlane.acf",
        "New Plane",
        mockSdk);
    EXPECT_EQ(created["aircraft_relative_path"], "Aircraft/Laminar Research/New Plane/NewPlane.acf");
    EXPECT_EQ(created["aircraft_name"], "New Plane");
    EXPECT_FALSE(created.contains("fallback"));
    EXPECT_EQ(created["modes"]["com1"]["description"], "COM1");
    EXPECT_TRUE(fs::exists(testConfigDir / "New_Plane.json"));
}

TEST_F(ConfigManagerTest, LoadOrCreateForAircraft_SkipsStubCreationWhenPrimaryHasInvalidJson) {
    CreateTestConfig("generic.json", {{"fallback", true}, {"modes", nlohmann::json::object()}, {"output", nlohmann::json::object()}});
    {
        std::ofstream bad(testConfigDir / "Broken_Plane.json");
        bad << "{ invalid json ";
    }

    ConfigManager manager;
    manager.LoadConfigs(testConfigDir.string(), mockSdk);

    auto stub = manager.LoadOrCreateForAircraft("Aircraft/Broken/Broken.acf", "Broken Plane", mockSdk);
    EXPECT_EQ(stub["aircraft_name"], "Broken Plane");

    // Ensure no duplicate hashed file was created and Broken_Plane.json was not overwritten
    int jsonCount = 0;
    for (const auto& entry : fs::directory_iterator(testConfigDir)) {
        if (entry.path().extension() == ".json") ++jsonCount;
    }
    EXPECT_EQ(jsonCount, 2);
}

TEST_F(ConfigManagerTest, ListSavedAircraft_ExcludesFallbackAndSortsByName) {
    CreateTestConfig("generic.json", {{"fallback", true}, {"name", "Generic"}});
    CreateTestConfig("b.json", {{"aircraft_relative_path", "Aircraft/B.acf"}, {"aircraft_name", "Zulu"}});
    CreateTestConfig("a.json", {{"aircraft_relative_path", "Aircraft/A.acf"}, {"aircraft_name", "Alpha"}});

    ConfigManager manager(testConfigDir);
    auto list = manager.ListSavedAircraft(mockSdk);
    ASSERT_EQ(list.size(), 2u);
    EXPECT_EQ(list[0].aircraftName, "Alpha");
    EXPECT_EQ(list[1].aircraftName, "Zulu");
}

TEST_F(ConfigManagerTest, CopyConfigFrom_CopiesModesAndOptionallyLedsWithoutChangingIdentity) {
    CreateTestConfig("generic.json", {
        {"fallback", true},
        {"modes", {{"com1", {{"description", "Generic"}}}}},
        {"output", {{"ap", {{"conditions", nlohmann::json::array()}}}}}
    });
    CreateTestConfig("src.json", {
        {"aircraft_relative_path", "Aircraft/Src.acf"},
        {"aircraft_name", "Source Plane"},
        {"modes", {{"nav1", {{"description", "SrcNav1"}}}}},
        {"output", {{"hdg", {{"conditions", nlohmann::json::array()}}}}}
    });

    ConfigManager manager;
    manager.LoadConfigs(testConfigDir.string(), mockSdk);

    nlohmann::json dest = {
        {"aircraft_relative_path", "Aircraft/Dest.acf"},
        {"aircraft_name", "Dest Plane"},
        {"name", "Dest Plane"},
        {"modes", nlohmann::json::object()},
        {"output", {{"vs", {{"conditions", nlohmann::json::array()}}}}}
    };

    ASSERT_TRUE(manager.CopyConfigFrom("Aircraft/Src.acf", dest, false, mockSdk));
    EXPECT_EQ(dest["aircraft_relative_path"], "Aircraft/Dest.acf");
    EXPECT_EQ(dest["aircraft_name"], "Dest Plane");
    EXPECT_TRUE(dest["modes"].contains("nav1"));
    EXPECT_TRUE(dest["output"].contains("vs"));
    EXPECT_FALSE(dest["output"].contains("hdg"));

    ASSERT_TRUE(manager.CopyConfigFrom("Aircraft/Src.acf", dest, true, mockSdk));
    EXPECT_TRUE(dest["output"].contains("hdg"));
    EXPECT_FALSE(dest["output"].contains("vs"));
}
