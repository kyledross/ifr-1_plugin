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

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <mutex>
#include <string>
#include <thread>

class DbusModeBroadcaster {
public:
    static constexpr const char* kDbusObjectPath = "/com/kyleross/ifr1flex";
    static constexpr const char* kDbusInterface = "com.kyleross.ifr1flex.ModeDisplay";
    static constexpr const char* kDbusSignalName = "ModeMessage";
    static constexpr std::size_t kMaxQueueSize = 32;

    DbusModeBroadcaster() = default;
    ~DbusModeBroadcaster();

    DbusModeBroadcaster(const DbusModeBroadcaster&) = delete;
    DbusModeBroadcaster& operator=(const DbusModeBroadcaster&) = delete;

    void Start();
    void Stop();
    void Publish(std::string message);

private:
    void WorkerLoop();

    std::mutex m_mutex;
    std::condition_variable m_cv;
    std::deque<std::string> m_queue;
    std::atomic<bool> m_running{false};
    std::thread m_worker;
};
