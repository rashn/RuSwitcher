cmake_minimum_required(VERSION 3.24)
project(RuSwitcherNative LANGUAGES CXX)

set(RUSWITCHER_VERSION "0.10.0-beta.1" CACHE STRING "Display version embedded in RuSwitcher.exe")
set(RUSWITCHER_VERSION_NUMERIC "0.10.0.1" CACHE STRING "Four-part numeric Windows version")

if(NOT RUSWITCHER_VERSION_NUMERIC MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+\\.[0-9]+$")
    message(FATAL_ERROR "RUSWITCHER_VERSION_NUMERIC must contain four numeric components")
endif()

string(REPLACE "." "," RUSWITCHER_VERSION_COMMA "${RUSWITCHER_VERSION_NUMERIC}")
if(RUSWITCHER_VERSION MATCHES "-")
    set(RUSWITCHER_FILE_FLAGS "VS_FF_PRERELEASE")
else()
    set(RUSWITCHER_FILE_FLAGS "0x0L")
endif()
set(RUSWITCHER_ICON_PATH "${CMAKE_CURRENT_SOURCE_DIR}/../src/RuSwitcher.Win/Assets/RuSwitcher.ico")
configure_file(src/resources.rc.in generated/resources.rc @ONLY)

add_executable(RuSwitcherNative WIN32
    src/main.cpp
    src/engine.cpp
    src/conversion_core.cpp
    src/editor.cpp
    src/text_rules.cpp
    src/diagnostics.cpp
    src/input_safety.cpp
    src/settings.cpp
    src/localization.cpp
    src/preferences.cpp
    src/tray.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/generated/resources.rc
)

target_compile_features(RuSwitcherNative PRIVATE cxx_std_20)
target_compile_definitions(RuSwitcherNative PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(RuSwitcherNative PRIVATE user32 shell32 advapi32 ole32 oleaut32 normaliz uiautomationcore)

if(MSVC)
    target_compile_options(RuSwitcherNative PRIVATE /O1 /Os /GL /Gy /Gw /utf-8 /permissive- /W4)
    target_link_options(RuSwitcherNative PRIVATE /LTCG /OPT:REF /OPT:ICF /INCREMENTAL:NO)
endif()

set_target_properties(RuSwitcherNative PROPERTIES
    OUTPUT_NAME RuSwitcher
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
)

include(CTest)
if(BUILD_TESTING)
    add_executable(RuSwitcherCoreTests tests/conversion_core_tests.cpp src/conversion_core.cpp src/text_rules.cpp)
    target_link_libraries(RuSwitcherCoreTests PRIVATE normaliz ole32)
    if(MSVC)
        target_compile_options(RuSwitcherCoreTests PRIVATE /utf-8)
    endif()
    target_compile_features(RuSwitcherCoreTests PRIVATE cxx_std_20)
    target_compile_definitions(RuSwitcherCoreTests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
    add_test(NAME conversion_core COMMAND RuSwitcherCoreTests)
    add_test(NAME english_russian COMMAND RuSwitcherCoreTests pair)
    add_test(NAME english_greek COMMAND RuSwitcherCoreTests greek)
    set_tests_properties(english_russian english_greek PROPERTIES SKIP_RETURN_CODE 77)
    add_executable(RuSwitcherEditorTests tests/editor_tests.cpp src/editor.cpp src/input_safety.cpp
                   src/conversion_core.cpp src/text_rules.cpp src/diagnostics.cpp)
    target_compile_features(RuSwitcherEditorTests PRIVATE cxx_std_20)
    target_compile_definitions(RuSwitcherEditorTests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_link_libraries(RuSwitcherEditorTests PRIVATE user32 ole32 oleaut32 normaliz uiautomationcore)
    if(MSVC)
        target_compile_options(RuSwitcherEditorTests PRIVATE /utf-8 /W4)
    endif()
    add_test(NAME native_editors COMMAND RuSwitcherEditorTests)
    add_executable(RuSwitcherSettingsTests tests/settings_tests.cpp src/text_rules.cpp src/conversion_core.cpp
                   src/localization.cpp src/preferences.cpp
                   ${CMAKE_CURRENT_BINARY_DIR}/generated/resources.rc)
    target_compile_features(RuSwitcherSettingsTests PRIVATE cxx_std_20)
    target_compile_definitions(RuSwitcherSettingsTests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_link_libraries(RuSwitcherSettingsTests PRIVATE user32 gdi32 ole32 normaliz)
    if(MSVC)
        target_compile_options(RuSwitcherSettingsTests PRIVATE /utf-8 /W4)
    endif()
    add_test(NAME settings_roundtrip COMMAND RuSwitcherSettingsTests)
    add_executable(RuSwitcherSafetyHarness WIN32 tests/manual_safety_harness.cpp)
    target_compile_features(RuSwitcherSafetyHarness PRIVATE cxx_std_20)
    target_compile_definitions(RuSwitcherSafetyHarness PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
endif()
