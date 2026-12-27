#include <gtest/gtest.h>
#include <gmock/gmock.h>
#include "MockXPlaneSDK.h"
#include "OutputProcessor.h"
#include "IFR1Protocol.h"

using ::testing::Return;
using ::testing::StrEq;

TEST(OutputProcessorTest, EvaluateLEDs_ReturnsOffIfNoConfig) {
    MockXPlaneSDK mockSdk;
    OutputProcessor processor(mockSdk);
    nlohmann::json config;
    
    processor.ParseOutputConfig(config);
    EXPECT_EQ(processor.EvaluateLEDs(0.0f), IFR1::LEDMask::OFF);
}

TEST(OutputProcessorTest, EvaluateLEDs_SetsSolidBit) {
    MockXPlaneSDK mockSdk;
    OutputProcessor processor(mockSdk);
    
    nlohmann::json config = {
        {"output", {
            {"ap", {
                {"conditions", {
                    {{"dataref", "sim/cockpit/autopilot/autopilot_mode"}, {"min", 2.0}, {"max", 2.0}, {"mode", "solid"}}
                }}
            }}
        }}
    };
    
    void* dummyDr = reinterpret_cast<void*>(0x1234);
    EXPECT_CALL(mockSdk, FindDataRef(StrEq("sim/cockpit/autopilot/autopilot_mode")))
        .WillOnce(Return(dummyDr));
    EXPECT_CALL(mockSdk, GetDataRefTypes(dummyDr)).WillOnce(Return(2)); // xplmType_Float = 2
    EXPECT_CALL(mockSdk, GetDataf(dummyDr)).WillOnce(Return(2.0f));
    
    processor.ParseOutputConfig(config);
    uint8_t bits = processor.EvaluateLEDs(0.0f);
    EXPECT_EQ(bits, IFR1::LEDMask::AP);
}

TEST(OutputProcessorTest, EvaluateLEDs_Blinks) {
    MockXPlaneSDK mockSdk;
    OutputProcessor processor(mockSdk);
    
    nlohmann::json config = {
        {"output", {
            {"alt", {
                {"conditions", {
                    {{"dataref", "sim/cockpit2/autopilot/altitude_mode"}, {"min", 5.0}, {"max", 5.0}, {"mode", "blink"}, {"blink-rate", 1.0}}
                }}
            }}
        }}
    };
    
    void* dummyDr = reinterpret_cast<void*>(0x1234);
    EXPECT_CALL(mockSdk, FindDataRef(StrEq("sim/cockpit2/autopilot/altitude_mode")))
        .WillRepeatedly(Return(dummyDr));
    EXPECT_CALL(mockSdk, GetDataRefTypes(dummyDr))
        .WillRepeatedly(Return(2)); // xplmType_Float = 2
    EXPECT_CALL(mockSdk, GetDataf(dummyDr))
        .WillRepeatedly(Return(5.0f));
    
    // 1 Hz blink -> 0.0s ON, 0.5s OFF
    processor.ParseOutputConfig(config);
    EXPECT_EQ(processor.EvaluateLEDs(0.0f), IFR1::LEDMask::ALT);
    EXPECT_EQ(processor.EvaluateLEDs(0.5f), IFR1::LEDMask::OFF);
}

TEST(OutputProcessorTest, EvaluateLEDs_BitTest) {
    MockXPlaneSDK mockSdk;
    OutputProcessor processor(mockSdk);
    
    nlohmann::json config = {
        {"output", {
            {"hdg", {
                {"conditions", {
                    {{"dataref", "sim/cockpit/autopilot/autopilot_state"}, {"bit", 1}, {"mode", "solid"}}
                }}
            }}
        }}
    };
    
    void* dummyDr = reinterpret_cast<void*>(0x1234);
    EXPECT_CALL(mockSdk, FindDataRef(StrEq("sim/cockpit/autopilot/autopilot_state")))
        .WillOnce(Return(dummyDr));
    EXPECT_CALL(mockSdk, GetDataRefTypes(dummyDr)).WillOnce(Return(1)); // xplmType_Int = 1
    // Bit 1 means (1 << 1) = 2
    EXPECT_CALL(mockSdk, GetDatai(dummyDr)).WillOnce(Return(2));
    
    processor.ParseOutputConfig(config);
    uint8_t bits = processor.EvaluateLEDs(0.0f);
    EXPECT_EQ(bits, IFR1::LEDMask::HDG);
}

TEST(OutputProcessorTest, EvaluateLEDs_IntDatarefWithMinMax) {
    MockXPlaneSDK mockSdk;
    OutputProcessor processor(mockSdk);
    
    nlohmann::json config = {
        {"output", {
            {"ap", {
                {"conditions", {
                    {{"dataref", "sim/cockpit/autopilot/autopilot_mode"}, {"min", 2.0}, {"max", 2.0}, {"mode", "solid"}}
                }}
            }}
        }}
    };
    
    void* dummyDr = reinterpret_cast<void*>(0x1234);
    EXPECT_CALL(mockSdk, FindDataRef(StrEq("sim/cockpit/autopilot/autopilot_mode")))
        .WillOnce(Return(dummyDr));
    
    // Simulate it being an INT dataref
    EXPECT_CALL(mockSdk, GetDataRefTypes(dummyDr)).WillOnce(Return(1)); // xplmType_Int = 1
    EXPECT_CALL(mockSdk, GetDatai(dummyDr)).WillOnce(Return(2));
    
    processor.ParseOutputConfig(config);
    uint8_t bits = processor.EvaluateLEDs(0.0f);
    EXPECT_EQ(bits, IFR1::LEDMask::AP);
}
