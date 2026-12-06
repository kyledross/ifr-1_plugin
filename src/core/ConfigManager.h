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

#pragma once
#include "XPlaneSDK.h"
#include <filesystem>
#include <optional>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>

struct AircraftSummary {
    std::string aircraftRelativePath;
    std::string aircraftName;
    std::string filename;
};

class ConfigManager {
public:
    ConfigManager() = default;
    explicit ConfigManager(std::filesystem::path configDirectory);

    void SetConfigDirectory(std::filesystem::path directoryPath);
    const std::filesystem::path& GetConfigDirectory() const { return m_configDir; }

    /**
     * @brief Loads all JSON configurations from the specified directory.
     * @param directoryPath Path to the directory containing .json files.
     * @param sdk Reference to X-Plane SDK for logging.
     * @return Number of configurations loaded.
     */
    size_t LoadConfigs(const std::string& directoryPath, IXPlaneSDK& sdk);

    /**
     * @brief Finds the configuration that matches the given aircraft filename.
     * @param aircraftFilename The filename or relative path of the .acf file.
     * @param sdk Reference to X-Plane SDK for logging.
     * @return The matching JSON configuration, or fallback/empty json if not found.
     */
    [[nodiscard]] nlohmann::json GetConfigForAircraft(const std::string& aircraftFilename, IXPlaneSDK& sdk) const;

    /**
     * @brief Loads an existing per-aircraft configuration matching relativePath,
     *        or creates and persists a new config stubbed from generic.json.
     */
    nlohmann::json LoadOrCreateForAircraft(const std::string& relativePath,
                                           const std::string& uiName,
                                           IXPlaneSDK& sdk);

    /**
     * @brief Saves an aircraft configuration atomically to the config directory.
     */
    bool SaveAircraftConfig(const nlohmann::json& config, IXPlaneSDK& sdk);

    /**
     * @brief Lists all saved per-aircraft configuration files sorted by display name.
     */
    [[nodiscard]] std::vector<AircraftSummary> ListSavedAircraft(IXPlaneSDK& sdk) const;

    /**
     * @brief Copies modes (and optionally output LEDs) from sourceRelativePath
     *        (or "__generic__" for the generic fallback template) into dest
     *        without altering dest's aircraft identity.
     */
    bool CopyConfigFrom(const std::string& sourceRelativePath,
                        nlohmann::json& dest,
                        bool includeLeds,
                        IXPlaneSDK& sdk) const;

    [[nodiscard]] const nlohmann::json& GetFallbackTemplate() const { return m_fallbackConfig; }

private:
    std::optional<std::filesystem::path> FindFileForAircraft(const std::string& relativePath) const;
    std::filesystem::path AllocateFilenameForAircraft(const std::string& relativePath,
                                                      const std::string& uiName) const;
    nlohmann::json BuildStubFromTemplate(const std::string& relativePath,
                                         const std::string& uiName) const;

    static bool WriteJsonAtomic(const std::filesystem::path& targetPath,
                                const nlohmann::json& payload,
                                IXPlaneSDK& sdk);
    static std::optional<nlohmann::json> ReadJsonFile(const std::filesystem::path& filePath,
                                                      IXPlaneSDK* sdk);

    std::filesystem::path m_configDir;
    std::vector<nlohmann::json> m_configs;
    nlohmann::json m_fallbackConfig;
};
