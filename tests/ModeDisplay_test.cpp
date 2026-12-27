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

#include <gtest/gtest.h>
#include <gmock/gmock.h>
#include "ModeDisplay.h"
#include "MockXPlaneSDK.h"
#include "SettingsManager.h"

namespace {

using ::testing::_;
using ::testing::Return;
using ::testing::NiceMock;

TEST(ModeDisplayTest, AnimationSequence) {
    NiceMock<MockXPlaneSDK> sdk;
    SettingsManager settings("test_mode_display_settings.json");
    settings.SetString("osd-position", "lower-left");
    
    IXPlaneSDK::WindowCreateParams capturedParams{};
    EXPECT_CALL(sdk, CreateWindowEx(_)).WillOnce([&](const IXPlaneSDK::WindowCreateParams& params){
        capturedParams = params;
        return reinterpret_cast<void*>(0x1234);
    });

    EXPECT_CALL(sdk, MeasureString(_)).WillRepeatedly(Return(100));
    EXPECT_CALL(sdk, GetFontHeight()).WillRepeatedly(Return(20));
    EXPECT_CALL(sdk, GetWindowGeometry(_, _, _, _, _)).WillRepeatedly([](void*, int* l, int* t, int* r, int* b){
        *l = 0; *t = 50; *r = 150; *b = 0;
    });
    EXPECT_CALL(sdk, GetScreenBoundsGlobal(_, _, _, _)).WillRepeatedly([](int* l, int* t, int* r, int* b){
        *l = 0; *t = 1080; *r = 1920; *b = 0;
    });
    EXPECT_CALL(sdk, DestroyWindow(_)).WillOnce(Return());

    ModeDisplay display(sdk, settings);

    display.ShowMessage("TEST", 0.0f);

    // Fade in halfway (0.125s / 0.25s = 0.5 opacity)
    display.Update(0.125f);
    EXPECT_CALL(sdk, DrawRectangle(_, _, _, _, _)).Times(1);
    EXPECT_CALL(sdk, DrawRectangleOutline(_, _, _, _, _)).Times(1);
    EXPECT_CALL(sdk, DrawString(_, _, _, _)).Times(1);
    capturedParams.drawCallback(reinterpret_cast<void*>(0x1234), capturedParams.refcon);

    // Stay (1.0s)
    display.Update(1.0f);
    EXPECT_CALL(sdk, DrawRectangle(_, _, _, _, _)).Times(1);
    EXPECT_CALL(sdk, DrawRectangleOutline(_, _, _, _, _)).Times(1);
    EXPECT_CALL(sdk, DrawString(_, _, _, _)).Times(1);
    capturedParams.drawCallback(reinterpret_cast<void*>(0x1234), capturedParams.refcon);

    // Fade out halfway (2.75s is 0.5s into 1s fade out which starts at 2.25s)
    display.Update(2.75f);
    EXPECT_CALL(sdk, DrawRectangle(_, _, _, _, _)).Times(1);
    EXPECT_CALL(sdk, DrawRectangleOutline(_, _, _, _, _)).Times(1);
    EXPECT_CALL(sdk, DrawString(_, _, _, _)).Times(1);
    capturedParams.drawCallback(reinterpret_cast<void*>(0x1234), capturedParams.refcon);

    // Done
    display.Update(3.5f);
    EXPECT_CALL(sdk, DrawRectangle(_, _, _, _, _)).Times(0);
    EXPECT_CALL(sdk, DrawString(_, _, _, _)).Times(0);
    capturedParams.drawCallback(reinterpret_cast<void*>(0x1234), capturedParams.refcon);
}

TEST(ModeDisplayTest, RestartsOnNewMessage) {
    NiceMock<MockXPlaneSDK> sdk;
    SettingsManager settings("test_mode_display_settings2.json");
    settings.SetString("osd-position", "lower-left");
    ModeDisplay display(sdk, settings);

    display.ShowMessage("FIRST", 0.0f);
    display.Update(0.3f);

    display.ShowMessage("SECOND", 0.6f);
    display.Update(0.7f);
}
}
