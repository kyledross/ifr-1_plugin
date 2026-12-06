#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <filesystem>
#include <fstream>
#include <vector>
#include <string>

namespace fs = std::filesystem;

class ConfigValidationTest : public ::testing::Test {
protected:
    static std::string GetConfigDir() {
#ifdef TEST_CONFIG_DIR
        if (fs::exists(TEST_CONFIG_DIR) && fs::is_directory(TEST_CONFIG_DIR)) {
            return TEST_CONFIG_DIR;
        }
#endif
        std::vector<std::string> searchPaths = {
            "configs",
            "../configs",
            "../../configs",
            "../../../configs"
        };

        for (const auto& path : searchPaths) {
            if (fs::exists(path) && fs::is_directory(path)) {
                return path;
            }
        }
        return "";
    }
};

TEST_F(ConfigValidationTest, ValidateAllConfigs) {
    std::string configDir = GetConfigDir();
    ASSERT_NE(configDir, "") << "Could not find configs directory.";

    int validatedCount = 0;
    for (const auto& entry : fs::directory_iterator(configDir)) {
        if (entry.path().extension() == ".json") {
            std::string filename = entry.path().filename().string();
            SCOPED_TRACE("Validating config file: " + filename);

            std::ifstream file(entry.path());
            ASSERT_TRUE(file.is_open()) << "Could not open file";

            nlohmann::json config;
            try {
                file >> config;
            } catch (const nlohmann::json::parse_error& e) {
                FAIL() << "JSON parse error: " << e.what();
            }

            EXPECT_TRUE(config.contains("name")) << "Missing root key 'name'";
            EXPECT_TRUE(config.contains("modes")) << "Missing root key 'modes'";
            EXPECT_TRUE(config.contains("output")) << "Missing root key 'output'";

            if (config.contains("modes")) {
                EXPECT_TRUE(config["modes"].is_object()) << "'modes' is not an object";
            }
            if (config.contains("output")) {
                EXPECT_TRUE(config["output"].is_object()) << "'output' is not an object";
            }

            if (!config.value("fallback", false)) {
                EXPECT_TRUE(config.contains("aircraft_relative_path")) << "Missing 'aircraft_relative_path'";
                EXPECT_TRUE(config.contains("aircraft_name")) << "Missing 'aircraft_name'";
                EXPECT_FALSE(config.contains("aircraft")) << "Unexpected legacy 'aircraft' array";
            }

            validatedCount++;
        }
    }

    EXPECT_EQ(validatedCount, 13) << "Expected 12 per-aircraft configs plus generic.json";
}
