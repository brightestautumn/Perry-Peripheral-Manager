cmake_minimum_required(VERSION 3.22)
project(perry VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(PERRY_BUILD_TESTS "Build C++ unit tests" ON)
option(PERRY_BUILD_GUI "Build Qt6 GUI application" ON)

find_package(Threads REQUIRED)
find_package(nlohmann_json REQUIRED)

# =============================================================================
# 1. Perry Core SDK (Pure C++20, Zero Qt Dependency)
# =============================================================================
add_library(perry_sdk SHARED
    src/sdk/input_codes.cpp
    src/sdk/input_rules.cpp
    src/sdk/log.cpp
    src/sdk/module_loader.cpp
    src/sdk/storage.cpp
    src/sdk/transport.cpp
    src/sdk/types.cpp
)
add_library(Perry::SDK ALIAS perry_sdk)
target_include_directories(perry_sdk PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_link_libraries(perry_sdk PUBLIC
    nlohmann_json::nlohmann_json
    Threads::Threads
    ${CMAKE_DL_LIBS}
)
target_compile_options(perry_sdk PRIVATE -Wall -Wextra -Wpedantic)
set_target_properties(perry_sdk PROPERTIES EXPORT_NAME SDK)

# =============================================================================
# 2. CLI & Host Virtual Input Daemon
# =============================================================================
add_executable(perry-modctl
    src/tools/perry_modctl.cpp
)
target_link_libraries(perry-modctl PRIVATE perry_sdk)
target_compile_options(perry-modctl PRIVATE -Wall -Wextra -Wpedantic)
set_target_properties(perry-modctl PROPERTIES INSTALL_RPATH "\$ORIGIN/../lib")

add_executable(perry-inputd
    src/daemon/perry_inputd.cpp
)
target_link_libraries(perry-inputd PRIVATE perry_sdk)
target_compile_options(perry-inputd PRIVATE -Wall -Wextra -Wpedantic)
set_target_properties(perry-inputd PROPERTIES INSTALL_RPATH "\$ORIGIN/../lib")

# =============================================================================
# 3. Perry UI Library & Desktop Shell
# =============================================================================
if(PERRY_BUILD_GUI)
    find_package(Qt6 REQUIRED COMPONENTS Widgets Svg Network)
    set(CMAKE_AUTOMOC ON)

    add_library(perry_ui SHARED
        include/perry_ui/color_wheel.hpp
        include/perry_ui/device_canvas.hpp
        include/perry_ui/icons.hpp
        include/perry_ui/theme.hpp
        include/perry_ui/widgets.hpp
        src/ui/color_wheel.cpp
        src/ui/device_canvas.cpp
        src/ui/icons.cpp
        src/ui/theme.cpp
        src/ui/widgets.cpp
    )
    add_library(Perry::UI ALIAS perry_ui)
    target_include_directories(perry_ui PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
    )
    target_link_libraries(perry_ui PUBLIC
        perry_sdk
        Qt6::Widgets
        Qt6::Svg
    )
    target_compile_options(perry_ui PRIVATE -Wall -Wextra -Wpedantic)
    set_target_properties(perry_ui PROPERTIES
        EXPORT_NAME UI
        INSTALL_RPATH "\$ORIGIN"
    )

    add_executable(perry
        src/app/app_controller.hpp
        src/app/main_window.hpp
        src/app/shell_pages.hpp
        src/app/workspace_tabs.hpp
        src/app/app_controller.cpp
        src/app/controls_lighting_tabs.cpp
        src/app/main.cpp
        src/app/main_window.cpp
        src/app/perf_macros_device_tabs.cpp
        src/app/shell_pages.cpp
    )
    target_link_libraries(perry PRIVATE
        perry_sdk
        perry_ui
        Qt6::Widgets
        Qt6::Svg
        Qt6::Network
    )
    target_compile_options(perry PRIVATE -Wall -Wextra -Wpedantic)
    set_target_properties(perry PROPERTIES INSTALL_RPATH "\$ORIGIN/../lib")
endif()

# =============================================================================
# 4. Unit Tests
# =============================================================================
if(PERRY_BUILD_TESTS)
    enable_testing()
    find_package(GTest REQUIRED)
    include(GoogleTest)

    add_executable(perry_tests
        tests/test_perry_sdk.cpp
    )
    target_link_libraries(perry_tests PRIVATE
        perry_sdk
        GTest::gtest_main
    )
    target_compile_options(perry_tests PRIVATE -Wall -Wextra -Wpedantic)
    gtest_discover_tests(perry_tests)
endif()

# =============================================================================
# 5. Install Rules & CMake Package Export
# =============================================================================
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

configure_file(data/perry-input.service.in
    "${CMAKE_CURRENT_BINARY_DIR}/perry-input.service" @ONLY)

install(TARGETS perry_sdk perry-modctl perry-inputd
    EXPORT PerryTargets
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
)
if(PERRY_BUILD_GUI)
    install(TARGETS perry perry_ui
        EXPORT PerryTargets
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    )
endif()

install(DIRECTORY include/perry_sdk include/perry_ui
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)
install(EXPORT PerryTargets
    FILE PerryTargets.cmake
    NAMESPACE Perry::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Perry
)
configure_package_config_file(cmake/PerryConfig.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/PerryConfig.cmake"
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Perry
)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/PerryConfig.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Perry
)

install(FILES data/io.github.perry.Manager.desktop
    DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES data/io.github.perry.Manager.metainfo.xml
    DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
install(FILES data/io.github.perry.Manager.svg
    DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/perry-input.service"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/systemd/user)
