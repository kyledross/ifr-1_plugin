#include <gtest/gtest.h>
#include <gmock/gmock.h>
#include "ui/BrowserBridge.h"
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;

namespace {

class BridgeMockSDK : public IXPlaneSDK {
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

} // namespace

TEST(BrowserBridgeTest, SaveRejectsStaleAircraftAndSavesValidConfig) {
    const fs::path root = fs::temp_directory_path() / "ifr1flex_bridge_test";
    fs::remove_all(root);
    fs::create_directories(root / "configs");
    {
        std::ofstream lic(root / "LICENSE");
        lic << "Apache License 2.0\n";
    }

    BridgeMockSDK sdk;
    ON_CALL(sdk, Log(::testing::_, ::testing::_)).WillByDefault(::testing::Return());

    ConfigManager cfgMgr(root / "configs");
    SettingsManager settingsMgr(root / "settings.json");
    ifr1::catalog::SimulatorCatalog catalog;

    nlohmann::json activeCfg = {
        {"name", "Cessna Skyhawk"},
        {"aircraft_name", "Cessna Skyhawk"},
        {"aircraft_relative_path", "Aircraft/C172.acf"},
        {"modes", nlohmann::json::object()},
        {"output", nlohmann::json::object()}
    };

    bool callbackCalled = false;
    ifr1::ui::BrowserBridge bridge(
        cfgMgr, settingsMgr, catalog, sdk, root,
        [&]() {
            return ifr1::ui::RuntimeState{
                .activeConfig = activeCfg,
                .aircraftRelativePath = "Aircraft/C172.acf",
                .aircraftName = "Cessna Skyhawk",
                .connected = true,
                .modeKey = "com1",
                .modeIndex = 0,
                .shifted = false,
            };
        },
        [&](const nlohmann::json& saved) {
            activeCfg = saved;
            callbackCalled = true;
        });

    // Stale aircraft rejection
    const std::string staleRes = bridge.HandleSaveConfig(nlohmann::json{
        {"aircraftConfig", {{"aircraft_relative_path", "Aircraft/Other.acf"}}}
    }.dump());
    EXPECT_FALSE(nlohmann::json::parse(staleRes)["ok"].get<bool>());
    EXPECT_FALSE(callbackCalled);

    // Valid save
    const std::string okRes = bridge.HandleSaveConfig(nlohmann::json{
        {"aircraftConfig", {
            {"aircraft_relative_path", "Aircraft/C172.acf"},
            {"modes", {{"com1", {{"description", "Updated"}}}}},
            {"output", nlohmann::json::object()}
        }},
        {"globalSettings", {{"osd_position", "upper-right"}}}
    }.dump());
    EXPECT_TRUE(nlohmann::json::parse(okRes)["ok"].get<bool>());
    EXPECT_TRUE(callbackCalled);
    EXPECT_EQ(settingsMgr.GetString("osd-position"), "upper-right");

    // Malformed payload is rejected
    const std::string badRes = bridge.HandleSaveConfig(nlohmann::json{
        {"aircraftConfig", {{"aircraft_relative_path", "Aircraft/C172.acf"}, {"modes", "oops"}}}
    }.dump());
    EXPECT_FALSE(nlohmann::json::parse(badRes)["ok"].get<bool>());

    // Legal text
    const std::string legalRes = bridge.HandleGetLegalText();
    const auto legalJson = nlohmann::json::parse(legalRes);
    EXPECT_TRUE(legalJson["ok"].get<bool>());
    EXPECT_NE(legalJson["text"].get<std::string>().find("Apache License 2.0"), std::string::npos);

    // URL validation
    EXPECT_TRUE(ifr1::ui::BrowserBridge::IsAllowedExternalUrl("https://buymeacoffee.com/kyledross"));
    EXPECT_FALSE(ifr1::ui::BrowserBridge::IsAllowedExternalUrl("http://example.com"));
    EXPECT_FALSE(ifr1::ui::BrowserBridge::IsAllowedExternalUrl("file:///etc/passwd"));

    fs::remove_all(root);
}
