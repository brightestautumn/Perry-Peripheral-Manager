cmake_minimum_required(VERSION 3.22)
project(phantom_air_control VERSION 0.4.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(PHANTOM_BUILD_TESTS "Build C++ unit tests" ON)
option(PHANTOM_BUILD_GUI "Build Qt6 GUI application" ON)

find_package(Threads REQUIRED)
find_package(nlohmann_json REQUIRED)

add_library(phantom_core STATIC
    src/core/models.cpp
    src/core/protocol.cpp
    src/core/storage.cpp
    src/core/device.cpp
    src/core/device_registry.cpp
    src/core/vendor_capture.cpp
    src/core/input_codes.cpp
    src/core/input_service.cpp
    src/devices/evofox_phantom_air.cpp
)
target_include_directories(phantom_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(phantom_core PUBLIC
    nlohmann_json::nlohmann_json
    Threads::Threads
)
target_compile_options(phantom_core PRIVATE -Wall -Wextra -Wpedantic)
target_compile_definitions(phantom_core PUBLIC
    PHANTOM_AIR_VERSION="${PROJECT_VERSION}"
    PHANTOM_AIR_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
)

add_executable(phantom-air-cli
    src/cli/main.cpp
)
target_link_libraries(phantom-air-cli PRIVATE phantom_core)
target_compile_options(phantom-air-cli PRIVATE -Wall -Wextra -Wpedantic)

add_executable(phantom-air-inputd
    src/daemon/main.cpp
)
target_link_libraries(phantom-air-inputd PRIVATE phantom_core)
target_compile_options(phantom-air-inputd PRIVATE -Wall -Wextra -Wpedantic)

if(PHANTOM_BUILD_GUI)
    find_package(Qt6 REQUIRED COMPONENTS Widgets Svg Network)
    set(CMAKE_AUTOMOC ON)
    set(CMAKE_AUTORCC ON)
    add_executable(phantom-air-control
        src/gui/main.cpp
        src/gui/main_window.cpp
        src/gui/hid_worker.cpp
        src/gui/flow_layout.cpp
        src/gui/material_widgets.cpp
        src/gui/mouse_widget.cpp
        src/gui/lighting_engine.cpp
        src/gui/lighting_card.cpp
        src/gui/hardware_color_picker.cpp
        src/gui/key_remap_popup.cpp
        src/gui/icons.cpp
        src/gui/theme.cpp
        src/gui/resources.qrc
    )
    target_link_libraries(phantom-air-control PRIVATE
        phantom_core
        Qt6::Widgets
        Qt6::Svg
    )
    target_compile_options(phantom-air-control PRIVATE -Wall -Wextra -Wpedantic)

    # =========================================================================
    # Perry Modular Peripheral Platform (Core UI Library & Zero-Default Shell)
    # =========================================================================
    add_library(perry_ui SHARED
        include/perry_ui/theme.hpp
        include/perry_ui/icons.hpp
        include/perry_ui/widgets.hpp
        include/perry_ui/color_wheel.hpp
        include/perry_ui/device_canvas.hpp
        src/ui/theme.cpp
        src/ui/icons.cpp
        src/ui/widgets.cpp
        src/ui/color_wheel.cpp
        src/ui/device_canvas.cpp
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
        src/app/shell_pages.hpp
        src/app/workspace_tabs.hpp
        src/app/main_window.hpp
        src/app/main.cpp
        src/app/app_controller.cpp
        src/app/shell_pages.cpp
        src/app/controls_lighting_tabs.cpp
        src/app/perf_macros_device_tabs.cpp
        src/app/main_window.cpp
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
# Perry Core SDK (Pure C++20, Zero Qt Dependency) & Tools (Zero Built-in Modules)
# =============================================================================
add_library(perry_sdk SHARED
    src/sdk/types.cpp
    src/sdk/log.cpp
    src/sdk/transport.cpp
    src/sdk/module_loader.cpp
    src/sdk/storage.cpp
    src/sdk/input_rules.cpp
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

add_executable(perry-modctl src/tools/perry_modctl.cpp)
target_link_libraries(perry-modctl PRIVATE perry_sdk)
target_compile_options(perry-modctl PRIVATE -Wall -Wextra -Wpedantic)
set_target_properties(perry-modctl PROPERTIES INSTALL_RPATH "\$ORIGIN/../lib")

add_executable(perry-inputd
    src/daemon/perry_inputd.cpp
    src/core/input_codes.cpp
)
target_include_directories(perry-inputd PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(perry-inputd PRIVATE perry_sdk)
target_compile_options(perry-inputd PRIVATE -Wall -Wextra -Wpedantic)
set_target_properties(perry-inputd PROPERTIES INSTALL_RPATH "\$ORIGIN/../lib")

if(PHANTOM_BUILD_TESTS)
    enable_testing()
    find_package(GTest REQUIRED)
    add_executable(phantom_tests
        tests/test_models.cpp
        tests/test_protocol.cpp
        tests/test_device.cpp
        tests/test_device_registry.cpp
        tests/test_storage.cpp
        tests/test_input_service.cpp
        tests/test_vendor_capture.cpp
    )
    target_link_libraries(phantom_tests PRIVATE
        phantom_core
        GTest::gtest_main
    )
    target_compile_options(phantom_tests PRIVATE -Wall -Wextra -Wpedantic)
    include(GoogleTest)
    gtest_discover_tests(phantom_tests)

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

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

configure_file(data/phantom-air-input.service.in
    "${CMAKE_CURRENT_BINARY_DIR}/phantom-air-input.service" @ONLY)

install(TARGETS phantom-air-cli phantom-air-inputd RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(TARGETS perry_sdk perry-modctl perry-inputd
    EXPORT PerryTargets
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
)
if(PHANTOM_BUILD_GUI)
    install(TARGETS phantom-air-control RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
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

install(FILES data/io.github.phantomair.Control.desktop
    DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES data/io.github.phantomair.Control.metainfo.xml
    DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
install(FILES data/io.github.phantomair.Control.svg
    DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/phantom-air-input.service"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/systemd/user)
install(FILES fixtures/vendor-capture/evofox-capture-baseline.bin
    DESTINATION ${CMAKE_INSTALL_DATADIR}/phantom-air-control)
