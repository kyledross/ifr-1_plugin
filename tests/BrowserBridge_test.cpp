#include <gtest/gtest.h>
#include <gmock/gmock.h>
#include "MockXPlaneSDK.h"
#include "ui/BrowserBridge.h"
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;

using BridgeMockSDK = ::testing::NiceMock<MockXPlaneSDK>;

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
