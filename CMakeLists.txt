cmake_minimum_required(VERSION 3.25)
project(ifr1flex)

# 1. Compiler Selection
if(NOT CMAKE_C_COMPILER)
    set(CMAKE_C_COMPILER clang)
endif()
if(NOT CMAKE_CXX_COMPILER)
    set(CMAKE_CXX_COMPILER clang++)
endif()

# 2. C++23 Configuration
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# 3. External Libraries (X-Plane SDK, Google Test, JSON, hidapi)
include(FetchContent)
find_package(PkgConfig REQUIRED)
find_package(Threads REQUIRED)
find_package(OpenGL REQUIRED)
pkg_check_modules(DBUS REQUIRED IMPORTED_TARGET dbus-1)

FetchContent_Declare(
  xpsdk
  URL https://github.com/X-Plane/xpsdk/archive/ed88aed734106466436ba9efd9a87332fbd9808e.tar.gz
  URL_HASH SHA256=a1b2f47fdf2ec6dc5f5feac8988093fda7ada58ab00b7c33cfa16cd4b6602401
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)

FetchContent_Declare(
  googletest
  URL https://github.com/google/googletest/archive/refs/heads/main.zip
)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)

FetchContent_Declare(
  json
  URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
)

FetchContent_Declare(
  hidapi
  URL https://github.com/libusb/hidapi/archive/refs/tags/hidapi-0.15.0.tar.gz
)

# 3.1 hidapi configuration
set(HIDAPI_BUILD_HIDTEST OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(HIDAPI_WITH_LIBUSB OFF CACHE BOOL "" FORCE)
set(HIDAPI_WITH_HIDRAW ON CACHE BOOL "" FORCE)

FetchContent_MakeAvailable(xpsdk googletest json hidapi)

enable_testing()

# 4. Definitions
add_definitions(-DAPL=0 -DIBM=0 -DLIN=1)
add_definitions(-DXPLM200 -DXPLM210 -DXPLM300 -DXPLM301 -DXPLM302 -DXPLM303 -DXPLM400 -DXPLM410 -DXPLM420 -DXPLM430 -DXPLM440)

# 5. Core Logic Library (Testable)
add_library(ifr1flex_core STATIC
        src/core/ConfigManager.cpp
        src/core/EventProcessor.cpp
        src/core/XPlaneSDK_Actual.cpp
        src/core/HIDManager.cpp
        src/core/OutputProcessor.cpp
        src/core/DeviceHandler.cpp
        src/core/DbusModeBroadcaster.cpp
        src/core/DbusModeBroadcaster.h
        src/core/ModeDisplay.cpp
        src/core/SettingsManager.cpp
        src/core/SettingsManager.h
        src/core/ConditionEvaluator.cpp
        src/core/ThreadSafeQueue.h
        src/core/DataRefUtils.h
        src/core/IHardwareManager.h
        src/core/IFR1Protocol.h
        src/catalog/SimulatorCatalog.cpp
        src/catalog/SimulatorCatalog.h
        src/catalog/WebApiCommandFetcher.cpp
        src/catalog/WebApiCommandFetcher.h
        src/ui/BrowserBridge.cpp
        src/ui/BrowserBridge.h
)
target_include_directories(ifr1flex_core PUBLIC
    src
    src/core
    ${xpsdk_SOURCE_DIR}/CHeaders/XPLM
    ${xpsdk_SOURCE_DIR}/CHeaders/Widgets
    ${hidapi_SOURCE_DIR}
)
target_link_libraries(ifr1flex_core PUBLIC
    nlohmann_json::nlohmann_json
    hidapi::hidapi
    PkgConfig::DBUS
    Threads::Threads
)

# 6. Create Library (Plugin Target)
add_library(ifr1flex SHARED
    src/plugin_main.cpp
    src/ui/BrowserWindow.cpp
    src/ui/BrowserWindow.h
)
target_include_directories(ifr1flex PRIVATE
    src
)
target_link_libraries(ifr1flex PRIVATE
    ifr1flex_core
    OpenGL::GL
)

# 7. Static Linking
target_link_options(ifr1flex PRIVATE -static-libgcc -static-libstdc++)

# 8. Output Formatting
set_target_properties(ifr1flex PROPERTIES PREFIX "")
set_target_properties(ifr1flex PROPERTIES SUFFIX ".xpl")

# 9. Unit Tests
add_executable(ifr1flex_tests
        tests/ConfigManager_test.cpp
        tests/EventProcessor_test.cpp
        tests/OutputProcessor_test.cpp
        tests/DeviceHandler_test.cpp
        tests/ModeDisplay_test.cpp
        tests/SettingsManager_test.cpp
        tests/ConditionalAction_test.cpp
        tests/ConfigValidation_test.cpp
        tests/ThreadSafeQueue_test.cpp
        tests/SimulatorCatalog_test.cpp
        tests/BrowserBridge_test.cpp
)
target_include_directories(ifr1flex_tests PRIVATE tests)
target_compile_definitions(ifr1flex_tests PRIVATE TEST_CONFIG_DIR="${CMAKE_CURRENT_SOURCE_DIR}/configs")
target_link_libraries(ifr1flex_tests PRIVATE
        ifr1flex_core
        gtest_main
        gmock
)
add_test(NAME ifr1flex_tests COMMAND ifr1flex_tests)
