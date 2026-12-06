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

#include "catalog/SimulatorCatalog.h"
#include "core/ConfigManager.h"
#include "core/DeviceHandler.h"
#include "core/SettingsManager.h"
#include "core/XPlaneSDK.h"

#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace ifr1::ui {

struct RuntimeState {
    nlohmann::json activeConfig;
    std::string aircraftRelativePath;
    std::string aircraftName;
    bool connected = false;
    std::string modeKey = "com1";
    int modeIndex = 0;
    bool shifted = false;
};

/**
 * @brief Pure JSON RPC bridge connecting the CEF browser frontend to
 *        ConfigManager, SettingsManager, SimulatorCatalog, and IXPlaneSDK.
 */
class BrowserBridge {
public:
    using StateProvider = std::function<RuntimeState()>;
    using ConfigSavedCallback = std::function<void(const nlohmann::json&)>;

    BrowserBridge(ConfigManager& configManager,
                  SettingsManager& settingsManager,
                  catalog::SimulatorCatalog& catalog,
                  IXPlaneSDK& sdk,
                  std::filesystem::path pluginRoot,
                  StateProvider stateProvider,
                  ConfigSavedCallback onConfigSaved = nullptr);

    std::string HandleGetInitialState() const;
    std::string HandleSearchCommands(std::string_view jsonStr) const;
    std::string HandleSearchDataRefs(std::string_view jsonStr) const;
    std::string HandleReadDataRefs(std::string_view jsonStr) const;
    std::string HandleCopyFromAircraft(std::string_view jsonStr) const;
    std::string HandleSaveConfig(std::string_view jsonStr);
    std::string HandleDiscardConfig() const;
    std::string HandleGetLegalText() const;

    std::string BuildStatusEventJson() const;
    std::string BuildInitialStateEventJson() const;
    std::string BuildAircraftChangedEventJson() const;
    std::string BuildWindowVisibilityEventJson(bool visible) const;
    static std::string BuildHardwareEventJson(const UiHardwareEvent& event);

    static std::string PathToFileUrl(std::string_view path);
    static bool IsAllowedExternalUrl(std::string_view url);

private:
    struct CachedDataRef {
        void* handle = nullptr;
        int types = 0;
    };

    nlohmann::json BuildInitialStatePayloadJson() const;
    nlohmann::json BuildSavedAircraftJson() const;
    nlohmann::json BuildGlobalSettingsJson() const;

    ConfigManager& m_configManager;
    SettingsManager& m_settingsManager;
    catalog::SimulatorCatalog& m_catalog;
    IXPlaneSDK& m_sdk;
    std::filesystem::path m_pluginRoot;
    StateProvider m_stateProvider;
    ConfigSavedCallback m_onConfigSaved;
    mutable std::unordered_map<std::string, CachedDataRef> m_readDataRefCache;
};

} // namespace ifr1::ui
