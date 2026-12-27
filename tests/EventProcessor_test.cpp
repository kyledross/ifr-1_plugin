#include <gtest/gtest.h>
#include <gmock/gmock.h>
#include "EventProcessor.h"
#include "MockXPlaneSDK.h"
#include <nlohmann/json.hpp>
#include <string>

using ::testing::Return;
using ::testing::StrEq;

using ::testing::Return;
using ::testing::NiceMock;

TEST(EventProcessorTest, ProcessEvent_CallsCommandOnce) {
    MockXPlaneSDK mockSdk;
    EventProcessor processor(mockSdk);

    nlohmann::json config = {
        {"modes", {
            {"com1", {
                {"swap", {
                    {"short-press", {
                        {"actions", {
                            {
                                {"type", "command"},
                                {"value", "sim/radios/com1_standy_flip"}
                            }
                        }}
                    }}
                }}
            }}
        }}
    };

    void* dummyCmd = reinterpret_cast<void*>(0x1234);
    EXPECT_CALL(mockSdk, FindCommand(::testing::StrEq("sim/radios/com1_standy_flip")))
        .WillOnce(Return(dummyCmd));
    EXPECT_CALL(mockSdk, CommandOnce(dummyCmd));

    processor.ProcessEvent(config, "com1", "swap", "short-press");
    processor.ProcessQueue();
}

TEST(EventProcessorTest, ProcessEvent_CallsSetDataf) {
    MockXPlaneSDK mockSdk;
    EventProcessor processor(mockSdk);

    nlohmann::json config = {
        {"modes", {
            {"com1", {
                {"swap", {
                    {"long-press", {
                        {"actions", {
                            {
                                {"type", "dataref-set"},
                                {"value", "sim/cockpit2/radios/actuators/com1_standby_frequency_hz_833"},
                                {"adjustment", 121500}
                            }
                        }}
                    }}
                }}
            }}
        }}
    };

    void* dummyDr = reinterpret_cast<void*>(0x5678);
    EXPECT_CALL(mockSdk, FindDataRef(::testing::StrEq("sim/cockpit2/radios/actuators/com1_standby_frequency_hz_833")))
        .WillOnce(Return(dummyDr));
    EXPECT_CALL(mockSdk, GetDataRefTypes(dummyDr)).WillOnce(Return(2)); // xplmType_Float = 2
    EXPECT_CALL(mockSdk, SetDataf(dummyDr, 121500.0f));

    processor.ProcessEvent(config, "com1", "swap", "long-press");
}

TEST(EventProcessorTest, ProcessEvent_CallsDatarefAdjustWrap) {
    MockXPlaneSDK mockSdk;
    EventProcessor processor(mockSdk);

    nlohmann::json config = {
        {"modes", {
            {"hdg", {
                {"inner-knob", {
                    {"rotate-clockwise", {
                        {"actions", {
                            {
                                {"type", "dataref-adjust"},
                                {"value", "sim/cockpit/autopilot/heading_mag"},
                                {"adjustment", 1.0},
                                {"min", 0.0},
                                {"max", 359.0},
                                {"limit-type", "wrap"}
                            }
                        }}
                    }}
                }}
            }}
        }}
    };

    void* dummyDr = reinterpret_cast<void*>(0x9ABC);
    EXPECT_CALL(mockSdk, FindDataRef(::testing::StrEq("sim/cockpit/autopilot/heading_mag")))
        .WillOnce(Return(dummyDr));
    EXPECT_CALL(mockSdk, GetDataRefTypes(dummyDr)).WillOnce(Return(2)); // xplmType_Float = 2
    EXPECT_CALL(mockSdk, GetDataf(dummyDr)).WillOnce(Return(359.0f));
    EXPECT_CALL(mockSdk, SetDataf(dummyDr, 0.0f));

    processor.ProcessEvent(config, "hdg", "inner-knob", "rotate-clockwise");
}

TEST(EventProcessorTest, ProcessEvent_CallsDatarefAdjustClamp) {
    MockXPlaneSDK mockSdk;
    EventProcessor processor(mockSdk);

    nlohmann::json config = {
        {"modes", {
            {"ap", {
                {"outer-knob", {
                    {"rotate-counterclockwise", {
                        {"actions", {
                            {
                                {"type", "dataref-adjust"},
                                {"value", "sim/cockpit/autopilot/altitude"},
                                {"adjustment", -100.0},
                                {"min", 0.0},
                                {"max", 40000.0},
                                {"limit-type", "clamp"}
                            }
                        }}
                    }}
                }}
            }}
        }}
    };

    void* dummyDr = reinterpret_cast<void*>(0xDEF0);
    EXPECT_CALL(mockSdk, FindDataRef(::testing::StrEq("sim/cockpit/autopilot/altitude")))
        .WillOnce(Return(dummyDr));
    EXPECT_CALL(mockSdk, GetDataRefTypes(dummyDr)).WillOnce(Return(2)); // xplmType_Float = 2
    EXPECT_CALL(mockSdk, GetDataf(dummyDr)).WillOnce(Return(50.0f));
    EXPECT_CALL(mockSdk, SetDataf(dummyDr, 0.0f));

    processor.ProcessEvent(config, "ap", "outer-knob", "rotate-counterclockwise");
}

TEST(EventProcessorTest, ProcessEvent_AdjustsIntDataref) {
    MockXPlaneSDK mockSdk;
    EventProcessor processor(mockSdk);
    
    nlohmann::json config = {
        {"modes", {
            {"xpdr", {
                {"inner-knob", {
                    {"rotate-clockwise", {
                        {"actions", {
                            {
                                {"type", "dataref-adjust"},
                                {"value", "sim/transponder/transponder_code"},
                                {"adjustment", 1.0},
                                {"min", 0.0},
                                {"max", 7777.0}
                            }
                        }}
                    }}
                }}
            }}
        }}
    };

    void* dummyDr = reinterpret_cast<void*>(0x1234);
    EXPECT_CALL(mockSdk, FindDataRef(::testing::StrEq("sim/transponder/transponder_code")))
        .WillOnce(Return(dummyDr));
    EXPECT_CALL(mockSdk, GetDataRefTypes(dummyDr)).WillOnce(Return(1)); // xplmType_Int = 1
    EXPECT_CALL(mockSdk, GetDatai(dummyDr)).WillOnce(Return(1200));
    EXPECT_CALL(mockSdk, SetDatai(dummyDr, 1201));
    
    processor.ProcessEvent(config, "xpdr", "inner-knob", "rotate-clockwise");
}

TEST(EventProcessorTest, ProcessEvent_LogsAtVerboseLevel) {
    NiceMock<MockXPlaneSDK> mockSdk;
    EventProcessor processor(mockSdk);

    nlohmann::json config = {
        {"modes", {
            {"com1", {
                {"swap", {
                    {"short-press", {
                        {"actions", {
                            {
                                {"type", "command"},
                                {"value", "sim/radios/com1_standy_flip"}
                            }
                        }}
                    }}
                }}
            }}
        }}
    };

    void* dummyCmd = reinterpret_cast<void*>(0x1234);
    EXPECT_CALL(mockSdk, FindCommand(::testing::StrEq("sim/radios/com1_standy_flip")))
        .WillOnce(Return(dummyCmd));
    EXPECT_CALL(mockSdk, CommandOnce(dummyCmd));
    
    // GetLogLevel should be called to check if verbose logging is enabled for conditions
    EXPECT_CALL(mockSdk, GetLogLevel()).WillRepeatedly(Return(LogLevel::Verbose));

    // Log should be called with Verbose level for the event and action
    EXPECT_CALL(mockSdk, Log(LogLevel::Verbose, ::testing::_)).WillRepeatedly(Return());
    EXPECT_CALL(mockSdk, Log(LogLevel::Verbose, ::testing::HasSubstr("Event - mode: com1"))).Times(1);
    EXPECT_CALL(mockSdk, Log(LogLevel::Verbose, ::testing::HasSubstr("Queueing command"))).Times(1);

    processor.ProcessEvent(config, "com1", "swap", "short-press");
    processor.ProcessQueue();
}

TEST(EventProcessorTest, ProcessEvent_ExecutesMultipleActionsWhenRequested) {
    MockXPlaneSDK mockSdk;
    EventProcessor processor(mockSdk);

    nlohmann::json config = {
        {"modes", {
            {"com1", {
                {"swap", {
                    {"short-press", {
                        {"actions", {
                            {
                                {"condition", {{"dataref", "sim/test/dr1"}, {"min", 1}, {"max", 1}, {"continue-to-next-action", true}}},
                                {"type", "command"},
                                {"value", "sim/test/cmd1"}
                            },
                            {
                                {"type", "command"},
                                {"value", "sim/test/cmd2"}
                            }
                        }}
                    }}
                }}
            }}
        }}
    };

    void* dr1 = reinterpret_cast<void*>(0x1);
    void* cmd1 = reinterpret_cast<void*>(0x10);
    void* cmd2 = reinterpret_cast<void*>(0x20);

    EXPECT_CALL(mockSdk, FindDataRef(::testing::StrEq("sim/test/dr1"))).WillRepeatedly(::testing::Return(dr1));
    EXPECT_CALL(mockSdk, GetDataRefTypes(dr1)).WillRepeatedly(::testing::Return(1)); // Int
    EXPECT_CALL(mockSdk, GetDatai(dr1)).WillRepeatedly(::testing::Return(1));

    EXPECT_CALL(mockSdk, FindCommand(::testing::StrEq("sim/test/cmd1"))).WillOnce(::testing::Return(cmd1));
    EXPECT_CALL(mockSdk, CommandOnce(cmd1));

    EXPECT_CALL(mockSdk, FindCommand(::testing::StrEq("sim/test/cmd2"))).WillOnce(::testing::Return(cmd2));
    EXPECT_CALL(mockSdk, CommandOnce(cmd2));

    processor.ProcessEvent(config, "com1", "swap", "short-press");
    processor.ProcessQueue();
    processor.ProcessQueue();
}

TEST(EventProcessorTest, ProcessEvent_StopsAtFirstMatchByDefaultForArray) {
    MockXPlaneSDK mockSdk;
    EventProcessor processor(mockSdk);

    nlohmann::json config = {
        {"modes", {
            {"com1", {
                {"swap", {
                    {"short-press", {
                        {"actions", {
                            {
                                {"condition", {{"dataref", "sim/test/dr1"}, {"min", 1}, {"max", 1}}},
                                {"type", "command"},
                                {"value", "sim/test/cmd1"}
                            },
                            {
                                {"type", "command"},
                                {"value", "sim/test/cmd2"}
                            }
                        }}
                    }}
                }}
            }}
        }}
    };

    void* dr1 = reinterpret_cast<void*>(0x1);
    void* cmd1 = reinterpret_cast<void*>(0x10);

    EXPECT_CALL(mockSdk, FindDataRef(::testing::StrEq("sim/test/dr1"))).WillRepeatedly(::testing::Return(dr1));
    EXPECT_CALL(mockSdk, GetDataRefTypes(dr1)).WillRepeatedly(::testing::Return(1)); // Int
    EXPECT_CALL(mockSdk, GetDatai(dr1)).WillRepeatedly(::testing::Return(1));

    EXPECT_CALL(mockSdk, FindCommand(::testing::StrEq("sim/test/cmd1"))).WillOnce(::testing::Return(cmd1));
    EXPECT_CALL(mockSdk, CommandOnce(cmd1));

    // cmd2 should NOT be called
    EXPECT_CALL(mockSdk, FindCommand(::testing::StrEq("sim/test/cmd2"))).Times(0);

    processor.ProcessEvent(config, "com1", "swap", "short-press");
    processor.ProcessQueue();
}

TEST(EventProcessorTest, DataRefAdjust_ArrayFloat) {
    MockXPlaneSDK mockSdk;
    EventProcessor processor(mockSdk);

    void* drRef = reinterpret_cast<void*>(0x1234);
    std::string drName = "sim/cockpit2/switches/panel_brightness_ratio[1]";
    
    EXPECT_CALL(mockSdk, FindDataRef(StrEq("sim/cockpit2/switches/panel_brightness_ratio"))).WillOnce(Return(drRef));
    EXPECT_CALL(mockSdk, GetDataRefTypes(drRef)).WillOnce(Return(static_cast<int>(DataRefType::FloatArray)));
    EXPECT_CALL(mockSdk, GetDatafArray(drRef, 1)).WillOnce(Return(0.5f));
    EXPECT_CALL(mockSdk, SetDatafArray(drRef, 0.6f, 1)).Times(1);

    nlohmann::json config = {
        {"modes", {
            {"com1", {
                {"knob_inner", {
                    {"rotate_cw", {
                        {"actions", {
                            {
                                {"type", "dataref-adjust"},
                                {"value", drName},
                                {"adjustment", 0.1}
                            }
                        }}
                    }}
                }}
            }}
        }}
    };

    processor.ProcessEvent(config, "com1", "knob_inner", "rotate_cw");
}

TEST(EventProcessorTest, DataRefAdjust_ArrayInt) {
    MockXPlaneSDK mockSdk;
    EventProcessor processor(mockSdk);

    void* drRef = reinterpret_cast<void*>(0x1234);
    std::string drName = "sim/custom/array_int[2]";
    
    EXPECT_CALL(mockSdk, FindDataRef(StrEq("sim/custom/array_int"))).WillOnce(Return(drRef));
    EXPECT_CALL(mockSdk, GetDataRefTypes(drRef)).WillOnce(Return(static_cast<int>(DataRefType::IntArray)));
    EXPECT_CALL(mockSdk, GetDataiArray(drRef, 2)).WillOnce(Return(10));
    EXPECT_CALL(mockSdk, SetDataiArray(drRef, 11, 2)).Times(1);

    nlohmann::json config = {
        {"modes", {
            {"com1", {
                {"knob_inner", {
                    {"rotate_cw", {
                        {"actions", {
                            {
                                {"type", "dataref-adjust"},
                                {"value", drName},
                                {"adjustment", 1}
                            }
                        }}
                    }}
                }}
            }}
        }}
    };

    processor.ProcessEvent(config, "com1", "knob_inner", "rotate_cw");
}

TEST(EventProcessorTest, ProcessEvent_DatarefToggle_IntOffToOn) {
    MockXPlaneSDK mockSdk;
    EventProcessor processor(mockSdk);

    nlohmann::json config = {
        {"modes", {
            {"baro", {
                {"swap", {
                    {"short-press", {
                        {"actions", {
                            {
                                {"type", "dataref-toggle"},
                                {"value", "sim/physics/metric_press"}
                            }
                        }}
                    }}
                }}
            }}
        }}
    };

    void* dummyDr = reinterpret_cast<void*>(0xBEEF);
    EXPECT_CALL(mockSdk, FindDataRef(::testing::StrEq("sim/physics/metric_press")))
        .WillOnce(Return(dummyDr));
    EXPECT_CALL(mockSdk, GetDataRefTypes(dummyDr)).WillOnce(Return(1)); // xplmType_Int = 1
    EXPECT_CALL(mockSdk, GetDatai(dummyDr)).WillOnce(Return(0));
    EXPECT_CALL(mockSdk, SetDatai(dummyDr, 1));

    processor.ProcessEvent(config, "baro", "swap", "short-press");
}

TEST(EventProcessorTest, ProcessEvent_DatarefToggle_IntOnToOff) {
    MockXPlaneSDK mockSdk;
    EventProcessor processor(mockSdk);

    nlohmann::json config = {
        {"modes", {
            {"baro", {
                {"swap", {
                    {"short-press", {
                        {"actions", {
                            {
                                {"type", "dataref-toggle"},
                                {"value", "sim/physics/metric_press"}
                            }
                        }}
                    }}
                }}
            }}
        }}
    };

    void* dummyDr = reinterpret_cast<void*>(0xBEEF);
    EXPECT_CALL(mockSdk, FindDataRef(::testing::StrEq("sim/physics/metric_press")))
        .WillOnce(Return(dummyDr));
    EXPECT_CALL(mockSdk, GetDataRefTypes(dummyDr)).WillOnce(Return(1)); // xplmType_Int = 1
    EXPECT_CALL(mockSdk, GetDatai(dummyDr)).WillOnce(Return(1));
    EXPECT_CALL(mockSdk, SetDatai(dummyDr, 0));

    processor.ProcessEvent(config, "baro", "swap", "short-press");
}

TEST(EventProcessorTest, ProcessEvent_DatarefToggle_CustomOnOff) {
    MockXPlaneSDK mockSdk;
    EventProcessor processor(mockSdk);

    nlohmann::json config = {
        {"modes", {
            {"baro", {
                {"swap", {
                    {"short-press", {
                        {"actions", {
                            {
                                {"type", "dataref-toggle"},
                                {"value", "sim/test/two_state"},
                                {"on-value", 2},
                                {"off-value", 1}
                            }
                        }}
                    }}
                }}
            }}
        }}
    };

    void* dummyDr = reinterpret_cast<void*>(0xCAFE);
    EXPECT_CALL(mockSdk, FindDataRef(::testing::StrEq("sim/test/two_state")))
        .WillOnce(Return(dummyDr));
    EXPECT_CALL(mockSdk, GetDataRefTypes(dummyDr)).WillOnce(Return(1)); // xplmType_Int = 1
    EXPECT_CALL(mockSdk, GetDatai(dummyDr)).WillOnce(Return(1));
    EXPECT_CALL(mockSdk, SetDatai(dummyDr, 2));

    processor.ProcessEvent(config, "baro", "swap", "short-press");
}

TEST(EventProcessorTest, DataRefSet_ArrayFloat) {
    MockXPlaneSDK mockSdk;
    EventProcessor processor(mockSdk);

    void* drRef = reinterpret_cast<void*>(0x1234);
    std::string drName = "sim/cockpit2/switches/panel_brightness_ratio[0]";
    
    EXPECT_CALL(mockSdk, FindDataRef(StrEq("sim/cockpit2/switches/panel_brightness_ratio"))).WillOnce(Return(drRef));
    EXPECT_CALL(mockSdk, GetDataRefTypes(drRef)).WillOnce(Return(static_cast<int>(DataRefType::FloatArray)));
    EXPECT_CALL(mockSdk, SetDatafArray(drRef, 0.8f, 0)).Times(1);

    nlohmann::json config = {
        {"modes", {
            {"com1", {
                {"knob_inner", {
                    {"button_press", {
                        {"actions", {
                            {
                                {"type", "dataref-set"},
                                {"value", drName},
                                {"adjustment", 0.8}
                            }
                        }}
                    }}
                }}
            }}
        }}
    };

    processor.ProcessEvent(config, "com1", "knob_inner", "button_press");
}
// New tests for command send-count
TEST(EventProcessorTest, Command_SendCount_DefaultSendsOnce) {
    MockXPlaneSDK mockSdk;
    EventProcessor processor(mockSdk);

    nlohmann::json config = {
        {"modes", {
            {"com1", {
                {"button", {
                    {"press", {
                        {"actions", {
                            {
                                {"type", "command"},
                                {"value", "sim/operation/screenshot"}
                            }
                        }}
                    }}
                }}
            }}
        }}
    };

    void* cmdRef = reinterpret_cast<void*>(0x123);
    EXPECT_CALL(mockSdk, FindCommand(StrEq("sim/operation/screenshot"))).WillOnce(Return(cmdRef));
    EXPECT_CALL(mockSdk, CommandOnce(cmdRef)).Times(1);

    processor.ProcessEvent(config, "com1", "button", "press");
    processor.ProcessQueue();
}

TEST(EventProcessorTest, Command_SendCount_Multiple) {
    MockXPlaneSDK mockSdk;
    EventProcessor processor(mockSdk);

    nlohmann::json config = {
        {"modes", {
            {"com1", {
                {"button", {
                    {"press", {
                        {"actions", {
                            {
                                {"type", "command"},
                                {"value", "sim/operation/screenshot"},
                                {"send-count", 3}
                            }
                        }}
                    }}
                }}
            }}
        }}
    };

    void* cmdRef = reinterpret_cast<void*>(0x123);
    EXPECT_CALL(mockSdk, FindCommand(StrEq("sim/operation/screenshot"))).WillOnce(Return(cmdRef));
    EXPECT_CALL(mockSdk, CommandOnce(cmdRef)).Times(3);

    processor.ProcessEvent(config, "com1", "button", "press");
    processor.ProcessQueue();
    processor.ProcessQueue();
    processor.ProcessQueue();
}

TEST(EventProcessorTest, Command_SendCount_Zero) {
    MockXPlaneSDK mockSdk;
    EventProcessor processor(mockSdk);

    nlohmann::json config = {
        {"modes", {
            {"com1", {
                {"button", {
                    {"press", {
                        {"actions", {
                            {
                                {"type", "command"},
                                {"value", "sim/operation/screenshot"},
                                {"send-count", 0}
                            }
                        }}
                    }}
                }}
            }}
        }}
    };

    void* cmdRef = reinterpret_cast<void*>(0x123);
    EXPECT_CALL(mockSdk, FindCommand(StrEq("sim/operation/screenshot"))).WillOnce(Return(cmdRef));
    EXPECT_CALL(mockSdk, CommandOnce(cmdRef)).Times(0);

    processor.ProcessEvent(config, "com1", "button", "press");
    processor.ProcessQueue();
}

TEST(EventProcessorTest, Command_SendCount_Negative) {
    MockXPlaneSDK mockSdk;
    EventProcessor processor(mockSdk);

    nlohmann::json config = {
        {"modes", {
            {"com1", {
                {"button", {
                    {"press", {
                        {"actions", {
                            {
                                {"type", "command"},
                                {"value", "sim/operation/screenshot"},
                                {"send-count", -2}
                            }
                        }}
                    }}
                }}
            }}
        }}
    };

    void* cmdRef = reinterpret_cast<void*>(0x123);
    EXPECT_CALL(mockSdk, FindCommand(StrEq("sim/operation/screenshot"))).WillOnce(Return(cmdRef));
    EXPECT_CALL(mockSdk, CommandOnce(cmdRef)).Times(2);

    processor.ProcessEvent(config, "com1", "button", "press");
    processor.ProcessQueue();
    processor.ProcessQueue();
}

TEST(EventProcessorTest, CommandQueueLimit_EnforcedAtTen) {
    NiceMock<MockXPlaneSDK> mockSdk;
    EventProcessor processor(mockSdk);

    nlohmann::json config = {
        {"modes", {
            {"com1", {
                {"button", {
                    {"press", {
                        {"actions", {
                            {
                                {"type", "command"},
                                {"value", "sim/test/cmd"},
                                {"send-count", 15}
                            }
                        }}
                    }}
                }}
            }}
        }}
    };

    void* cmdRef = reinterpret_cast<void*>(0x123);
    EXPECT_CALL(mockSdk, FindCommand(StrEq("sim/test/cmd"))).WillOnce(Return(cmdRef));
    EXPECT_CALL(mockSdk, GetLogLevel()).WillRepeatedly(Return(LogLevel::Verbose));
    
    // Allow other log calls
    EXPECT_CALL(mockSdk, Log(::testing::_, ::testing::_)).WillRepeatedly(::testing::Return());

    // We expect exactly 10 commands to be processed, even though we requested 15
    EXPECT_CALL(mockSdk, CommandOnce(cmdRef)).Times(10);
    
    // We also expect a log message about discarding commands
    EXPECT_CALL(mockSdk, Log(LogLevel::Verbose, ::testing::HasSubstr("Command queue full, discarding command"))).Times(5);

    processor.ProcessEvent(config, "com1", "button", "press");
    
    // Try to process 15 times, but only 10 should happen
    for (int i = 0; i < 15; ++i) {
        processor.ProcessQueue();
    }
}

TEST(EventProcessorTest, ProcessEvent_PlaysSound) {
    MockXPlaneSDK mockSdk;
    EventProcessor processor(mockSdk);

    nlohmann::json config = {
        {"modes", {
            {"fms1", {
                {"vnav", {
                    {"short-press", {
                        {"actions", {
                            {
                                {"type", "sound"},
                                {"value", "Resources/sounds/systems/click.wav"}
                            }
                        }}
                    }}
                }}
            }}
        }}
    };

    EXPECT_CALL(mockSdk, GetSystemPath()).WillOnce(Return("/xplane/"));
    EXPECT_CALL(mockSdk, PlaySound("/xplane/Resources/sounds/systems/click.wav")).Times(1);

    processor.ProcessEvent(config, "fms1", "vnav", "short-press");
}

TEST(EventProcessorTest, ProcessEvent_HandlesObjectWithActionsArray) {
    using ::testing::StrEq;
    using ::testing::Return;
    
    MockXPlaneSDK sdk;
    EventProcessor processor(sdk);

    nlohmann::json config = {
        {"modes", {
            {"com1", {
                {"inner-knob", {
                    {"rotate-clockwise", {
                        {"description", "Test event description"},
                        {"actions", {
                            {{"type", "command"}, {"value", "cmd1"}, {"continue-to-next-action", true}},
                            {{"type", "command"}, {"value", "cmd2"}}
                        }}
                    }}
                }}
            }}
        }}
    };

    void* cmd1 = reinterpret_cast<void*>(0x1);
    void* cmd2 = reinterpret_cast<void*>(0x2);

    EXPECT_CALL(sdk, FindCommand(StrEq("cmd1"))).WillOnce(Return(cmd1));
    EXPECT_CALL(sdk, FindCommand(StrEq("cmd2"))).WillOnce(Return(cmd2));
    EXPECT_CALL(sdk, GetLogLevel()).WillRepeatedly(Return(LogLevel::Info));
    EXPECT_CALL(sdk, Log(::testing::_, ::testing::_)).WillRepeatedly(Return());

    processor.ProcessEvent(config, "com1", "inner-knob", "rotate-clockwise");
    
    EXPECT_CALL(sdk, CommandOnce(cmd1));
    processor.ProcessQueue();
    EXPECT_CALL(sdk, CommandOnce(cmd2));
    processor.ProcessQueue();
}

TEST(EventProcessorTest, DataRefAdjust_DoubleTypeSupported) {
    MockXPlaneSDK mockSdk;
    EventProcessor processor(mockSdk);

    void* drRef = reinterpret_cast<void*>(0x4242);
    EXPECT_CALL(mockSdk, FindDataRef(StrEq("sim/test/double_val"))).WillOnce(Return(drRef));
    EXPECT_CALL(mockSdk, GetDataRefTypes(drRef)).WillOnce(Return(static_cast<int>(DataRefType::Double)));
    EXPECT_CALL(mockSdk, GetDatad(drRef)).WillOnce(Return(10.25));
    EXPECT_CALL(mockSdk, SetDatad(drRef, 11.75)).Times(1);

    nlohmann::json config = {
        {"modes", {
            {"com1", {
                {"inner-knob", {
                    {"rotate-clockwise", {
                        {"actions", {
                            {{"type", "dataref-adjust"}, {"value", "sim/test/double_val"}, {"adjustment", 1.5}}
                        }}
                    }}
                }}
            }}
        }}
    };

    processor.ProcessEvent(config, "com1", "inner-knob", "rotate-clockwise");
}

TEST(EventProcessorTest, DataRefAdjust_WrapHandlesInvertedBoundsAndFractionalFloat) {
    NiceMock<MockXPlaneSDK> mockSdk;
    EventProcessor processor(mockSdk);

    void* drRef = reinterpret_cast<void*>(0x5555);
    EXPECT_CALL(mockSdk, FindDataRef(StrEq("sim/test/fraction"))).WillRepeatedly(Return(drRef));
    EXPECT_CALL(mockSdk, GetDataRefTypes(drRef)).WillRepeatedly(Return(static_cast<int>(DataRefType::Float)));

    nlohmann::json config = {
        {"modes", {
            {"com1", {
                {"inner-knob", {
                    {"rotate-clockwise", {
                        {"actions", {
                            {
                                {"type", "dataref-adjust"},
                                {"value", "sim/test/fraction"},
                                {"adjustment", 0.2},
                                {"min", 0.0},
                                {"max", 1.0},
                                {"limit-type", "wrap"}
                            }
                        }}
                    }},
                    {"rotate-counterclockwise", {
                        {"actions", {
                            {
                                {"type", "dataref-adjust"},
                                {"value", "sim/test/fraction"},
                                {"adjustment", -0.2},
                                {"min", 1.0},
                                {"max", 0.0},
                                {"limit-type", "wrap"}
                            }
                        }}
                    }}
                }}
            }}
        }}
    };

    EXPECT_CALL(mockSdk, GetDataf(drRef)).WillOnce(Return(0.95f));
    EXPECT_CALL(mockSdk, SetDataf(drRef, ::testing::FloatNear(0.15f, 1e-4f)));
    processor.ProcessEvent(config, "com1", "inner-knob", "rotate-clockwise");

    // Inverted min/max (min=1.0, max=0.0) should swap and wrap cleanly without looping forever
    EXPECT_CALL(mockSdk, GetDataf(drRef)).WillOnce(Return(0.1f));
    EXPECT_CALL(mockSdk, SetDataf(drRef, ::testing::FloatNear(0.9f, 1e-4f)));
    processor.ProcessEvent(config, "com1", "inner-knob", "rotate-counterclockwise");
}
