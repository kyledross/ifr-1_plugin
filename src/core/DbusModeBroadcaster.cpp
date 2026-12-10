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

#include "DbusModeBroadcaster.h"

#include <dbus/dbus.h>

#include <chrono>

namespace {

constexpr auto kReconnectBackoff = std::chrono::seconds(5);
std::once_flag gDbusThreadsInitFlag;

void EnsureDbusThreadsInit() {
    std::call_once(gDbusThreadsInitFlag, []() { dbus_threads_init_default(); });
}

void CloseConnection(DBusConnection*& conn) {
    if (conn) {
        dbus_connection_close(conn);
        dbus_connection_unref(conn);
        conn = nullptr;
    }
}

DBusConnection* TryOpenSessionBus() {
    DBusError err;
    dbus_error_init(&err);
    DBusConnection* conn = dbus_bus_get_private(DBUS_BUS_SESSION, &err);
    if (dbus_error_is_set(&err)) {
        dbus_error_free(&err);
    }
    if (!conn) {
        return nullptr;
    }
    dbus_connection_set_exit_on_disconnect(conn, FALSE);
    return conn;
}

} // namespace

DbusModeBroadcaster::~DbusModeBroadcaster() {
    Stop();
}

void DbusModeBroadcaster::Start() {
    if (m_running.exchange(true)) {
        return;
    }
    m_worker = std::thread([this]() { WorkerLoop(); });
}

void DbusModeBroadcaster::Stop() {
    if (!m_running.exchange(false)) {
        return;
    }
    m_cv.notify_all();
    if (m_worker.joinable()) {
        m_worker.join();
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    m_queue.clear();
}

void DbusModeBroadcaster::Publish(std::string message) {
    if (message.empty() || !m_running.load()) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_running.load()) {
            return;
        }
        if (m_queue.size() >= kMaxQueueSize) {
            m_queue.pop_front();
        }
        m_queue.push_back(std::move(message));
    }
    m_cv.notify_one();
}

void DbusModeBroadcaster::WorkerLoop() {
    EnsureDbusThreadsInit();

    DBusConnection* conn = nullptr;
    auto lastConnectAttempt = std::chrono::steady_clock::time_point::min();

    while (m_running.load()) {
        std::string message;
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            m_cv.wait(lock, [this]() { return !m_running.load() || !m_queue.empty(); });
            if (!m_running.load()) {
                break;
            }
            message = std::move(m_queue.front());
            m_queue.pop_front();
        }

        if (conn && !dbus_connection_get_is_connected(conn)) {
            CloseConnection(conn);
        }

        if (!conn) {
            const auto now = std::chrono::steady_clock::now();
            if (lastConnectAttempt != std::chrono::steady_clock::time_point::min() &&
                (now - lastConnectAttempt) < kReconnectBackoff) {
                continue;
            }
            lastConnectAttempt = now;
            conn = TryOpenSessionBus();
            if (!conn) {
                continue;
            }
        }

        DBusMessage* msg =
            dbus_message_new_signal(kDbusObjectPath, kDbusInterface, kDbusSignalName);
        if (!msg) {
            continue;
        }

        const char* text = message.c_str();
        if (dbus_message_append_args(msg, DBUS_TYPE_STRING, &text, DBUS_TYPE_INVALID)) {
            if (!dbus_connection_send(conn, msg, nullptr)) {
                CloseConnection(conn);
            } else {
                dbus_connection_flush(conn);
            }
        }
        dbus_message_unref(msg);
    }

    CloseConnection(conn);
}
