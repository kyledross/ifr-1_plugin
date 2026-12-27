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

#include "ui/BrowserBridge.h"
#include "core/DataRefUtils.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <fstream>
#include <sstream>
#include <unordered_set>

namespace ifr1::ui {

namespace {

nlohmann::json ParseJsonObject(std::string_view raw) {
    if (raw.empty()) {
        return nlohmann::json::object();
    }
    nlohmann::json parsed = nlohmann::json::parse(raw.begin(), raw.end(), nullptr, false);
    if (parsed.is_discarded() || !parsed.is_object()) {
        return nlohmann::json::object();
    }
    return parsed;
}

} // namespace

BrowserBridge::BrowserBridge(ConfigManager& configManager,
                             SettingsManager& settingsManager,
                             catalog::SimulatorCatalog& catalog,
                             IXPlaneSDK& sdk,
                             std::filesystem::path pluginRoot,
                             StateProvider stateProvider,
                             ConfigSavedCallback onConfigSaved)
    : m_configManager(configManager),
      m_settingsManager(settingsManager),
      m_catalog(catalog),
      m_sdk(sdk),
      m_pluginRoot(std::move(pluginRoot)),
      m_stateProvider(std::move(stateProvider)),
      m_onConfigSaved(std::move(onConfigSaved)) {}

nlohmann::json BrowserBridge::BuildGlobalSettingsJson() const {
    return nlohmann::json{
        {"osd_position", m_settingsManager.GetString("osd-position", "disabled")},
    };
}

nlohmann::json BrowserBridge::BuildSavedAircraftJson() const {
    const auto list = m_configManager.ListSavedAircraft(m_sdk);
    nlohmann::json arr = nlohmann::json::array();
    for (const auto& item : list) {
        arr.push_back({
            {"aircraftRelativePath", item.aircraftRelativePath},
            {"aircraftName", item.aircraftName},
            {"filename", item.filename},
        });
    }
    return arr;
}

nlohmann::json BrowserBridge::BuildInitialStatePayloadJson() const {
    const RuntimeState st = m_stateProvider ? m_stateProvider() : RuntimeState{};
    nlohmann::json cfg = st.activeConfig.is_object() ? st.activeConfig : nlohmann::json::object();
    if (!st.aircraftRelativePath.empty()) {
        cfg["aircraft_relative_path"] = st.aircraftRelativePath;
    }
    if (!st.aircraftName.empty()) {
        cfg["aircraft_name"] = st.aircraftName;
        cfg["name"] = st.aircraftName;
    }

    return nlohmann::json{
        {"connected", st.connected},
        {"modeKey", st.modeKey},
        {"modeIndex", st.modeIndex},
        {"shifted", st.shifted},
        {"aircraftConfig", cfg},
        {"globalSettings", BuildGlobalSettingsJson()},
        {"savedAircraft", BuildSavedAircraftJson()},
        {"hasGenericTemplate", !m_configManager.GetFallbackTemplate().empty()},
        {"catalogStats", {
            {"commands", m_catalog.CommandCount()},
            {"dataRefs", m_catalog.DataRefCount()},
        }},
    };
}

std::string BrowserBridge::HandleGetInitialState() const {
    return BuildInitialStatePayloadJson().dump();
}

std::string BrowserBridge::HandleSearchCommands(std::string_view jsonStr) const {
    const nlohmann::json req = ParseJsonObject(jsonStr);
    const std::string query = req.value("query", std::string{});
    const std::size_t limit = static_cast<std::size_t>(
        std::clamp(req.value("limit", 40), 1, 100));

    const auto matches = m_catalog.SearchCommands(query, limit);
    nlohmann::json items = nlohmann::json::array();
    for (const auto& entry : matches) {
        items.push_back({
            {"path", entry.path},
            {"description", entry.description},
        });
    }
    return nlohmann::json{{"items", std::move(items)}}.dump();
}

std::string BrowserBridge::HandleSearchDataRefs(std::string_view jsonStr) const {
    const nlohmann::json req = ParseJsonObject(jsonStr);
    const std::string query = req.value("query", std::string{});
    const std::size_t limit = static_cast<std::size_t>(
        std::clamp(req.value("limit", 40), 1, 100));
    const bool writableOnly = req.value("writableOnly", true);

    const auto matches = m_catalog.SearchDataRefs(query, limit, writableOnly);
    nlohmann::json items = nlohmann::json::array();
    for (const auto& entry : matches) {
        items.push_back({
            {"path", entry.path},
            {"type", entry.type},
            {"writable", entry.writable},
            {"description", entry.description},
        });
    }
    return nlohmann::json{{"items", std::move(items)}}.dump();
}

std::string BrowserBridge::HandleReadDataRefs(std::string_view jsonStr) const {
    const nlohmann::json req = ParseJsonObject(jsonStr);
    nlohmann::json values = nlohmann::json::object();

    if (req.contains("datarefs") && req["datarefs"].is_array()) {
        constexpr std::size_t kMaxBatchSize = 64;
        std::unordered_set<std::string> seen;
        for (const auto& item : req["datarefs"]) {
            if (!item.is_string()) {
                continue;
            }
            const std::string raw = item.get<std::string>();
            if (raw.empty() || !seen.insert(raw).second) {
                continue;
            }
            if (seen.size() > kMaxBatchSize) {
                break;
            }

            const ParsedDataRef parsed = ::ParseDataRef(raw);
            void* handle = nullptr;
            int types = 0;
            const auto cacheIt = m_readDataRefCache.find(parsed.name);
            if (cacheIt != m_readDataRefCache.end() && cacheIt->second.handle != nullptr) {
                handle = cacheIt->second.handle;
                types = cacheIt->second.types;
            } else {
                handle = m_sdk.FindDataRef(parsed.name.c_str());
                if (handle != nullptr) {
                    types = m_sdk.GetDataRefTypes(handle);
                    m_readDataRefCache[parsed.name] = CachedDataRef{handle, types};
                }
            }

            if (!handle) {
                values[raw] = {{"found", false}};
                continue;
            }

            double val = 0.0;
            bool isInteger = false;
            bool supported = true;

            if (parsed.index >= 0) {
                if ((types & static_cast<int>(DataRefType::IntArray)) != 0) {
                    val = static_cast<double>(m_sdk.GetDataiArray(handle, parsed.index));
                    isInteger = true;
                } else if ((types & static_cast<int>(DataRefType::FloatArray)) != 0) {
                    val = static_cast<double>(m_sdk.GetDatafArray(handle, parsed.index));
                } else {
                    supported = false;
                }
            } else {
                if ((types & static_cast<int>(DataRefType::Double)) != 0) {
                    val = m_sdk.GetDatad(handle);
                } else if ((types & static_cast<int>(DataRefType::Float)) != 0) {
                    val = static_cast<double>(m_sdk.GetDataf(handle));
                } else if ((types & static_cast<int>(DataRefType::Int)) != 0) {
                    val = static_cast<double>(m_sdk.GetDatai(handle));
                    isInteger = true;
                } else {
                    supported = false;
                }
            }

            if (!supported) {
                values[raw] = {{"found", true}, {"unsupported", true}};
                continue;
            }

            values[raw] = {
                {"found", true},
                {"value", val},
                {"isInteger", isInteger},
            };
        }
    }

    return nlohmann::json{{"values", std::move(values)}}.dump();
}

std::string BrowserBridge::HandleCopyFromAircraft(std::string_view jsonStr) const {
    const nlohmann::json req = ParseJsonObject(jsonStr);
    const std::string sourceRelPath = req.value("sourceRelativePath", std::string{});
    const bool includeLeds = req.value("includeLeds", false);

    if (sourceRelPath.empty()) {
        return nlohmann::json{{"ok", false}, {"error", "No source aircraft specified"}}.dump();
    }

    const RuntimeState st = m_stateProvider ? m_stateProvider() : RuntimeState{};
    nlohmann::json draft = st.activeConfig.is_object() ? st.activeConfig : nlohmann::json::object();
    if (!m_configManager.CopyConfigFrom(sourceRelPath, draft, includeLeds, m_sdk)) {
        return nlohmann::json{{"ok", false}, {"error", "Failed to load source aircraft configuration"}}.dump();
    }

    return nlohmann::json{
        {"ok", true},
        {"aircraftConfig", draft},
    }.dump();
}

std::string BrowserBridge::HandleSaveConfig(std::string_view jsonStr) {
    const nlohmann::json req = ParseJsonObject(jsonStr);
    const RuntimeState st = m_stateProvider ? m_stateProvider() : RuntimeState{};

    if (req.contains("aircraftConfig") && req["aircraftConfig"].is_object()) {
        const std::string incomingRelPath =
            req["aircraftConfig"].value("aircraft_relative_path", std::string{});
        if (!st.aircraftRelativePath.empty() && incomingRelPath != st.aircraftRelativePath) {
            return nlohmann::json{
                {"ok", false},
                {"error", "Active aircraft changed; reload configuration before saving"},
                {"aircraftConfig", st.activeConfig},
                {"globalSettings", BuildGlobalSettingsJson()},
                {"savedAircraft", BuildSavedAircraftJson()},
            }.dump();
        }
    }

    const bool hasAircraftPayload = req.contains("aircraftConfig") && req["aircraftConfig"].is_object();
    if (hasAircraftPayload) {
        if (st.aircraftRelativePath.empty()) {
            return nlohmann::json{
                {"ok", false},
                {"error", "No active aircraft detected; configuration was not saved"},
            }.dump();
        }
        // Refuse payloads that would replace a populated config with a malformed one.
        const auto& incoming = req["aircraftConfig"];
        for (const char* key : {"modes", "output"}) {
            if (incoming.contains(key) && !incoming[key].is_object()) {
                return nlohmann::json{
                    {"ok", false},
                    {"error", std::string("Invalid configuration: '") + key + "' must be an object"},
                }.dump();
            }
        }
    }

    nlohmann::json savedCfg = st.activeConfig;
    if (hasAircraftPayload) {
        nlohmann::json nextCfg = req["aircraftConfig"];
        // Canonical active aircraft identity is owned by the simulator
        nextCfg["aircraft_relative_path"] = st.aircraftRelativePath;
        if (!st.aircraftName.empty()) {
            nextCfg["aircraft_name"] = st.aircraftName;
            nextCfg["name"] = st.aircraftName;
        }
        nextCfg.erase("fallback");
        nextCfg.erase("aircraft");

        if (!m_configManager.SaveAircraftConfig(nextCfg, m_sdk)) {
            return nlohmann::json{{"ok", false}, {"error", "Failed to save aircraft configuration file"}}.dump();
        }
        savedCfg = std::move(nextCfg);
        if (m_onConfigSaved) {
            m_onConfigSaved(savedCfg);
        }
    }

    if (req.contains("globalSettings") && req["globalSettings"].is_object()) {
        const auto& gs = req["globalSettings"];
        if (gs.contains("osd_position") && gs["osd_position"].is_string()) {
            const std::string previous = m_settingsManager.GetString("osd-position", "disabled");
            m_settingsManager.SetString("osd-position", gs["osd_position"].get<std::string>());
            if (!m_settingsManager.Save(m_sdk)) {
                m_settingsManager.SetString("osd-position", previous);
                return nlohmann::json{
                    {"ok", false},
                    {"error", "Failed to save global settings file"},
                    {"aircraftConfig", savedCfg},
                }.dump();
            }
        }
    }

    return nlohmann::json{
        {"ok", true},
        {"aircraftConfig", savedCfg},
        {"globalSettings", BuildGlobalSettingsJson()},
        {"savedAircraft", BuildSavedAircraftJson()},
    }.dump();
}

std::string BrowserBridge::HandleDiscardConfig() const {
    const RuntimeState st = m_stateProvider ? m_stateProvider() : RuntimeState{};
    return nlohmann::json{
        {"ok", true},
        {"aircraftConfig", st.activeConfig},
        {"globalSettings", BuildGlobalSettingsJson()},
    }.dump();
}

std::string BrowserBridge::HandleGetLegalText() const {
    constexpr std::array<std::string_view, 2> kLegalFiles = {
        "LICENSE",
        "NOTICE",
    };

    std::ostringstream combined;
    bool anyLoaded = false;

    for (const std::string_view name : kLegalFiles) {
        const std::filesystem::path filePath = m_pluginRoot / name;
        std::ifstream in(filePath, std::ios::in | std::ios::binary);
        if (!in.is_open()) {
            continue;
        }
        std::ostringstream buf;
        buf << in.rdbuf();
        std::string content = buf.str();
        content.erase(std::remove(content.begin(), content.end(), '\r'), content.end());
        while (!content.empty() && (content.back() == '\n' || content.back() == ' ' || content.back() == '\t')) {
            content.pop_back();
        }
        if (content.empty()) {
            continue;
        }

        if (anyLoaded) {
            combined << "\n\n\n";
        }
        combined << "================================================================================\n"
                 << name << "\n"
                 << "================================================================================\n\n"
                 << content;
        anyLoaded = true;
    }

    if (!anyLoaded) {
        return nlohmann::json{
            {"ok", false},
            {"text", ""},
            {"error", "License and notice files could not be loaded."},
        }.dump();
    }

    return nlohmann::json{
        {"ok", true},
        {"text", combined.str()},
    }.dump();
}

std::string BrowserBridge::BuildStatusEventJson() const {
    const RuntimeState st = m_stateProvider ? m_stateProvider() : RuntimeState{};
    return nlohmann::json{
        {"type", "status"},
        {"connected", st.connected},
        {"modeKey", st.modeKey},
        {"modeIndex", st.modeIndex},
        {"shifted", st.shifted},
        {"aircraftName", st.aircraftName},
        {"aircraftRelativePath", st.aircraftRelativePath},
    }.dump();
}

std::string BrowserBridge::BuildInitialStateEventJson() const {
    nlohmann::json payload = BuildInitialStatePayloadJson();
    payload["type"] = "initialState";
    return payload.dump();
}

std::string BrowserBridge::BuildAircraftChangedEventJson() const {
    m_readDataRefCache.clear();
    const RuntimeState st = m_stateProvider ? m_stateProvider() : RuntimeState{};
    nlohmann::json cfg = st.activeConfig.is_object() ? st.activeConfig : nlohmann::json::object();
    if (!st.aircraftRelativePath.empty()) {
        cfg["aircraft_relative_path"] = st.aircraftRelativePath;
    }
    if (!st.aircraftName.empty()) {
        cfg["aircraft_name"] = st.aircraftName;
        cfg["name"] = st.aircraftName;
    }
    return nlohmann::json{
        {"type", "aircraftChanged"},
        {"aircraftConfig", cfg},
        {"savedAircraft", BuildSavedAircraftJson()},
    }.dump();
}

std::string BrowserBridge::BuildWindowVisibilityEventJson(bool visible) const {
    if (!visible) {
        return nlohmann::json{
            {"type", "windowVisibility"},
            {"visible", false},
        }.dump();
    }
    const RuntimeState st = m_stateProvider ? m_stateProvider() : RuntimeState{};
    return nlohmann::json{
        {"type", "windowVisibility"},
        {"visible", true},
        {"aircraftConfig", st.activeConfig},
        {"globalSettings", BuildGlobalSettingsJson()},
        {"savedAircraft", BuildSavedAircraftJson()},
    }.dump();
}

std::string BrowserBridge::BuildHardwareEventJson(const UiHardwareEvent& event) {
    return nlohmann::json{
        {"type", "hardwareEvent"},
        {"modeKey", event.modeKey},
        {"modeIndex", static_cast<int>(event.mode)},
        {"shifted", event.shifted},
        {"control", event.control},
        {"event", event.event},
    }.dump();
}

std::string BrowserBridge::PathToFileUrl(std::string_view path) {
    constexpr char kHex[] = "0123456789ABCDEF";
    std::string url = "file://";
    url.reserve(url.size() + path.size() + 16);
    for (unsigned char ch : path) {
        const bool unreserved =
            (ch >= 'A' && ch <= 'Z') ||
            (ch >= 'a' && ch <= 'z') ||
            (ch >= '0' && ch <= '9') ||
            ch == '-' || ch == '.' || ch == '_' || ch == '~' || ch == '/';
        if (unreserved) {
            url.push_back(static_cast<char>(ch));
        } else {
            url.push_back('%');
            url.push_back(kHex[(ch >> 4) & 0x0Fu]);
            url.push_back(kHex[ch & 0x0Fu]);
        }
    }
    return url;
}

bool BrowserBridge::IsAllowedExternalUrl(std::string_view url) {
    if (!url.starts_with("https://") || url.size() <= 8 || url.size() > 2048) {
        return false;
    }
    for (unsigned char ch : url) {
        if (ch <= 0x20 || ch >= 0x7F) {
            return false;
        }
    }
    return true;
}

} // namespace ifr1::ui
