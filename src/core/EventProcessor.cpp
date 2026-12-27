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

#include "EventProcessor.h"
#include "DataRefUtils.h"
#include "Logger.h"
#include <algorithm>
#include <climits>
#include <cmath>
#include <nlohmann/json.hpp>

namespace {

bool ReadNumericValue(IXPlaneSDK& sdk, void* drRef, int types, int index, double& outVal, bool& outIsInt) {
    if (index != -1) {
        if ((types & static_cast<int>(DataRefType::IntArray)) != 0) {
            outVal = static_cast<double>(sdk.GetDataiArray(drRef, index));
            outIsInt = true;
            return true;
        }
        if ((types & static_cast<int>(DataRefType::FloatArray)) != 0) {
            outVal = static_cast<double>(sdk.GetDatafArray(drRef, index));
            outIsInt = false;
            return true;
        }
        return false;
    }

    if ((types & static_cast<int>(DataRefType::Int)) != 0) {
        outVal = static_cast<double>(sdk.GetDatai(drRef));
        outIsInt = true;
        return true;
    }
    if ((types & static_cast<int>(DataRefType::Double)) != 0) {
        outVal = sdk.GetDatad(drRef);
        outIsInt = false;
        return true;
    }
    if ((types & static_cast<int>(DataRefType::Float)) != 0) {
        outVal = static_cast<double>(sdk.GetDataf(drRef));
        outIsInt = false;
        return true;
    }
    return false;
}

bool WriteNumericValue(IXPlaneSDK& sdk, void* drRef, int types, int index, double value) {
    if (index != -1) {
        if ((types & static_cast<int>(DataRefType::IntArray)) != 0) {
            sdk.SetDataiArray(drRef, static_cast<int>(std::round(value)), index);
            return true;
        }
        if ((types & static_cast<int>(DataRefType::FloatArray)) != 0) {
            sdk.SetDatafArray(drRef, static_cast<float>(value), index);
            return true;
        }
        return false;
    }

    if ((types & static_cast<int>(DataRefType::Int)) != 0) {
        sdk.SetDatai(drRef, static_cast<int>(std::round(value)));
        return true;
    }
    if ((types & static_cast<int>(DataRefType::Double)) != 0) {
        sdk.SetDatad(drRef, value);
        return true;
    }
    if ((types & static_cast<int>(DataRefType::Float)) != 0) {
        sdk.SetDataf(drRef, static_cast<float>(value));
        return true;
    }
    return false;
}

double WrapValue(double next, double minVal, double maxVal, bool isInt, double adj) {
    if (minVal > maxVal) {
        std::swap(minVal, maxVal);
    }
    if (minVal == maxVal) {
        return minVal;
    }

    const bool isIntegralBounds =
        std::floor(minVal) == minVal && std::floor(maxVal) == maxVal && std::floor(adj) == adj;
    const double span = maxVal - minVal;
    const double range = (isInt || (isIntegralBounds && span >= 1.0)) ? (span + 1.0) : span;
    if (range <= 0.0) {
        return minVal;
    }

    double wrapped = std::fmod(next - minVal, range);
    if (wrapped < 0.0) {
        wrapped += range;
    }
    double result = minVal + wrapped;
    if (result > maxVal) {
        result = minVal;
    }
    return result;
}

} // namespace

void EventProcessor::ProcessEvent(const nlohmann::json& config,
                                  const std::string& mode,
                                  const std::string& control,
                                  const std::string& action)
{
    if (config.empty()) return;

    // Fast path: use pre-computed action map when PrepareConfig has been called
    const nlohmann::json* eventConfig = nullptr;
    if (m_prepared) {
        std::string key = mode;
        key += '\x1F';
        key += control;
        key += '\x1F';
        key += action;
        auto it = m_actionMap.find(key);
        if (it != m_actionMap.end()) {
            eventConfig = &it->second;
        }
    } else {
        // Fallback: traverse the JSON hierarchy (used when PrepareConfig has not been called)
        if (config.contains("modes") &&
            config["modes"].contains(mode) &&
            config["modes"][mode].contains(control) &&
            config["modes"][mode][control].contains(action)) {
            eventConfig = &config["modes"][mode][control][action];
        }
    }

    if (!eventConfig) return;

    IFR1_LOG_VERBOSE(m_sdk, "Event - mode: {}, control: {}, action: {}", mode, control, action);

    auto processActions = [&](const nlohmann::json& actions) {
        for (const auto& actionConfig : actions) {
            if (m_evaluator.EvaluateConditions(actionConfig, m_sdk.GetLogLevel() >= LogLevel::Verbose)) {
                ExecuteAction(actionConfig);
                if (!ShouldEvaluateNext(actionConfig)) {
                    break;
                }
            }
        }
    };

    if (eventConfig->is_object() && eventConfig->contains("actions") && (*eventConfig)["actions"].is_array()) {
        processActions((*eventConfig)["actions"]);
    } else {
        IFR1_LOG_ERROR(m_sdk, "Event {}/{} in mode {} missing required 'actions' array", control, action, mode);
    }
}

void EventProcessor::PrepareConfig(const nlohmann::json& config)
{
    m_actionMap.clear();
    m_commandCache.clear();
    m_dataRefCache.clear();
    m_prepared = !config.empty();
    if (config.empty() || !config.contains("modes") || !config["modes"].is_object()) return;

    for (auto& [modeName, modeJson] : config["modes"].items()) {
        if (!modeJson.is_object()) continue;
        for (auto& [controlName, controlJson] : modeJson.items()) {
            if (!controlJson.is_object()) continue;
            for (auto& [actionName, actionJson] : controlJson.items()) {
                if (!actionJson.is_object()) continue;
                std::string key = modeName;
                key += '\x1F';
                key += controlName;
                key += '\x1F';
                key += actionName;
                m_actionMap.emplace(std::move(key), actionJson);
            }
        }
    }
}

void* EventProcessor::ResolveCommand(const std::string& name)
{
    if (auto it = m_commandCache.find(name); it != m_commandCache.end()) {
        return it->second;
    }
    void* cmdRef = m_sdk.FindCommand(name.c_str());
    if (cmdRef) {
        m_commandCache.emplace(name, cmdRef);
    }
    return cmdRef;
}

bool EventProcessor::ResolveDataRef(const std::string& name, void*& outRef, int& outTypes)
{
    if (auto it = m_dataRefCache.find(name); it != m_dataRefCache.end()) {
        outRef = it->second.first;
        outTypes = it->second.second;
        return true;
    }
    void* drRef = m_sdk.FindDataRef(name.c_str());
    if (!drRef) {
        outRef = nullptr;
        outTypes = 0;
        return false;
    }
    const int types = m_sdk.GetDataRefTypes(drRef);
    m_dataRefCache.emplace(name, std::make_pair(drRef, types));
    outRef = drRef;
    outTypes = types;
    return true;
}

void EventProcessor::ExecuteAction(const nlohmann::json& actionConfig)
{
    std::string type = actionConfig.value("type", "");
    std::string value = actionConfig.value("value", "");

    if (type == "command") {
        if (void* cmdRef = ResolveCommand(value)) {
            int rawTimes = actionConfig.value("send-count", 1);
            int times = (rawTimes == INT_MIN) ? 10 : std::abs(rawTimes);

            if (times > 0) {
                IFR1_LOG_VERBOSE(m_sdk, "Queueing command: {} ({} times)", value, times);
                for (int i = 0; i < times; ++i) {
                    if (m_commandQueue.size() < 10) {
                        m_commandQueue.push(cmdRef);
                    } else {
                        IFR1_LOG_VERBOSE(m_sdk, "Command queue full, discarding command");
                    }
                }
            } else {
                IFR1_LOG_VERBOSE(m_sdk, "Skipping command: {} (send-count is 0)", value);
            }
        } else {
            IFR1_LOG_ERROR(m_sdk, "Command not found: {}", value);
        }
    } else if (type == "dataref-set") {
        auto info = ::ParseDataRef(value);
        void* drRef = nullptr;
        int types = 0;
        if (ResolveDataRef(info.name, drRef, types)) {
            if (!actionConfig.contains("adjustment")) {
                IFR1_LOG_ERROR(m_sdk, "dataref-set action for '{}' is missing required 'adjustment' key", value);
            } else {
                double adj = actionConfig["adjustment"].get<double>();
                IFR1_LOG_VERBOSE(m_sdk, "Setting dataref: {} to {}", value, adj);
                if (!WriteNumericValue(m_sdk, drRef, types, info.index, adj)) {
                    IFR1_LOG_ERROR(m_sdk, "Unsupported DataRef type for dataref-set: {}", value);
                }
            }
        } else {
            IFR1_LOG_ERROR(m_sdk, "DataRef not found: {}", value);
        }
    } else if (type == "dataref-toggle") {
        auto info = ::ParseDataRef(value);
        void* drRef = nullptr;
        int types = 0;
        if (ResolveDataRef(info.name, drRef, types)) {
            double current = 0.0;
            bool isInt = false;
            if (!ReadNumericValue(m_sdk, drRef, types, info.index, current, isInt)) {
                IFR1_LOG_ERROR(m_sdk, "Unsupported DataRef type for dataref-toggle: {}", value);
                return;
            }

            double onValue = actionConfig.value("on-value", 1.0);
            double offValue = actionConfig.value("off-value", 0.0);
            constexpr double kEpsilon = 1e-5;
            bool isOn = isInt
                ? (static_cast<int>(std::round(current)) == static_cast<int>(std::round(onValue)))
                : (std::fabs(current - onValue) <= kEpsilon);
            double next = isOn ? offValue : onValue;

            IFR1_LOG_VERBOSE(m_sdk, "Toggling dataref: {} (current: {}) -> {}", value, current, next);

            if (!WriteNumericValue(m_sdk, drRef, types, info.index, next)) {
                IFR1_LOG_ERROR(m_sdk, "Unsupported DataRef type for dataref-toggle write: {}", value);
            }
        } else {
            IFR1_LOG_ERROR(m_sdk, "DataRef not found: {}", value);
        }
    } else if (type == "sound") {
        std::string fullPath = m_sdk.GetSystemPath() + value;
        m_sdk.PlaySound(fullPath);
    } else if (type == "dataref-adjust") {
        auto info = ::ParseDataRef(value);
        void* drRef = nullptr;
        int types = 0;
        if (ResolveDataRef(info.name, drRef, types)) {
            double current = 0.0;
            bool isInt = false;
            if (!ReadNumericValue(m_sdk, drRef, types, info.index, current, isInt)) {
                IFR1_LOG_ERROR(m_sdk, "Unsupported DataRef type for dataref-adjust: {}", value);
                return;
            }

            double adj = actionConfig.value("adjustment", 0.0);
            double next = current + adj;

            if (actionConfig.contains("min") && actionConfig.contains("max")) {
                double minVal = actionConfig["min"].get<double>();
                double maxVal = actionConfig["max"].get<double>();
                std::string limitType = actionConfig.value("limit-type", "clamp");

                if (limitType == "wrap") {
                    next = WrapValue(next, minVal, maxVal, isInt, adj);
                } else {
                    if (minVal > maxVal) {
                        std::swap(minVal, maxVal);
                    }
                    next = std::clamp(next, minVal, maxVal);
                }
            }

            IFR1_LOG_VERBOSE(m_sdk, "Adjusting dataref: {} (current: {}, adj: {}) -> {}", value, current, adj, next);

            if (!WriteNumericValue(m_sdk, drRef, types, info.index, next)) {
                IFR1_LOG_ERROR(m_sdk, "Unsupported DataRef type for dataref-adjust write: {}", value);
            }
        } else {
            IFR1_LOG_ERROR(m_sdk, "DataRef not found: {}", value);
        }
    }
}

bool EventProcessor::ShouldEvaluateNext(const nlohmann::json& actionConfig)
{
    // Check at action level
    if (actionConfig.value("continue-to-next-action", false)) return true;

    // Check at single condition level
    if (actionConfig.contains("condition")) {
        if (actionConfig["condition"].value("continue-to-next-action", false)) return true;
    }

    // Check at multiple conditions level
    if (actionConfig.contains("conditions")) {
        const auto& conditions = actionConfig["conditions"];
        if (conditions.is_array()) {
            for (const auto& cond : conditions) {
                if (cond.is_object() && cond.value("continue-to-next-action", false)) return true;
            }
        } else if (conditions.is_object()) {
            if (conditions.value("continue-to-next-action", false)) return true;
        }
    }

    return false;
}

void EventProcessor::ProcessQueue()
{
    if (!m_commandQueue.empty()) {
        void* cmdRef = m_commandQueue.front();
        m_commandQueue.pop();
        m_sdk.CommandOnce(cmdRef);
    }
}
