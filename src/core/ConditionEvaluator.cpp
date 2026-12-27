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

#include "ConditionEvaluator.h"
#include "DataRefUtils.h"
#include "Logger.h"
#include "ParsedCondition.h"
#include <algorithm>
#include <cstdint>
#include <nlohmann/json.hpp>
#include <string>

namespace {

bool ReadNumericDataRef(IXPlaneSDK& sdk, void* drRef, int types, int index, double& outVal) {
    if (index != -1) {
        if ((types & static_cast<int>(DataRefType::IntArray)) != 0) {
            outVal = static_cast<double>(sdk.GetDataiArray(drRef, index));
            return true;
        }
        if ((types & static_cast<int>(DataRefType::FloatArray)) != 0) {
            outVal = static_cast<double>(sdk.GetDatafArray(drRef, index));
            return true;
        }
        return false;
    }

    if ((types & static_cast<int>(DataRefType::Int)) != 0) {
        outVal = static_cast<double>(sdk.GetDatai(drRef));
        return true;
    }
    if ((types & static_cast<int>(DataRefType::Double)) != 0) {
        outVal = sdk.GetDatad(drRef);
        return true;
    }
    if ((types & static_cast<int>(DataRefType::Float)) != 0) {
        outVal = static_cast<double>(sdk.GetDataf(drRef));
        return true;
    }
    return false;
}

bool TestBit(double val, int bit) {
    if (bit < 0 || bit >= 32) {
        return false;
    }
    const auto bits = static_cast<uint32_t>(static_cast<int64_t>(val));
    return (bits & (1u << bit)) != 0;
}

} // namespace

bool ConditionEvaluator::EvaluateCondition(const nlohmann::json& condition, bool verbose) const {
    if (!condition.contains("dataref")) return false;

    std::string rawDrName = condition["dataref"];
    auto info = ::ParseDataRef(rawDrName);
    void* drRef = m_sdk.FindDataRef(info.name.c_str());
    if (!drRef) {
        IFR1_LOG_VERBOSE(m_sdk, "Condition failed - DataRef not found: {}", info.name);
        return false;
    }

    int types = m_sdk.GetDataRefTypes(drRef);
    double val = 0.0;
    if (!ReadNumericDataRef(m_sdk, drRef, types, info.index, val)) {
        IFR1_LOG_VERBOSE(m_sdk, "Condition failed - unsupported DataRef type for: {}", rawDrName);
        return false;
    }

    bool result = false;

    if (condition.contains("bit")) {
        int bit = condition["bit"].get<int>();
        result = TestBit(val, bit);
    } else if (condition.contains("min") && condition.contains("max")) {
        double minVal = condition["min"].get<double>();
        double maxVal = condition["max"].get<double>();
        result = (val >= minVal && val <= maxVal);
    }

    IFR1_LOG_VERBOSE_IF(m_sdk, verbose, "Testing {} (value: {}) against {} -> {}", rawDrName, val,
        [&] {
            if (condition.contains("bit")) {
                return std::string("bit ") + std::to_string(condition["bit"].get<int>()) + " set";
            }
            if (condition.contains("min") && condition.contains("max")) {
                return std::string("range [") + std::to_string(condition["min"].get<double>()) + ", " +
                       std::to_string(condition["max"].get<double>()) + "]";
            }
            return std::string("unknown test");
        }(),
        result ? "TRUE" : "FALSE");

    return result;
}

bool ConditionEvaluator::EvaluateParsedCondition(const ParsedCondition& condition, bool verbose) const {
    if (!condition.drRef) {
        if (!condition.baseName.empty()) {
            if (condition.lookupCooldown > 0) {
                --condition.lookupCooldown;
                return false;
            }
            condition.drRef = m_sdk.FindDataRef(condition.baseName.c_str());
            if (condition.drRef) {
                condition.cachedTypes = m_sdk.GetDataRefTypes(condition.drRef);
                condition.lookupCooldown = 0;
            } else {
                condition.lookupCooldown = 60;
                IFR1_LOG_VERBOSE(m_sdk, "Condition failed - DataRef not found: {}", condition.rawName);
                return false;
            }
        } else {
            IFR1_LOG_VERBOSE(m_sdk, "Condition failed - DataRef not found: {}", condition.rawName);
            return false;
        }
    }

    if (condition.cachedTypes == 0) {
        condition.cachedTypes = m_sdk.GetDataRefTypes(condition.drRef);
    }
    double val = 0.0;
    if (!ReadNumericDataRef(m_sdk, condition.drRef, condition.cachedTypes, condition.index, val)) {
        IFR1_LOG_VERBOSE(m_sdk, "Condition failed - unsupported DataRef type for: {}", condition.rawName);
        return false;
    }

    bool result = false;

    if (condition.bit) {
        result = TestBit(val, *condition.bit);
    } else if (condition.minVal && condition.maxVal) {
        result = (val >= *condition.minVal && val <= *condition.maxVal);
    }

    IFR1_LOG_VERBOSE_IF(m_sdk, verbose, "Testing {} (value: {}) against {} -> {}", condition.rawName, val,
        [&] {
            if (condition.bit) return std::string("bit ") + std::to_string(*condition.bit) + " set";
            if (condition.minVal && condition.maxVal) return std::string("range [") + std::to_string(*condition.minVal) + ", " + std::to_string(*condition.maxVal) + "]";
            return std::string("unknown test");
        }(),
        result ? "TRUE" : "FALSE");

    return result;
}

bool ConditionEvaluator::EvaluateConditions(const nlohmann::json& actionConfig, bool verbose) const {
    // If there is no "conditions" or "condition" key, it's always true (default action)
    if (!actionConfig.contains("conditions") && !actionConfig.contains("condition")) {
        IFR1_LOG_VERBOSE(m_sdk, "No conditions for this action, assuming TRUE");
        return true;
    }

    if (actionConfig.contains("conditions")) {
        const auto& conditions = actionConfig["conditions"];
        if (conditions.is_array()) {
            return std::all_of(conditions.begin(), conditions.end(),
                                       [this, verbose](const auto& condition)
                                       {
                                           return EvaluateCondition(condition, verbose);
                                       });
        } else {
            return EvaluateCondition(conditions, verbose);
        }
    }

    if (actionConfig.contains("condition")) {
        return EvaluateCondition(actionConfig["condition"], verbose);
    }

    return true;
}
