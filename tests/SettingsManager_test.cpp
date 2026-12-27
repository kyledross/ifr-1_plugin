/*
 *   Copyright 2026 Kyle D. Ross
 *
 *   Licensed under the Apache License, Version 2.0 (the "License");
 *   you may not use this file except in compliance with the License.
 *   You may obtain a copy of the License at
 *
 *       http://www.apache.org/licenses/LICENSE-2.0
 *
 *   Unless required by applicable law or agreed to in writing, software
 *   distributed under the License is distributed on an "AS IS" BASIS,
 *   WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *   See the License for the specific language governing permissions and
 *   limitations under the License.
 */

#include <gtest/gtest.h>
#include <gmock/gmock.h>
#include "MockXPlaneSDK.h"
#include "SettingsManager.h"
#include <filesystem>
#include <fstream>

namespace {

using MockXPlaneSDKForSettings = ::testing::NiceMock<MockXPlaneSDK>;

class SettingsManagerTest : public ::testing::Test {
protected:
    void SetUp() override {
        tempDir = std::filesystem::temp_directory_path() / "ifr1flex_settings_test";
        std::filesystem::remove_all(tempDir);
        std::filesystem::create_directories(tempDir);
    }

    void TearDown() override {
        std::filesystem::remove_all(tempDir);
    }

    std::filesystem::path tempDir;
};

} // namespace

TEST_F(SettingsManagerTest, LoadsDefaultsWhenFileNotFound) {
    MockXPlaneSDKForSettings sdk;
    const std::filesystem::path testPath = tempDir / "non_existent_settings.json";
    EXPECT_CALL(sdk, Log(::testing::_, ::testing::_)).WillRepeatedly(::testing::Return());

    SettingsManager manager(testPath);
    manager.Load(sdk);
    
    EXPECT_EQ("disabled", manager.GetString("osd-position"));
    EXPECT_TRUE(std::filesystem::exists(testPath));
}

TEST_F(SettingsManagerTest, SavesAndLoadsSettings) {
    MockXPlaneSDKForSettings sdk;
    const std::filesystem::path testPath = tempDir / "test_settings.json";
    EXPECT_CALL(sdk, Log(::testing::_, ::testing::_)).WillRepeatedly(::testing::Return());

    {
        SettingsManager manager(testPath);
        manager.SetString("osd-position", "upper-right");
        manager.Save(sdk);
    }
    
    {
        SettingsManager manager(testPath);
        manager.Load(sdk);
        EXPECT_EQ("upper-right", manager.GetString("osd-position"));
    }
}

TEST_F(SettingsManagerTest, HandlesInvalidJson) {
    MockXPlaneSDKForSettings sdk;
    const std::filesystem::path testPath = tempDir / "invalid_settings.json";
    
    std::ofstream file(testPath);
    file << "{ invalid json [";
    file.close();

    EXPECT_CALL(sdk, Log(LogLevel::Error, ::testing::_)).Times(::testing::AtLeast(1));
    EXPECT_CALL(sdk, Log(LogLevel::Info, ::testing::_)).WillRepeatedly(::testing::Return());

    SettingsManager manager(testPath);
    manager.Load(sdk);
    
    // Should still have defaults
    EXPECT_EQ("disabled", manager.GetString("osd-position"));
    EXPECT_TRUE(std::filesystem::exists(testPath.string() + ".corrupt"));
}

TEST_F(SettingsManagerTest, GetStringReturnsDefaultWhenNotFound) {
    MockXPlaneSDKForSettings sdk;
    const std::filesystem::path testPath = tempDir / "test_default_settings.json";
    EXPECT_CALL(sdk, Log(::testing::_, ::testing::_)).WillRepeatedly(::testing::Return());

    SettingsManager manager(testPath);
    EXPECT_EQ("default-value", manager.GetString("non-existent-key", "default-value"));
    EXPECT_EQ("", manager.GetString("another-non-existent-key"));
}

TEST_F(SettingsManagerTest, CorruptFileIsPreservedBeforeNextSave) {
    MockXPlaneSDKForSettings sdk;
    EXPECT_CALL(sdk, Log(::testing::_, ::testing::_)).WillRepeatedly(::testing::Return());

    const std::filesystem::path path = tempDir / "corrupt_settings_test.json";
    {
        std::ofstream out(path);
        out << "{ \"options\": [ {\"option-name\": ";
    }

    SettingsManager manager(path);
    manager.Load(sdk);
    EXPECT_EQ("disabled", manager.GetString("osd-position"));
    EXPECT_TRUE(manager.Save(sdk));

    std::ifstream preserved(path.string() + ".corrupt");
    std::string content((std::istreambuf_iterator<char>(preserved)), std::istreambuf_iterator<char>());
    EXPECT_NE(content.find("option-name"), std::string::npos);
}

TEST_F(SettingsManagerTest, SaveKeepsBackupAndUnknownOptions) {
    MockXPlaneSDKForSettings sdk;
    EXPECT_CALL(sdk, Log(::testing::_, ::testing::_)).WillRepeatedly(::testing::Return());

    const std::filesystem::path path = tempDir / "backup_settings_test.json";
    {
        std::ofstream out(path);
        out << R"({"options":[{"option-name":"osd-position","value":"upper-right"},)"
               R"({"option-name":"future-option","value":"x"},)"
               R"({"option-name":"typed","value":5}]})";
    }

    SettingsManager manager(path);
    manager.Load(sdk);
    EXPECT_EQ("upper-right", manager.GetString("osd-position"));
    EXPECT_EQ("x", manager.GetString("future-option"));
    EXPECT_TRUE(manager.Save(sdk));
    EXPECT_TRUE(std::filesystem::exists(path.string() + ".bak"));

    SettingsManager reloaded(path);
    reloaded.Load(sdk);
    EXPECT_EQ("x", reloaded.GetString("future-option"));
    EXPECT_EQ("upper-right", reloaded.GetString("osd-position"));
}
