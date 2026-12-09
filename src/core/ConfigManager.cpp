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

#include "ConfigManager.h"
#include "Logger.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace fs = std::filesystem;

namespace {

uint32_t Fnv1a32(std::string_view input) {
    uint32_t hash = 2166136261u;
    for (unsigned char ch : input) {
        hash ^= ch;
        hash *= 16777619u;
    }
    return hash;
}

std::string HexHash8(std::string_view input) {
    std::ostringstream oss;
    oss << std::hex << std::nouppercase << std::setw(8) << std::setfill('0') << Fnv1a32(input);
    return oss.str();
}

std::string SanitizeStem(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    bool lastUnderscore = false;
    for (unsigned char ch : raw) {
        if (std::isalnum(ch) || ch == '-' || ch == '_') {
            out.push_back(static_cast<char>(ch));
            lastUnderscore = false;
        } else if (!lastUnderscore) {
            out.push_back('_');
            lastUnderscore = true;
        }
    }
    while (!out.empty() && out.front() == '_') {
        out.erase(out.begin());
    }
    while (!out.empty() && out.back() == '_') {
        out.pop_back();
    }
    if (out.empty()) {
        out = "aircraft";
    }
    if (out.size() > 64) {
        out.resize(64);
    }
    return out;
}

} // namespace

ConfigManager::ConfigManager(std::filesystem::path configDirectory)
    : m_configDir(std::move(configDirectory)) {}

void ConfigManager::SetConfigDirectory(std::filesystem::path directoryPath) {
    m_configDir = std::move(directoryPath);
}

size_t ConfigManager::LoadConfigs(const std::string& directoryPath, IXPlaneSDK& sdk) {
    m_configDir = directoryPath;
    m_configs.clear();
    m_fallbackConfig.clear();

    IFR1_LOG_INFO(sdk, "Loading configurations from: {}", directoryPath);

    std::error_code ec;
    if (!fs::exists(directoryPath, ec) || !fs::is_directory(directoryPath, ec)) {
        IFR1_LOG_ERROR(sdk, "Config directory does not exist or is not a directory.");
        return 0;
    }

    for (const auto& entry : fs::directory_iterator(directoryPath, ec)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".json") {
            continue;
        }
        auto jsonOpt = ReadJsonFile(entry.path(), &sdk);
        if (!jsonOpt) {
            continue;
        }

        nlohmann::json config = std::move(*jsonOpt);
        if (!config.contains("name")) {
            config["name"] = config.value("aircraft_name", entry.path().stem().string());
        }

        const std::string configName = config["name"];
        const bool isFallback = config.value("fallback", false);
        const bool hasOutput = config.contains("output");

        IFR1_LOG_INFO(sdk, "  - Loaded {}{}{}", configName, (isFallback ? " (fallback)" : ""),
                      (hasOutput ? " [has output]" : " [NO OUTPUT!]"));

        if (isFallback) {
            m_fallbackConfig = std::move(config);
        } else {
            m_configs.push_back(std::move(config));
        }
    }

    if (m_fallbackConfig.empty()) {
        IFR1_LOG_INFO(sdk, "No fallback configuration was found.");
    }

    return m_configs.size() + (m_fallbackConfig.empty() ? 0 : 1);
}

nlohmann::json ConfigManager::GetConfigForAircraft(const std::string& aircraftFilename, IXPlaneSDK& sdk) const {
    IFR1_LOG_INFO(sdk, "Matching configuration for aircraft: {}", aircraftFilename);

    // 1. Exact per-aircraft match via aircraft_relative_path
    for (const auto& config : m_configs) {
        const std::string relPath = config.value("aircraft_relative_path", std::string{});
        if (!relPath.empty() && relPath == aircraftFilename) {
            IFR1_LOG_INFO(sdk, "  - Matched exact aircraft config: {}", config.value("name", "unknown"));
            return config;
        }
    }

    // 2. Legacy pattern array match
    for (const auto& config : m_configs) {
        if (config.contains("aircraft") && config["aircraft"].is_array()) {
            for (const auto& aircraft : config["aircraft"]) {
                if (aircraft.is_string()) {
                    std::string aircraftPattern = aircraft.get<std::string>();
                    if (aircraftFilename.find(aircraftPattern) != std::string::npos) {
                        IFR1_LOG_INFO(sdk, "  - Matched specific config: {}", config.value("name", "unknown"));
                        return config;
                    }
                }
            }
        }
    }

    if (!m_fallbackConfig.empty()) {
        IFR1_LOG_INFO(sdk, "  - No specific match, using fallback: {}", m_fallbackConfig.value("name", "unknown"));
        return m_fallbackConfig;
    }

    IFR1_LOG_INFO(sdk, "  - No match found and no fallback available.");
    return {};
}

nlohmann::json ConfigManager::BuildStubFromTemplate(const std::string& relativePath,
                                                    const std::string& uiName) const {
    nlohmann::json stub;
    if (!m_fallbackConfig.empty() && m_fallbackConfig.is_object()) {
        stub = m_fallbackConfig;
    } else {
        stub = nlohmann::json::object();
    }

    stub.erase("fallback");
    stub.erase("aircraft");

    std::string displayName = uiName.empty()
        ? fs::path(relativePath).stem().string()
        : uiName;
    if (displayName.empty()) {
        displayName = "Unknown Aircraft";
    }

    stub["aircraft_relative_path"] = relativePath;
    stub["aircraft_name"] = displayName;
    stub["name"] = displayName;
    if (!stub.contains("debug")) {
        stub["debug"] = false;
    }
    if (!stub.contains("modes") || !stub["modes"].is_object()) {
        stub["modes"] = nlohmann::json::object();
    }
    if (!stub.contains("output") || !stub["output"].is_object()) {
        stub["output"] = nlohmann::json::object();
    }
    return stub;
}

nlohmann::json ConfigManager::LoadOrCreateForAircraft(const std::string& relativePath,
                                                      const std::string& uiName,
                                                      IXPlaneSDK& sdk) {
    if (relativePath.empty()) {
        return {};
    }

    std::error_code ec;
    fs::create_directories(m_configDir, ec);

    if (const auto existing = FindFileForAircraft(relativePath)) {
        if (auto jsonOpt = ReadJsonFile(*existing, &sdk)) {
            nlohmann::json cfg = std::move(*jsonOpt);
            if (!uiName.empty() && cfg.value("aircraft_name", std::string{}) != uiName) {
                cfg["aircraft_name"] = uiName;
                cfg["name"] = uiName;
                SaveAircraftConfig(cfg, sdk);
            } else if (!cfg.contains("name")) {
                cfg["name"] = cfg.value("aircraft_name", existing->stem().string());
            }
            return cfg;
        }
    }

    nlohmann::json stub = BuildStubFromTemplate(relativePath, uiName);

    // Avoid creating a duplicate hashed stub if the primary candidate file already
    // exists on disk with a JSON syntax error that the user may want to repair.
    const std::string rawStem = stub["aircraft_name"].get<std::string>();
    const std::string base = SanitizeStem(rawStem);
    const fs::path primaryCandidate = m_configDir / (base + ".json");
    if (fs::exists(primaryCandidate, ec) && !ReadJsonFile(primaryCandidate, nullptr)) {
        IFR1_LOG_ERROR(sdk, "Skipping stub creation because existing config file has invalid JSON: {}",
                       primaryCandidate.string());
        return stub;
    }

    SaveAircraftConfig(stub, sdk);
    return stub;
}

bool ConfigManager::SaveAircraftConfig(const nlohmann::json& config, IXPlaneSDK& sdk) {
    if (!config.is_object()) {
        IFR1_LOG_ERROR(sdk, "Cannot save aircraft config: JSON root is not an object.");
        return false;
    }
    const std::string relPath = config.value("aircraft_relative_path", std::string{});
    if (relPath.empty()) {
        IFR1_LOG_ERROR(sdk, "Cannot save aircraft config: missing aircraft_relative_path.");
        return false;
    }
    if (m_configDir.empty()) {
        IFR1_LOG_ERROR(sdk, "Cannot save aircraft config: config directory is not set.");
        return false;
    }

    std::error_code ec;
    fs::create_directories(m_configDir, ec);

    fs::path targetPath;
    if (const auto existing = FindFileForAircraft(relPath)) {
        targetPath = *existing;
    } else {
        targetPath = AllocateFilenameForAircraft(relPath, config.value("aircraft_name", std::string{}));
    }

    nlohmann::json toWrite = config;
    toWrite.erase("fallback");
    toWrite.erase("aircraft");
    if (!toWrite.contains("name") || !toWrite["name"].is_string() || toWrite["name"].get<std::string>().empty()) {
        toWrite["name"] = toWrite.value("aircraft_name", fs::path(relPath).stem().string());
    }

    if (!WriteJsonAtomic(targetPath, toWrite, sdk)) {
        return false;
    }

    // Keep in-memory list in sync
    bool updated = false;
    for (auto& cfg : m_configs) {
        if (cfg.value("aircraft_relative_path", std::string{}) == relPath) {
            cfg = toWrite;
            updated = true;
            break;
        }
    }
    if (!updated) {
        m_configs.push_back(std::move(toWrite));
    }

    return true;
}

std::vector<AircraftSummary> ConfigManager::ListSavedAircraft(IXPlaneSDK& sdk) const {
    std::vector<AircraftSummary> list;
    std::error_code ec;
    if (m_configDir.empty() || !fs::exists(m_configDir, ec)) {
        return list;
    }

    for (const auto& entry : fs::directory_iterator(m_configDir, ec)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".json") {
            continue;
        }
        const auto jsonOpt = ReadJsonFile(entry.path(), &sdk);
        if (!jsonOpt) {
            continue;
        }
        if (jsonOpt->value("fallback", false)) {
            continue;
        }
        const std::string relPath = jsonOpt->value("aircraft_relative_path", std::string{});
        if (relPath.empty()) {
            continue;
        }
        std::string name = jsonOpt->value("aircraft_name", std::string{});
        if (name.empty()) {
            name = jsonOpt->value("name", fs::path(relPath).stem().string());
        }
        list.push_back(AircraftSummary{
            .aircraftRelativePath = relPath,
            .aircraftName = std::move(name),
            .filename = entry.path().filename().string(),
        });
    }

    std::sort(list.begin(), list.end(), [](const AircraftSummary& a, const AircraftSummary& b) {
        if (a.aircraftName != b.aircraftName) {
            return a.aircraftName < b.aircraftName;
        }
        return a.aircraftRelativePath < b.aircraftRelativePath;
    });
    return list;
}

bool ConfigManager::CopyConfigFrom(const std::string& sourceRelativePath,
                                   nlohmann::json& dest,
                                   bool includeLeds,
                                   IXPlaneSDK& sdk) const {
    if (sourceRelativePath.empty() || !dest.is_object()) {
        return false;
    }

    nlohmann::json source;
    if (sourceRelativePath == "__generic__") {
        if (m_fallbackConfig.empty()) {
            return false;
        }
        source = m_fallbackConfig;
    } else {
        const auto srcPath = FindFileForAircraft(sourceRelativePath);
        if (!srcPath) {
            return false;
        }
        const auto jsonOpt = ReadJsonFile(*srcPath, &sdk);
        if (!jsonOpt) {
            return false;
        }
        source = *jsonOpt;
    }

    if (source.contains("modes") && source["modes"].is_object()) {
        dest["modes"] = source["modes"];
    } else {
        dest["modes"] = nlohmann::json::object();
    }

    if (includeLeds) {
        if (source.contains("output") && source["output"].is_object()) {
            dest["output"] = source["output"];
        } else {
            dest["output"] = nlohmann::json::object();
        }
    }

    return true;
}

std::optional<fs::path> ConfigManager::FindFileForAircraft(const std::string& relativePath) const {
    std::error_code ec;
    if (m_configDir.empty() || !fs::exists(m_configDir, ec)) {
        return std::nullopt;
    }

    for (const auto& entry : fs::directory_iterator(m_configDir, ec)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".json") {
            continue;
        }
        const auto jsonOpt = ReadJsonFile(entry.path(), nullptr);
        if (!jsonOpt) {
            continue;
        }
        if (jsonOpt->value("fallback", false)) {
            continue;
        }
        if (jsonOpt->value("aircraft_relative_path", std::string{}) == relativePath) {
            return entry.path();
        }
    }
    return std::nullopt;
}

fs::path ConfigManager::AllocateFilenameForAircraft(const std::string& relativePath,
                                                    const std::string& uiName) const {
    const std::string base = uiName.empty()
        ? SanitizeStem(fs::path(relativePath).stem().string())
        : SanitizeStem(uiName);
    const fs::path candidate = m_configDir / (base + ".json");

    std::error_code ec;
    if (!fs::exists(candidate, ec)) {
        return candidate;
    }

    return m_configDir / (base + "_" + HexHash8(relativePath) + ".json");
}

bool ConfigManager::WriteJsonAtomic(const fs::path& targetPath,
                                    const nlohmann::json& payload,
                                    IXPlaneSDK& sdk) {
    const fs::path tempPath = targetPath.string() + ".tmp";
    {
        std::ofstream out(tempPath, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            IFR1_LOG_ERROR(sdk, "Failed to open config file for writing: {}", tempPath.string());
            return false;
        }
        out << payload.dump(2) << '\n';
        out.flush();
        if (!out.good()) {
            out.close();
            std::error_code ec;
            fs::remove(tempPath, ec);
            IFR1_LOG_ERROR(sdk, "Failed while writing config file: {}", tempPath.string());
            return false;
        }
    }

    std::error_code ec;
    // Retain the previous readable version as a one-step backup (".bak" is not
    // loaded as a config). An unreadable existing file is preserved as ".corrupt".
    if (fs::exists(targetPath, ec)) {
        const bool readable = ReadJsonFile(targetPath, nullptr).has_value();
        fs::copy_file(targetPath, targetPath.string() + (readable ? ".bak" : ".corrupt"),
                      fs::copy_options::overwrite_existing, ec);
    }

    ec.clear();
    fs::rename(tempPath, targetPath, ec);
    if (ec) {
        fs::remove(tempPath, ec);
        IFR1_LOG_ERROR(sdk, "Failed to rename temporary config file to: {}", targetPath.string());
        return false;
    }
    return true;
}

std::optional<nlohmann::json> ConfigManager::ReadJsonFile(const fs::path& filePath,
                                                          IXPlaneSDK* sdk) {
    std::ifstream in(filePath, std::ios::binary);
    if (!in.is_open()) {
        return std::nullopt;
    }
    try {
        nlohmann::json j;
        in >> j;
        if (!j.is_object()) {
            if (sdk) {
                IFR1_LOG_ERROR(*sdk, "JSON root must be an object in config file: {}", filePath.string());
            }
            return std::nullopt;
        }
        return j;
    } catch (const std::exception& e) {
        if (sdk) {
            IFR1_LOG_ERROR(*sdk, "Error loading config {}: {}", filePath.string(), e.what());
        }
        return std::nullopt;
    } catch (...) {
        if (sdk) {
            IFR1_LOG_ERROR(*sdk, "Error loading config {}", filePath.string());
        }
        return std::nullopt;
    }
}
