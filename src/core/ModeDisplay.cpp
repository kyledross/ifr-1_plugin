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

#include "ModeDisplay.h"
#include <algorithm>

ModeDisplay::ModeDisplay(IXPlaneSDK& sdk, SettingsManager& settingsManager) 
    : m_sdk(sdk), m_settingsManager(settingsManager) {
    IXPlaneSDK::WindowCreateParams params{};
    params.left = 20;
    params.bottom = 20;
    params.right = 200;
    params.top = 80;
    params.visible = 0;
    params.drawCallback = ModeDisplay::DrawCallback;
    params.refcon = this;
    m_windowId = m_sdk.CreateWindowEx(params);
}

ModeDisplay::~ModeDisplay() {
    if (m_windowId) {
        m_sdk.DestroyWindow(m_windowId);
    }
}

void ModeDisplay::ShowMessage(const std::string& message, float currentTime) {
    m_message = message;
    m_startTime = currentTime;
    m_opacity = 0.0f;

    UpdatePosition();
}

void ModeDisplay::Update(float currentTime) {
    std::string currentPosition = m_settingsManager.GetString("osd-position", "disabled");
    if (currentPosition != m_lastPosition) {
        UpdatePosition();
        m_lastPosition = currentPosition;
    }

    if (m_startTime < 0 || currentPosition == "disabled") {
        m_opacity = 0.0f;
    } else {
        float elapsed = currentTime - m_startTime;
        if (elapsed < 0.25f) {
            m_opacity = elapsed / 0.25f;
        } else if (elapsed < 2.25f) {
            m_opacity = 1.0f;
        } else if (elapsed < 3.25f) {
            m_opacity = 1.0f - (elapsed - 2.25f) / 1.0f;
        } else {
            m_opacity = 0.0f;
            m_startTime = -1.0f;
        }
    }

    const bool visible = (m_opacity > 0.0f);
    if (m_windowId && visible != m_lastVisible) {
        m_sdk.SetWindowVisible(m_windowId, visible ? 1 : 0);
        m_lastVisible = visible;
    }
}

void ModeDisplay::DrawCallback(void* /*windowId*/, void* refcon) {
    auto* self = static_cast<ModeDisplay*>(refcon);
    self->DrawWindow();
}

void ModeDisplay::DrawWindow() {
    if (m_opacity <= 0.0f || m_message.empty()) return;

    int l, t, r, b;
    m_sdk.GetWindowGeometry(m_windowId, &l, &t, &r, &b);
    int width = r - l;
    int height = t - b;

    // Box (black)
    float boxColor[4] = {0.0f, 0.0f, 0.0f, m_opacity * 0.9f};
    m_sdk.DrawRectangle(boxColor, l, t, r, b);

    // Border (white)
    float borderColor[4] = {1.0f, 1.0f, 1.0f, m_opacity};
    m_sdk.DrawRectangleOutline(borderColor, l, t, r, b);

    // Text (white)
    float textColor[4] = {1.0f, 1.0f, 1.0f, m_opacity};
    int textW = m_sdk.MeasureString(m_message.c_str());
    int textH = m_sdk.GetFontHeight();

    int textX = l + (width - textW) / 2;
    int textY = b + (height - textH) / 2 + 2;

    // Draw only once for better clarity (1:1 pixel mapping in window helps)
    m_sdk.DrawString(textColor, textX, textY, m_message.c_str());
}

void ModeDisplay::UpdatePosition() {
    if (!m_windowId) return;

    int textW = m_sdk.MeasureString(m_message.c_str());
    int textH = m_sdk.GetFontHeight();

    int paddingX = 8;
    int paddingY = 4;
    int boxW = textW + paddingX * 2;
    int boxH = textH + paddingY * 2;

    std::string position = m_settingsManager.GetString("osd-position", "disabled");

    int screenL, screenT, screenR, screenB;
    m_sdk.GetScreenBoundsGlobal(&screenL, &screenT, &screenR, &screenB);

    int margin = 20;
    int l, b;

    if (position == "lower-left") {
        l = screenL + margin;
        b = screenB + margin;
    } else if (position == "lower-right") {
        l = screenR - boxW - margin;
        b = screenB + margin;
    } else if (position == "upper-left") {
        l = screenL + margin;
        b = screenT - boxH - margin;
    } else if (position == "upper-right") {
        l = screenR - boxW - margin;
        b = screenT - boxH - margin;
    } else {
        l = screenL + margin;
        b = screenB + margin;
    }

    m_sdk.SetWindowGeometry(m_windowId, l, b + boxH, l + boxW, b);
}
