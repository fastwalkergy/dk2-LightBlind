# Light Blind - Tactical Dazzle, a Door Kickers 2 plugin for the Modloader (dk2ml). The project name names the DLL, the
# mod folder tools\install.ps1 and tools\package.ps1 create, and the loader's config folder (GetConfigDir).
cmake_minimum_required(VERSION 3.20)
project(dk2_lightblind VERSION 4 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Static CRT: players need no VC++ redistributable. Build Release for the Workshop: Debug lays out std:: types
# differently from the game, and its CRT checks slow every frame.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Door Kickers 2 is 64-bit; configure with an x64 toolchain")
endif()

add_library(${PROJECT_NAME} SHARED
    src/Plugin.cpp
    src/game/Game.cpp
    src/gameplay/PositionalSound.cpp
    src/gameplay/blind/BlindEntry.cpp
    src/gameplay/blind/effect/BlindAlertBack.cpp
    src/gameplay/blind/effect/BlindEffectExecutor.cpp
    src/gameplay/blind/effect/BlindPanic.cpp
    src/gameplay/blind/effect/BlindRetreat.cpp
    src/gameplay/blind/effect/BlindSurrender.cpp
    src/gameplay/blind/effect/BlindSurrenderHold.cpp
    src/gameplay/blind/effect/BlindVoice.cpp
    src/gameplay/blind/rule/BlindRules.cpp
    src/gameplay/blind/runtime/BlindController.cpp
    src/gameplay/blind/runtime/BlindObservation.cpp
    src/gameplay/blind/state/BlindStateMachine.cpp
    src/gameplay/blind/state/BlindStateStore.cpp
    src/lasers/Engagement.cpp
    src/lasers/Guns.cpp
    src/lasers/Lasers.cpp
    src/lasers/LightDelay.cpp
    src/lasers/Lights.cpp
    src/lasers/StrobeHeat.cpp
    src/lasers/Units.cpp
    src/ui/MenuButton.cpp
    src/ui/UnitButton.cpp
    src/ui/Window.cpp
)
target_include_directories(${PROJECT_NAME} PRIVATE dk2ml src ${CMAKE_BINARY_DIR}/generated)
target_compile_definitions(${PROJECT_NAME} PRIVATE UNICODE _UNICODE NOMINMAX PLUGIN_VERSION="${PROJECT_VERSION}")
target_link_libraries(${PROJECT_NAME} PRIVATE user32)

# BuildTime.h (PLUGIN_BUILD_TIME), rewritten every build: __TIME__ would keep the time of the file's last compile
set(BUILD_TIME_HEADER ${CMAKE_BINARY_DIR}/generated/BuildTime.h)
add_custom_target(build_time ALL
    COMMAND ${CMAKE_COMMAND} -DOUT=${BUILD_TIME_HEADER} -P ${CMAKE_SOURCE_DIR}/cmake/BuildTime.cmake
    BYPRODUCTS ${BUILD_TIME_HEADER})
add_dependencies(${PROJECT_NAME} build_time)

add_executable(light_hit_tests tests/blind/LightHitTrackerTests.cpp)
target_include_directories(light_hit_tests PRIVATE src)

add_executable(blind_rules_tests tests/blind/BlindRulesTests.cpp src/gameplay/blind/rule/BlindRules.cpp)
target_include_directories(blind_rules_tests PRIVATE src)

add_executable(blind_state_machine_tests tests/blind/BlindStateMachineTests.cpp src/gameplay/blind/rule/BlindRules.cpp src/gameplay/blind/state/BlindStateMachine.cpp)
target_include_directories(blind_state_machine_tests PRIVATE src)
