# The gameplay library's unit tests (the library itself is built by cmake/StrukturLibraries.cmake, like the other engine
# libraries). Its core is free of SDL, bgfx and Wren: it needs only StrukturNet and EnTT. The Wren behaviours and
# selectors have a second test program, which adds the Wren VM. Both build on their own:
#   cmake -S src/Engine/Gameplay -B build-gameplay
cmake_minimum_required(VERSION 3.15)
project(StrukturGameplayTests C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

get_filename_component(STRUKTUR_REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
set(ENTT_INCLUDE_DIR ${STRUKTUR_REPO_ROOT}/third_party/entt/src)
if(NOT EXISTS ${ENTT_INCLUDE_DIR}/entt/entt.hpp)
    message(FATAL_ERROR "EnTT not found at ${ENTT_INCLUDE_DIR}: fetch the engine's third_party submodules")
endif()

add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../Jobs ${CMAKE_BINARY_DIR}/Jobs)
set(STRUKTUR_NET_BUILD_TESTS OFF)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../Net ${CMAKE_BINARY_DIR}/Net)

include(FetchContent)
# doctest (MIT) - the same pinned release tarball and hash as the other engine tests.
FetchContent_Declare(doctest
    URL https://github.com/doctest/doctest/archive/refs/tags/v2.4.12.tar.gz
    URL_HASH SHA256=73381c7aa4dee704bd935609668cf41880ea7f19fa0504a200e13b74999c2d70
    SOURCE_SUBDIR header-only-not-a-cmake-dir
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(doctest)

# The library's own sources, compiled straight into the test program.
add_executable(StrukturGameplayTests
    Tests/TestMain.cpp
    Tests/AbilityTests.cpp
    Tests/BehaviourTests.cpp
    Tests/RequestTests.cpp
    Tests/SelectorTests.cpp
    Tests/BlackboardTests.cpp
    Tests/MontageTests.cpp
    Tests/ScriptCheckTests.cpp
    Controller.h            Controller.cpp
    GameplayTypes.h
    GameplayComponents.h
    GameplayRequests.h
    GameplayKnowledge.h
    Ability.h               Ability.cpp
    Behaviour.h             Behaviour.cpp
    RequestRouter.h         RequestRouter.cpp
    GameplayHandlers.cpp
    Selector.h              Selector.cpp
    Blackboard.h            Blackboard.cpp
    Montage.h               Montage.cpp
    ScriptValues.h          ScriptValues.cpp
    ScriptCheck.h           ScriptCheck.cpp
    ../Net/Ecs/NetRoles.h   ../Net/Ecs/NetRoles.cpp
)
target_include_directories(StrukturGameplayTests PRIVATE ${doctest_SOURCE_DIR}/doctest)
target_include_directories(StrukturGameplayTests SYSTEM PRIVATE ${ENTT_INCLUDE_DIR})
target_link_libraries(StrukturGameplayTests PRIVATE StrukturNet StrukturJobs)
if(MSVC)
    target_compile_options(StrukturGameplayTests PRIVATE /W4)
endif()

# The Wren VM, as the engine builds it (without its own modules, which these tests don't import).
set(WREN_DIR ${STRUKTUR_REPO_ROOT}/third_party/wren/src)
if(NOT EXISTS ${WREN_DIR}/include/wren.hpp)
    message(FATAL_ERROR "Wren not found at ${WREN_DIR}: fetch the engine's third_party submodules")
endif()
file(GLOB WREN_SOURCES ${WREN_DIR}/vm/*.c ${WREN_DIR}/optional/*.c)
add_library(StrukturGameplayTestWren STATIC ${WREN_SOURCES})
target_include_directories(StrukturGameplayTestWren SYSTEM PUBLIC ${WREN_DIR}/include)
target_include_directories(StrukturGameplayTestWren PRIVATE ${WREN_DIR}/vm ${WREN_DIR}/optional)
if(WIN32)
    target_compile_definitions(StrukturGameplayTestWren PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

add_executable(StrukturGameplayScriptTests
    Tests/TestMain.cpp
    Tests/GameplayScriptTests.cpp
    Controller.cpp
    Ability.cpp
    Behaviour.cpp
    RequestRouter.cpp
    GameplayHandlers.cpp
    Selector.cpp
    ScriptValues.cpp
    ScriptCheck.cpp
    GameplayScripts.h       GameplayScripts.cpp
    ../../WrenBindings/WrenGameplay.cpp
    ../Scripting/WrenCodeGenerator.cpp
    ../../Debug/Logger.cpp
    ../Net/Ecs/NetRoles.cpp
)
target_include_directories(StrukturGameplayScriptTests PRIVATE ${doctest_SOURCE_DIR}/doctest)
target_include_directories(StrukturGameplayScriptTests SYSTEM PRIVATE ${ENTT_INCLUDE_DIR})
target_link_libraries(StrukturGameplayScriptTests PRIVATE StrukturNet StrukturGameplayTestWren)

if(MSVC)
    target_compile_options(StrukturGameplayScriptTests PRIVATE /W4)
endif()

enable_testing()
add_test(NAME StrukturGameplayTests COMMAND StrukturGameplayTests)
add_test(NAME StrukturGameplayScriptTests COMMAND StrukturGameplayScriptTests)
