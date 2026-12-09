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

#include "SettingsManager.h"
#include "Logger.h"
#include <algorithm>
#include <fstream>
#include <stdexcept>
#include <nlohmann/json.hpp>

using json = nlohmann::json;

SettingsManager::SettingsManager(std::filesystem::path settingsPath) : m_path(std::move(settingsPath)) {
    SetDefaultSettings();
}

void SettingsManager::Load(IXPlaneSDK& sdk) {
    if (!std::filesystem::exists(m_path)) {
        IFR1_LOG_INFO(sdk, "Settings file not found, using defaults: {}", m_path.string());
        Save(sdk);
        return;
    }

    json j;
    try {
        std::ifstream file(m_path, std::ios::binary);
        if (!file.is_open()) {
            IFR1_LOG_ERROR(sdk, "Could not open settings file for reading: {}", m_path.string());
            return;
        }
        file >> j;
        if (!j.is_object()) {
            throw std::runtime_error("JSON root is not an object");
        }
    } catch (const std::exception& e) {
        IFR1_LOG_ERROR(sdk, "Error loading settings from {}: {}", m_path.string(), e.what());
        // Keep a copy of the unreadable file so a later save cannot destroy it.
        std::error_code ec;
        const std::filesystem::path corruptPath = m_path.string() + ".corrupt";
        std::filesystem::copy_file(m_path, corruptPath,
                                   std::filesystem::copy_options::overwrite_existing, ec);
        if (!ec) {
            IFR1_LOG_ERROR(sdk, "Unreadable settings file preserved as: {}", corruptPath.string());
        }
        return;
    }

    if (j.contains("options") && j["options"].is_array()) {
        for (const auto& item : j["options"]) {
            if (!item.is_object()) continue;
            const std::string name = item.contains("option-name") && item["option-name"].is_string()
                ? item["option-name"].get<std::string>() : std::string{};
            if (name.empty()) continue;

            const std::string description =
                item.contains("option-description") && item["option-description"].is_string()
                    ? item["option-description"].get<std::string>() : std::string{};
            std::string value;
            bool hasValue = false;
            if (item.contains("value")) {
                if (item["value"].is_string()) {
                    value = item["value"].get<std::string>();
                    hasValue = true;
                } else if (item["value"].is_boolean()) {
                    value = item["value"].get<bool>() ? "true" : "false";
                    hasValue = true;
                }
            }

            auto vecIt = std::find_if(m_settings.begin(), m_settings.end(), [&](const Setting& s) {
                return s.name == name;
            });
            if (vecIt != m_settings.end()) {
                if (!description.empty()) vecIt->description = description;
                if (hasValue) vecIt->value = value;
            } else {
                // Unknown options are retained so they survive the next save.
                m_settings.push_back({name, description, hasValue ? value : "false"});
            }
        }
        RebuildIndex();
    }
    IFR1_LOG_INFO(sdk, "Settings loaded from: {}", m_path.string());
}

bool SettingsManager::Save(IXPlaneSDK& sdk) {
    try {
        json j;
        j["options"] = json::array();
        for (const auto& s : m_settings) {
            j["options"].push_back({
                {"option-name", s.name},
                {"option-description", s.description},
                {"value", s.value}
            });
        }

        std::error_code ec;
        if (m_path.has_parent_path()) {
            std::filesystem::create_directories(m_path.parent_path(), ec);
        }

        const std::filesystem::path tempPath = m_path.string() + ".tmp";
        {
            std::ofstream file(tempPath, std::ios::binary | std::ios::trunc);
            if (!file.is_open()) {
                IFR1_LOG_ERROR(sdk, "Could not open settings file for writing: {}", tempPath.string());
                return false;
            }
            file << j.dump(4) << '\n';
            file.flush();
            if (!file.good()) {
                file.close();
                std::filesystem::remove(tempPath, ec);
                IFR1_LOG_ERROR(sdk, "Failed while writing settings file: {}", tempPath.string());
                return false;
            }
        }

        // Retain the last readable settings file as a one-step backup.
        if (std::filesystem::exists(m_path, ec)) {
            std::ifstream existing(m_path, std::ios::binary);
            json prev = json::parse(existing, nullptr, false);
            if (prev.is_object()) {
                std::filesystem::copy_file(m_path, m_path.string() + ".bak",
                                           std::filesystem::copy_options::overwrite_existing, ec);
            }
        }

        std::filesystem::rename(tempPath, m_path, ec);
        if (ec) {
            std::filesystem::remove(tempPath, ec);
            IFR1_LOG_ERROR(sdk, "Failed to rename temporary settings file to: {}", m_path.string());
            return false;
        }
        IFR1_LOG_INFO(sdk, "Settings saved to: {}", m_path.string());
        return true;
    } catch (const std::exception& e) {
        IFR1_LOG_ERROR(sdk, "Error saving settings to {}: {}", m_path.string(), e.what());
        return false;
    }
}

bool SettingsManager::GetBool(const std::string& name, bool defaultValue) const {
    auto it = m_index.find(name);
    if (it != m_index.end()) {
        return *it->second == "true";
    }
    return defaultValue;
}

void SettingsManager::SetBool(const std::string& name, bool value) {
    auto it = m_index.find(name);
    if (it != m_index.end()) {
        *it->second = value ? "true" : "false";
    } else {
        m_settings.push_back({name, "", value ? "true" : "false"});
        RebuildIndex(); // push_back may reallocate; rebuild all pointers
    }
}

std::string SettingsManager::GetString(const std::string& name, const std::string& defaultValue) const {
    auto it = m_index.find(name);
    if (it != m_index.end()) {
        return *it->second;
    }
    return defaultValue;
}

void SettingsManager::SetString(const std::string& name, const std::string& value) {
    auto it = m_index.find(name);
    if (it != m_index.end()) {
        *it->second = value;
    } else {
        m_settings.push_back({name, "", value});
        RebuildIndex(); // push_back may reallocate; rebuild all pointers
    }
}

void SettingsManager::SetDefaultSettings() {
    m_settings.clear();
    m_settings.push_back({
        "osd-position",
        "On-screen mode indication",
        "disabled"
    });
    RebuildIndex();
}

void SettingsManager::RebuildIndex() {
    m_index.clear();
    for (auto& s : m_settings) {
        m_index[s.name] = &s.value;
    }
}
