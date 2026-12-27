#include <gtest/gtest.h>
#include <gmock/gmock.h>
#include "EventProcessor.h"
#include "MockXPlaneSDK.h"
#include <nlohmann/json.hpp>

using ::testing::Return;
using ::testing::StrEq;
using ::testing::_;

TEST(ConditionalActionTest, ProcessEvent_FirstMatchingConditionWins) {
    MockXPlaneSDK mockSdk;
    EventProcessor processor(mockSdk);

    nlohmann::json config = {
        {"modes", {
            {"ap", {
                {"inner-knob", {
                    {"rotate-clockwise", {
                        {"actions", {
                            {
                                {"conditions", {{{"dataref", "sim/cockpit2/autopilot/altitude_mode"}, {"min", 5}, {"max", 5}}}},
                                {"type", "dataref-adjust"},
                                {"value", "sim/cockpit/autopilot/airspeed_select"},
                                {"adjustment", 1.0}
                            },
                            {
                                {"type", "dataref-adjust"},
                                {"value", "sim/cockpit/autopilot/vertical_velocity"},
                                {"adjustment", 100.0}
                            }
                        }}
                    }}
                }}
            }}
        }}
    };

    void* modeDr = reinterpret_cast<void*>(0x1);
    void* iasDr = reinterpret_cast<void*>(0x2);
    void* vsDr = reinterpret_cast<void*>(0x3);

    // Scenario 1: FLC Mode (altitude_mode = 5)
    EXPECT_CALL(mockSdk, FindDataRef(StrEq("sim/cockpit2/autopilot/altitude_mode"))).WillRepeatedly(Return(modeDr));
    EXPECT_CALL(mockSdk, GetDataRefTypes(modeDr)).WillRepeatedly(Return(1)); // Int
    EXPECT_CALL(mockSdk, GetDatai(modeDr)).WillRepeatedly(Return(5));

    EXPECT_CALL(mockSdk, FindDataRef(StrEq("sim/cockpit/autopilot/airspeed_select"))).WillOnce(Return(iasDr));
    EXPECT_CALL(mockSdk, GetDataRefTypes(iasDr)).WillOnce(Return(2)); // Float
    EXPECT_CALL(mockSdk, GetDataf(iasDr)).WillOnce(Return(100.0f));
    EXPECT_CALL(mockSdk, SetDataf(iasDr, 101.0f));

    processor.ProcessEvent(config, "ap", "inner-knob", "rotate-clockwise");

    // Scenario 2: Not FLC Mode (altitude_mode = 4)
    EXPECT_CALL(mockSdk, GetDatai(modeDr)).WillRepeatedly(Return(4));
    EXPECT_CALL(mockSdk, FindDataRef(StrEq("sim/cockpit/autopilot/vertical_velocity"))).WillOnce(Return(vsDr));
    EXPECT_CALL(mockSdk, GetDataRefTypes(vsDr)).WillOnce(Return(2)); // Float
    EXPECT_CALL(mockSdk, GetDataf(vsDr)).WillOnce(Return(500.0f));
    EXPECT_CALL(mockSdk, SetDataf(vsDr, 600.0f));

    processor.ProcessEvent(config, "ap", "inner-knob", "rotate-clockwise");
}

TEST(ConditionalActionTest, ProcessEvent_SingleActionWithCondition) {
    MockXPlaneSDK mockSdk;
    EventProcessor processor(mockSdk);

    nlohmann::json config = {
        {"modes", {
            {"ap", {
                {"inner-knob", {
                    {"rotate-clockwise", {
                        {"actions", {
                            {
                                {"conditions", {{{"dataref", "sim/cockpit2/autopilot/altitude_mode"}, {"min", 5}, {"max", 5}}}},
                                {"type", "dataref-adjust"},
                                {"value", "sim/cockpit/autopilot/airspeed_select"},
                                {"adjustment", 1.0}
                            }
                        }}
                    }}
                }}
            }}
        }}
    };

    void* modeDr = reinterpret_cast<void*>(0x1);
    void* iasDr = reinterpret_cast<void*>(0x2);

    // Condition met
    EXPECT_CALL(mockSdk, FindDataRef(StrEq("sim/cockpit2/autopilot/altitude_mode"))).WillRepeatedly(Return(modeDr));
    EXPECT_CALL(mockSdk, GetDataRefTypes(modeDr)).WillRepeatedly(Return(1)); // Int
    EXPECT_CALL(mockSdk, GetDatai(modeDr)).WillOnce(Return(5));

    EXPECT_CALL(mockSdk, FindDataRef(StrEq("sim/cockpit/autopilot/airspeed_select"))).WillOnce(Return(iasDr));
    EXPECT_CALL(mockSdk, GetDataRefTypes(iasDr)).WillOnce(Return(2)); // Float
    EXPECT_CALL(mockSdk, GetDataf(iasDr)).WillOnce(Return(100.0f));
    EXPECT_CALL(mockSdk, SetDataf(iasDr, 101.0f));

    processor.ProcessEvent(config, "ap", "inner-knob", "rotate-clockwise");

    // Condition NOT met
    EXPECT_CALL(mockSdk, GetDatai(modeDr)).WillOnce(Return(4));
    // No other calls expected
    processor.ProcessEvent(config, "ap", "inner-knob", "rotate-clockwise");
}

TEST(ConditionalActionTest, Condition_ArrayDataRef) {
    MockXPlaneSDK mockSdk;
    ConditionEvaluator evaluator(mockSdk);

    void* drRef = reinterpret_cast<void*>(0x1234);
    std::string drName = "sim/cockpit2/switches/panel_brightness_ratio[3]";
    
    EXPECT_CALL(mockSdk, FindDataRef(StrEq("sim/cockpit2/switches/panel_brightness_ratio"))).WillOnce(Return(drRef));
    EXPECT_CALL(mockSdk, GetDataRefTypes(drRef)).WillOnce(Return(static_cast<int>(DataRefType::FloatArray)));
    EXPECT_CALL(mockSdk, GetDatafArray(drRef, 3)).WillOnce(Return(0.75f));

    nlohmann::json condition = {
        {"dataref", drName},
        {"min", 0.7},
        {"max", 0.8}
    };

    EXPECT_TRUE(evaluator.EvaluateCondition(condition, false));
}

TEST(ConditionalActionTest, Condition_Bit31AndOutOfRangeAndDouble) {
    MockXPlaneSDK mockSdk;
    ConditionEvaluator evaluator(mockSdk);

    void* intDr = reinterpret_cast<void*>(0x101);
    EXPECT_CALL(mockSdk, FindDataRef(StrEq("sim/test/bits"))).WillRepeatedly(Return(intDr));
    EXPECT_CALL(mockSdk, GetDataRefTypes(intDr)).WillRepeatedly(Return(static_cast<int>(DataRefType::Int)));
    EXPECT_CALL(mockSdk, GetDatai(intDr)).WillRepeatedly(Return(static_cast<int>(0x80000000u)));

    EXPECT_TRUE(evaluator.EvaluateCondition({{"dataref", "sim/test/bits"}, {"bit", 31}}, false));
    EXPECT_FALSE(evaluator.EvaluateCondition({{"dataref", "sim/test/bits"}, {"bit", 32}}, false));
    EXPECT_FALSE(evaluator.EvaluateCondition({{"dataref", "sim/test/bits"}, {"bit", -1}}, false));

    void* dblDr = reinterpret_cast<void*>(0x102);
    EXPECT_CALL(mockSdk, FindDataRef(StrEq("sim/test/dbl"))).WillOnce(Return(dblDr));
    EXPECT_CALL(mockSdk, GetDataRefTypes(dblDr)).WillOnce(Return(static_cast<int>(DataRefType::Double)));
    EXPECT_CALL(mockSdk, GetDatad(dblDr)).WillOnce(Return(42.5));

    EXPECT_TRUE(evaluator.EvaluateCondition({{"dataref", "sim/test/dbl"}, {"min", 42.0}, {"max", 43.0}}, false));
}
