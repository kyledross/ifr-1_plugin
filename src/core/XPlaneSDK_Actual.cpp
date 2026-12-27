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

#include "XPlaneSDK.h"
#include "XPLMDataAccess.h"
#include "XPLMUtilities.h"
#include "XPLMProcessing.h"
#include "XPLMSound.h"
#include "XPLMGraphics.h"
#include "XPLMDisplay.h"
#include <GL/gl.h>
#include <memory>
#include <string>
#include <fstream>
#include <vector>
#include <unordered_map>
#include <cstring>
#include <filesystem>
#include <format>

struct SoundBuffer {
    std::vector<char> data;
    int frequency{};
    int channels{};
};

class XPlaneSDK : public IXPlaneSDK {
public:
    void* FindDataRef(const char* name) override {
        return XPLMFindDataRef(name);
    }

    int GetDataRefTypes(void* dataRef) override {
        return XPLMGetDataRefTypes(static_cast<XPLMDataRef>(dataRef));
    }

    int GetDatai(void* dataRef) override {
        return XPLMGetDatai(static_cast<XPLMDataRef>(dataRef));
    }

    void SetDatai(void* dataRef, int value) override {
        XPLMSetDatai(static_cast<XPLMDataRef>(dataRef), value);
    }

    float GetDataf(void* dataRef) override {
        return XPLMGetDataf(static_cast<XPLMDataRef>(dataRef));
    }

    void SetDataf(void* dataRef, float value) override {
        XPLMSetDataf(static_cast<XPLMDataRef>(dataRef), value);
    }
    
    int GetDataiArray(void* dataRef, int index) override {
        int val = 0;
        XPLMGetDatavi(static_cast<XPLMDataRef>(dataRef), &val, index, 1);
        return val;
    }

    void SetDataiArray(void* dataRef, int value, int index) override {
        XPLMSetDatavi(static_cast<XPLMDataRef>(dataRef), &value, index, 1);
    }

    float GetDatafArray(void* dataRef, int index) override {
        float val = 0.0f;
        XPLMGetDatavf(static_cast<XPLMDataRef>(dataRef), &val, index, 1);
        return val;
    }

    void SetDatafArray(void* dataRef, float value, int index) override {
        XPLMSetDatavf(static_cast<XPLMDataRef>(dataRef), &value, index, 1);
    }

    int GetDatab(void* dataRef, void* outData, int offset, int maxLength) override {
        return XPLMGetDatab(static_cast<XPLMDataRef>(dataRef), outData, offset, maxLength);
    }

    double GetDatad(void* dataRef) override {
        return dataRef ? XPLMGetDatad(static_cast<XPLMDataRef>(dataRef)) : 0.0;
    }

    void SetDatad(void* dataRef, double value) override {
        if (dataRef) {
            XPLMSetDatad(static_cast<XPLMDataRef>(dataRef), value);
        }
    }

    bool CanWriteDataRef(void* dataRef) override {
        return dataRef ? (XPLMCanWriteDataRef(static_cast<XPLMDataRef>(dataRef)) != 0) : false;
    }

    std::vector<ifr1::catalog::CatalogEntry> EnumerateLiveDataRefs() override {
        auto formatType = [](XPLMDataTypeID type) -> std::string {
            if ((type & xplmType_Double) != 0) return "double";
            if ((type & xplmType_Float) != 0) return "float";
            if ((type & xplmType_Int) != 0) return "int";
            if ((type & xplmType_FloatArray) != 0) return "float[]";
            if ((type & xplmType_IntArray) != 0) return "int[]";
            if ((type & xplmType_Data) != 0) return "byte[]";
            return "unknown";
        };

        const int total = XPLMCountDataRefs();
        if (total <= 0) {
            return {};
        }

        std::vector<ifr1::catalog::CatalogEntry> entries;
        entries.reserve(static_cast<std::size_t>(total));

        constexpr int kBatchSize = 512;
        std::vector<XPLMDataRef> batch(kBatchSize, nullptr);

        for (int offset = 0; offset < total; offset += kBatchSize) {
            const int count = std::min(kBatchSize, total - offset);
            XPLMGetDataRefsByIndex(offset, count, batch.data());
            for (int i = 0; i < count; ++i) {
                if (!batch[i]) {
                    continue;
                }
                XPLMDataRefInfo_t info{};
                info.structSize = sizeof(XPLMDataRefInfo_t);
                XPLMGetDataRefInfo(batch[i], &info);
                if (!info.name || info.name[0] == '\0') {
                    continue;
                }
                entries.push_back(ifr1::catalog::CatalogEntry{
                    .path = info.name,
                    .type = formatType(info.type),
                    .description = "Live registered dataref",
                    .writable = (info.writable != 0),
                });
            }
        }

        return entries;
    }

    void* FindCommand(const char* name) override {
        return XPLMFindCommand(name);
    }

    void CommandOnce(void* commandRef) override {
        XPLMCommandOnce(static_cast<XPLMCommandRef>(commandRef));
    }

    void CommandBegin(void* commandRef) override {
        XPLMCommandBegin(static_cast<XPLMCommandRef>(commandRef));
    }

    void CommandEnd(void* commandRef) override {
        XPLMCommandEnd(static_cast<XPLMCommandRef>(commandRef));
    }

    void Log(LogLevel level, const char* string) override {
        if (level > m_logLevel) return;

        const char* prefix = "[INFO] ";
        switch (level) {
            case LogLevel::Error: prefix = "[ERROR] "; break;
            case LogLevel::Info: prefix = "[INFO] "; break;
            case LogLevel::Verbose: prefix = "[DEBUG] "; break;
        }
        
        std::string fullMsg = "IFR-1 Flex: ";
        fullMsg += prefix;
        fullMsg += string;
        if (fullMsg.back() != '\n') {
            fullMsg += '\n';
        }
        XPLMDebugString(fullMsg.c_str());
    }

    void SetLogLevel(LogLevel level) override {
        m_logLevel = level;
    }

    [[nodiscard]] LogLevel GetLogLevel() const override {
        return m_logLevel;
    }

    float GetElapsedTime() override {
        return XPLMGetElapsedTime();
    }

    std::string GetSystemPath() override {
        char path[512]{};
        XPLMGetSystemPath(path);
        return std::string{path};
    }

    bool FileExists(const std::string& path) override {
        return std::filesystem::exists(path);
    }

    void PlaySound(const std::string& path) override {
        auto it = m_sounds.find(path);
        if (it == m_sounds.end()) {
            SoundBuffer buffer;
            if (LoadWav(path, buffer)) {
                it = m_sounds.emplace(path, std::move(buffer)).first;
            } else {
                Log(LogLevel::Error, std::format("Failed to load sound: {}", path).c_str());
                return;
            }
        }

        const auto& buf = it->second;
        XPLMPlayPCMOnBus(
            const_cast<char*>(buf.data.data()),
            static_cast<uint32_t>(buf.data.size()),
            FMOD_SOUND_FORMAT_PCM16,
            buf.frequency,
            buf.channels,
            0, // loop
            xplm_AudioUI,
            nullptr, // callback
            nullptr  // refcon
        );
    }

    void DrawString(const float color[4], int x, int y, const char* string) override {
        XPLMSetGraphicsState(0, 0, 0, 0, 1, 0, 0);
        
        bool useAdditive = (color[3] < 1.0f);
        if (useAdditive) {
            // XPLMDrawString often resets alpha to 1.0. 
            // We use additive blending with pre-multiplied RGB to simulate transparency on dark backgrounds.
            glBlendFunc(GL_SRC_ALPHA, GL_ONE);
        }

        float drawColor[3] = { color[0] * color[3], color[1] * color[3], color[2] * color[3] };
        XPLMDrawString(drawColor, x, y, const_cast<char*>(string), nullptr, xplmFont_Proportional);

        if (useAdditive) {
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        }
    }

    void DrawRectangle(const float color[4], int l, int t, int r, int b) override {
        XPLMSetGraphicsState(0, 0, 0, 0, 1, 0, 0);
        glColor4f(color[0], color[1], color[2], color[3]);
        glBegin(GL_QUADS);
        glVertex2i(l, t);
        glVertex2i(r, t);
        glVertex2i(r, b);
        glVertex2i(l, b);
        glEnd();
    }

    void DrawRectangleOutline(const float color[4], int l, int t, int r, int b) override {
        XPLMSetGraphicsState(0, 0, 0, 0, 1, 0, 0);
        glColor4f(color[0], color[1], color[2], color[3]);
        glBegin(GL_LINE_LOOP);
        glVertex2i(l, t);
        glVertex2i(r, t);
        glVertex2i(r, b);
        glVertex2i(l, b);
        glEnd();
    }

    int MeasureString(const char* string) override {
        return static_cast<int>(XPLMMeasureString(xplmFont_Proportional, string, static_cast<int>(std::strlen(string))));
    }

    int GetFontHeight() override {
        int h;
        XPLMGetFontDimensions(xplmFont_Proportional, nullptr, &h, nullptr);
        return h;
    }

    void GetScreenSize(int* outWidth, int* outHeight) override {
        int l, t, r, b;
        XPLMGetScreenBoundsGlobal(&l, &t, &r, &b);
        if (outWidth) *outWidth = r - l;
        if (outHeight) *outHeight = t - b;
    }

    void GetScreenBoundsGlobal(int* outLeft, int* outTop, int* outRight, int* outBottom) override {
        XPLMGetScreenBoundsGlobal(outLeft, outTop, outRight, outBottom);
    }

    void* CreateWindowEx(const WindowCreateParams& params) override {
        XPLMCreateWindow_t xparams{};
        xparams.structSize = sizeof(xparams);
        xparams.left = params.left;
        xparams.top = params.top;
        xparams.right = params.right;
        xparams.bottom = params.bottom;
        xparams.visible = params.visible;
        xparams.drawWindowFunc = reinterpret_cast<XPLMDrawWindow_f>(params.drawCallback);
        xparams.refcon = params.refcon;
        xparams.layer = xplm_WindowLayerFloatingWindows;
        xparams.decorateAsFloatingWindow = xplm_WindowDecorationNone;

        return XPLMCreateWindowEx(&xparams);
    }

    void DestroyWindow(void* windowId) override {
        XPLMDestroyWindow(static_cast<XPLMWindowID>(windowId));
    }

    void SetWindowVisible(void* windowId, int visible) override {
        XPLMSetWindowIsVisible(static_cast<XPLMWindowID>(windowId), visible);
    }

    void SetWindowGeometry(void* windowId, int left, int top, int right, int bottom) override {
        XPLMSetWindowGeometry(static_cast<XPLMWindowID>(windowId), left, top, right, bottom);
    }

    void GetWindowGeometry(void* windowId, int* outLeft, int* outTop, int* outRight, int* outBottom) override {
        XPLMGetWindowGeometry(static_cast<XPLMWindowID>(windowId), outLeft, outTop, outRight, outBottom);
    }

private:
    LogLevel m_logLevel = LogLevel::Info;
    std::unordered_map<std::string, SoundBuffer> m_sounds;

    static bool LoadWav(const std::string& path, SoundBuffer& buffer) {
        std::ifstream file(path, std::ios::binary);
        if (!file) return false;

        auto read4 = [&](char* out) { return file.read(out, 4).gcount() == 4; };
        auto read2 = [&](uint16_t& out) { return file.read(reinterpret_cast<char*>(&out), 2).gcount() == 2; };
        auto read4u = [&](uint32_t& out) { return file.read(reinterpret_cast<char*>(&out), 4).gcount() == 4; };

        char id[4];
        if (!read4(id) || std::memcmp(id, "RIFF", 4) != 0) return false;
        uint32_t riffSize;
        if (!read4u(riffSize)) return false;
        if (!read4(id) || std::memcmp(id, "WAVE", 4) != 0) return false;

        bool fmtFound = false;
        bool dataFound = false;

        while (read4(id)) {
            uint32_t chunkSize;
            if (!read4u(chunkSize)) break;

            if (std::memcmp(id, "fmt ", 4) == 0) {
                if (chunkSize < 16) return false;
                uint16_t formatTag;
                if (!read2(formatTag) || formatTag != 1) return false; // Not PCM
                uint16_t channels;
                if (!read2(channels)) return false;
                buffer.channels = channels;
                uint32_t frequency;
                if (!read4u(frequency)) return false;
                buffer.frequency = static_cast<int>(frequency);
                file.seekg(6, std::ios::cur); // Skip bytes/sec and block align
                uint16_t bitsPerSample;
                if (!read2(bitsPerSample) || bitsPerSample != 16) return false;
                const uint32_t paddedChunkSize = chunkSize + (chunkSize & 1u);
                if (paddedChunkSize > 16) {
                    file.seekg(static_cast<std::streamoff>(paddedChunkSize - 16), std::ios::cur);
                }
                fmtFound = true;
                if (dataFound) break;
            } else if (std::memcmp(id, "data", 4) == 0) {
                // Guard against malformed files with absurdly large chunk sizes
                constexpr uint32_t kMaxWavBytes = 10u * 1024u * 1024u; // 10 MB
                if (chunkSize > kMaxWavBytes) return false;
                buffer.data.resize(chunkSize);
                file.read(buffer.data.data(), chunkSize);
                if (static_cast<uint32_t>(file.gcount()) != chunkSize) return false;
                if ((chunkSize & 1u) != 0) {
                    file.seekg(1, std::ios::cur);
                }
                dataFound = true;
                if (fmtFound) break;
            } else {
                const uint32_t paddedChunkSize = chunkSize + (chunkSize & 1u);
                file.seekg(static_cast<std::streamoff>(paddedChunkSize), std::ios::cur);
            }
        }

        return fmtFound && dataFound;
    }
};

std::unique_ptr<IXPlaneSDK> CreateXPlaneSDK() {
    return std::make_unique<XPlaneSDK>();
}
