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

#include <cstring>
#include <filesystem>
#include <memory>
#include <string>

#include "XPLMMenus.h"
#include "XPLMPlugin.h"
#include "XPLMProcessing.h"
#include "XPLMUtilities.h"

#include "ConfigManager.h"
#include "DbusModeBroadcaster.h"
#include "DeviceHandler.h"
#include "EventProcessor.h"
#include "HIDManager.h"
#include "OutputProcessor.h"
#include "XPlaneSDK.h"
#include "catalog/SimulatorCatalog.h"
#include "catalog/WebApiCommandFetcher.h"
#include "core/Logger.h"
#include "core/SettingsManager.h"
#include "ui/BrowserBridge.h"
#include "ui/BrowserWindow.h"

namespace fs = std::filesystem;

// Global state
static std::unique_ptr<IXPlaneSDK> gSDK;
static std::unique_ptr<ConfigManager> gConfigManager;
static std::unique_ptr<EventProcessor> gEventProcessor;
static std::unique_ptr<OutputProcessor> gOutputProcessor;
static std::unique_ptr<HIDManager> gHIDManager;
static std::unique_ptr<SettingsManager> gSettingsManager;
static std::unique_ptr<DbusModeBroadcaster> gDbusBroadcaster;
static std::unique_ptr<DeviceHandler> gDeviceHandler;
static std::unique_ptr<ifr1::catalog::SimulatorCatalog> gCatalog;
static std::unique_ptr<ifr1::catalog::WebApiCommandFetcher> gCommandFetcher;
static std::unique_ptr<ifr1::ui::BrowserBridge> gBridge;
static std::unique_ptr<ifr1::ui::BrowserWindow> gBrowserWindow;

static fs::path gPluginRoot;
static nlohmann::json gCurrentConfig;
static std::string gCurrentAircraftPath;
static std::string gCurrentAircraftName;
static void* gAcfPathRef = nullptr;
static void* gAcfNameRef = nullptr;

static XPLMFlightLoopID gFlightLoop = nullptr;
static XPLMCommandRef gToggleConfigCmd = nullptr;

// UI state tracking
static bool gPrevUiVisible = false;
static bool gPrevConnected = false;
static IFR1::Mode gPrevMode = IFR1::Mode::COM1;
static bool gPrevShifted = false;
static bool gLoggedMissingAcfPath = false;

static void WireDeviceHandlerCallbacks() {
    if (!gDeviceHandler) {
        return;
    }
    gDeviceHandler->SetUiEventCallback([](const UiHardwareEvent& ev) {
        if (gBrowserWindow) {
            gBrowserWindow->NotifyHardwareEvent(ev);
        }
    });
    gDeviceHandler->SetModeMessageCallback([](const std::string& message) {
        if (gDbusBroadcaster) {
            gDbusBroadcaster->Publish(message);
        }
    });
}

static fs::path ResolvePluginRoot() {
    char pluginPath[1024] = {};
    XPLMGetPluginInfo(XPLMGetMyID(), nullptr, pluginPath, nullptr, nullptr);
    const fs::path binDir = fs::path(pluginPath).parent_path();
    if (fs::exists(binDir / "ui") || fs::exists(binDir / "configs")) {
        return binDir;
    }
    return binDir.parent_path();
}

static void ApplyActiveConfig(nlohmann::json nextConfig) {
    gCurrentConfig = std::move(nextConfig);

    if (!gCurrentConfig.empty() && !gCurrentConfig.contains("output")) {
        IFR1_LOG_ERROR(*gSDK, "Loaded config '{}' is missing 'output' section!",
                       gCurrentConfig.value("name", "unknown"));
    }

    if (gDeviceHandler) {
        gDeviceHandler->ParseModeDescriptions(gCurrentConfig);
    }
    if (gOutputProcessor) {
        gOutputProcessor->ParseOutputConfig(gCurrentConfig);
    }
    if (gEventProcessor) {
        gEventProcessor->PrepareConfig(gCurrentConfig);
    }

    if (gCurrentConfig.value("debug", false)) {
        gSDK->SetLogLevel(LogLevel::Verbose);
    } else {
        gSDK->SetLogLevel(LogLevel::Info);
    }
}

static void LoadSimulatorCatalog() {
    if (!gCatalog || !gSDK) {
        return;
    }
    const fs::path xpRoot(gSDK->GetSystemPath());
    const fs::path pluginsDir = xpRoot / "Resources" / "plugins";
    gCatalog->LoadCommandsFile(pluginsDir / "Commands.txt");
    gCatalog->LoadDataRefsFile(pluginsDir / "DataRefs.txt");
    gCatalog->MergeLiveDataRefs(gSDK->EnumerateLiveDataRefs());
    IFR1_LOG_INFO(*gSDK, "Catalog indexed {} commands and {} datarefs",
                  gCatalog->CommandCount(), gCatalog->DataRefCount());
}

static int ToggleConfigCommandHandler(XPLMCommandRef /*inCommand*/,
                                      XPLMCommandPhase inPhase,
                                      void* /*inRefcon*/) {
    if (inPhase == xplm_CommandBegin && gBrowserWindow) {
        gBrowserWindow->Toggle();
    }
    return 0;
}

static float FlightLoopCallback(float /*inElapsedSinceLastCall*/, float /*inElapsedTimeSinceLastFlightLoop*/, int inCounter, void* /*inRefcon*/) {
    if (!gSDK || !gDeviceHandler) return -1.0f;

    try {
        float now = gSDK->GetElapsedTime();
        gDeviceHandler->FlushWorkerDiagnostics();

        if (gCommandFetcher && gCatalog) {
            if (const auto liveCommands = gCommandFetcher->TakePendingCommands()) {
                const std::size_t added = gCatalog->MergeLiveCommands(*liveCommands);
                if (added > 0) {
                    IFR1_LOG_INFO(*gSDK, "Merged {} live commands from X-Plane Web API (total {})",
                                  added, gCatalog->CommandCount());
                }
            }
        }

        const bool uiVisible = gBrowserWindow && gBrowserWindow->IsVisible();
        if (!gPrevUiVisible && uiVisible) {
            if (gCommandFetcher) {
                gCommandFetcher->RequestRefresh();
            }
            if (gCatalog && gSDK) {
                gCatalog->MergeLiveDataRefs(gSDK->EnumerateLiveDataRefs());
            }
        }
        if (gPrevUiVisible && !uiVisible && gBrowserWindow) {
            gBrowserWindow->NotifyWindowHidden();
        }
        gPrevUiVisible = uiVisible;
        gDeviceHandler->SetUiSuppressed(uiVisible);

        // Aircraft detection every 20 frames (or if first time)
        static int lastDetectionCounter = -1;
        if (lastDetectionCounter == -1 || inCounter >= lastDetectionCounter + 20 || inCounter < lastDetectionCounter) {
            lastDetectionCounter = inCounter;

            if (!gAcfPathRef) {
                gAcfPathRef = gSDK->FindDataRef("sim/aircraft/view/acf_relative_path");
            }
            if (!gAcfNameRef) {
                gAcfNameRef = gSDK->FindDataRef("sim/aircraft/view/acf_ui_name");
            }

            if (gAcfPathRef) {
                char path[512] = {};
                int bytes = gSDK->GetDatab(gAcfPathRef, path, 0, sizeof(path) - 1);
                if (bytes > 0) {
                    path[bytes] = '\0';
                    std::string currentPath(path);

                    std::string currentUiName;
                    if (gAcfNameRef) {
                        char nameBuf[256] = {};
                        int nameBytes = gSDK->GetDatab(gAcfNameRef, nameBuf, 0, sizeof(nameBuf) - 1);
                        if (nameBytes > 0) {
                            nameBuf[nameBytes] = '\0';
                            currentUiName = nameBuf;
                        }
                    }
                    if (currentUiName.empty()) {
                        currentUiName = fs::path(currentPath).stem().string();
                    }

                    if (currentPath != gCurrentAircraftPath) {
                        IFR1_LOG_INFO(*gSDK, "Aircraft changed to {} ({})", currentPath, currentUiName);
                        gCurrentAircraftPath = currentPath;
                        gCurrentAircraftName = currentUiName;
                        gDeviceHandler->ClearLEDs();

                        nlohmann::json loadedCfg =
                            gConfigManager->LoadOrCreateForAircraft(currentPath, currentUiName, *gSDK);
                        ApplyActiveConfig(std::move(loadedCfg));
                        if (gCatalog) {
                            gCatalog->MergeLiveDataRefs(gSDK->EnumerateLiveDataRefs());
                        }

                        if (gCurrentConfig.empty()) {
                            IFR1_LOG_INFO(*gSDK, "No configuration found for this aircraft.");
                        } else {
                            IFR1_LOG_INFO(*gSDK, "Configuration loaded: {}",
                                          gCurrentConfig.value("name", "Unknown"));
                        }

                        if (gBrowserWindow) {
                            gBrowserWindow->NotifyAircraftChanged();
                        }
                    }
                } else {
                    if (!gCurrentAircraftPath.empty()) {
                        IFR1_LOG_INFO(*gSDK, "No aircraft detected.");
                        gCurrentAircraftPath.clear();
                        gCurrentAircraftName.clear();
                        ApplyActiveConfig(nlohmann::json());
                        gDeviceHandler->ClearLEDs();
                        if (gBrowserWindow) {
                            gBrowserWindow->NotifyAircraftChanged();
                        }
                    }
                }
            } else if (!gLoggedMissingAcfPath) {
                IFR1_LOG_ERROR(*gSDK, "Could not find 'sim/aircraft/view/acf_relative_path' dataref.");
                gLoggedMissingAcfPath = true;
            }
        }

        if (!gCurrentAircraftPath.empty()) {
            // Update hardware input
            gDeviceHandler->Update(gCurrentConfig, now);

            // Update LEDs
            gDeviceHandler->UpdateLEDs(now);
        }

        const bool connected = gDeviceHandler->IsConnected();
        const IFR1::Mode mode = gDeviceHandler->CurrentMode();
        const bool shifted = gDeviceHandler->IsShifted();
        if (connected != gPrevConnected || mode != gPrevMode || shifted != gPrevShifted) {
            gPrevConnected = connected;
            gPrevMode = mode;
            gPrevShifted = shifted;
            if (gBrowserWindow) {
                gBrowserWindow->NotifyStatusChanged();
            }
        }
    } catch (const std::exception& e) {
        IFR1_LOG_ERROR(*gSDK, "Unhandled exception in flight loop: {}", e.what());
    } catch (...) {
        IFR1_LOG_ERROR(*gSDK, "Unknown exception in flight loop");
    }

    return -1.0f; // Run every frame
}

PLUGIN_API int XPluginStart(char* outName, char* outSig, char* outDesc) {
    std::strcpy(outName, "IFR-1 Plugin");
    std::strcpy(outSig, "com.kyleross.ifr1flex");
    std::strcpy(outDesc, "Flexible IFR-1 interface.");

    gSDK = CreateXPlaneSDK();
    gPluginRoot = ResolvePluginRoot();

    gSettingsManager = std::make_unique<SettingsManager>(gPluginRoot / "settings.json");
    gSettingsManager->Load(*gSDK);

    gConfigManager = std::make_unique<ConfigManager>();
    gEventProcessor = std::make_unique<EventProcessor>(*gSDK);
    gOutputProcessor = std::make_unique<OutputProcessor>(*gSDK);
    gDbusBroadcaster = std::make_unique<DbusModeBroadcaster>();

    const fs::path configDir = gPluginRoot / "configs";
    const size_t loaded = gConfigManager->LoadConfigs(configDir.string(), *gSDK);
    if (loaded == 0) {
        IFR1_LOG_INFO(*gSDK, "No configuration files found in {}", configDir.string());
    } else {
        IFR1_LOG_INFO(*gSDK, "Loaded {} configurations from {}", loaded, configDir.string());
    }

    gCatalog = std::make_unique<ifr1::catalog::SimulatorCatalog>();
    LoadSimulatorCatalog();

    gCommandFetcher = std::make_unique<ifr1::catalog::WebApiCommandFetcher>();
    gCommandFetcher->Start();
    gCommandFetcher->RequestRefresh();

    gBridge = std::make_unique<ifr1::ui::BrowserBridge>(
        *gConfigManager,
        *gSettingsManager,
        *gCatalog,
        *gSDK,
        gPluginRoot,
        []() {
            ifr1::ui::RuntimeState st;
            st.activeConfig = gCurrentConfig;
            st.aircraftRelativePath = gCurrentAircraftPath;
            st.aircraftName = gCurrentAircraftName;
            if (gDeviceHandler) {
                st.connected = gDeviceHandler->IsConnected();
                st.modeKey = gDeviceHandler->CurrentModeString();
                st.modeIndex = static_cast<int>(gDeviceHandler->CurrentMode());
                st.shifted = gDeviceHandler->IsShifted();
            }
            return st;
        },
        [](const nlohmann::json& savedCfg) {
            ApplyActiveConfig(savedCfg);
        });

    const fs::path uiHtmlPath = gPluginRoot / "ui" / "index.html";
    gBrowserWindow = std::make_unique<ifr1::ui::BrowserWindow>(uiHtmlPath.string(), *gBridge);

    WireDeviceHandlerCallbacks();

    gToggleConfigCmd = XPLMCreateCommand(
        "com/kyleross/ifr1flex/toggle_config",
        "Toggle IFR-1 Config Window");
    if (gToggleConfigCmd) {
        XPLMRegisterCommandHandler(gToggleConfigCmd, ToggleConfigCommandHandler, 1, nullptr);
    }

    if (XPLMMenuID pluginsMenu = XPLMFindPluginsMenu(); pluginsMenu && gToggleConfigCmd) {
        XPLMAppendMenuItemWithCommand(pluginsMenu, "IFR-1 Config", gToggleConfigCmd);
    }

    return 1;
}

PLUGIN_API void XPluginStop(void) {
    if (gCommandFetcher) {
        gCommandFetcher->Stop();
    }
    gDeviceHandler.reset();
    if (gDbusBroadcaster) {
        gDbusBroadcaster->Stop();
        gDbusBroadcaster.reset();
    }
    gHIDManager.reset();
    if (gFlightLoop) {
        XPLMDestroyFlightLoop(gFlightLoop);
        gFlightLoop = nullptr;
    }

    if (gToggleConfigCmd) {
        XPLMUnregisterCommandHandler(gToggleConfigCmd, ToggleConfigCommandHandler, 1, nullptr);
        gToggleConfigCmd = nullptr;
    }

    if (gBrowserWindow) {
        gBrowserWindow->Destroy();
        gBrowserWindow.reset();
    }
    gBridge.reset();
    gCommandFetcher.reset();
    gCatalog.reset();

    gOutputProcessor.reset();
    gEventProcessor.reset();
    gConfigManager.reset();
    gSettingsManager.reset();
    gSDK.reset();
}

PLUGIN_API void XPluginDisable(void) {
    if (gDeviceHandler) {
        gDeviceHandler->ClearLEDs();
        gDeviceHandler.reset();
    }
    if (gDbusBroadcaster) {
        gDbusBroadcaster->Stop();
    }
    if (gHIDManager) {
        gHIDManager.reset();
    }

    if (gFlightLoop) {
        XPLMDestroyFlightLoop(gFlightLoop);
        gFlightLoop = nullptr;
    }

    if (gBrowserWindow) {
        gBrowserWindow->Hide();
    }
}

PLUGIN_API int XPluginEnable(void) {
    if (!gHIDManager) {
        gHIDManager = std::make_unique<HIDManager>();
    }
    if (!gDbusBroadcaster) {
        gDbusBroadcaster = std::make_unique<DbusModeBroadcaster>();
    }
    gDbusBroadcaster->Start();
    if (!gDeviceHandler) {
        gDeviceHandler = std::make_unique<DeviceHandler>(
            *gHIDManager, *gEventProcessor, *gOutputProcessor, *gSettingsManager, *gSDK);
    }
    WireDeviceHandlerCallbacks();

    gCurrentAircraftPath.clear();
    gCurrentAircraftName.clear();
    gAcfPathRef = nullptr;
    gAcfNameRef = nullptr;
    gPrevUiVisible = false;
    gLoggedMissingAcfPath = false;

    if (gDeviceHandler) {
        gDeviceHandler->ClearLEDs();
    }

    XPLMCreateFlightLoop_t params{};
    params.structSize = sizeof(XPLMCreateFlightLoop_t);
    params.phase = xplm_FlightLoop_Phase_BeforeFlightModel;
    params.callbackFunc = FlightLoopCallback;
    params.refcon = nullptr;

    gFlightLoop = XPLMCreateFlightLoop(&params);
    XPLMScheduleFlightLoop(gFlightLoop, -1.0f, 1);

    return 1;
}

PLUGIN_API void XPluginReceiveMessage(XPLMPluginID /*inFromWho*/, int /*inMessage*/, void* /*inParam*/) {
}
