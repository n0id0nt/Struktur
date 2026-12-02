# StrukturNet - the engine-free core of networking and shared state (docs/networking/PLAN.md in a game that has one):
# ids, net modes, knowledge classes, serialisation, requests and predicted state today; replication and the transport
# interface as the plan lands.
#
# Deliberately free of SDL, bgfx, Wren and EnTT so the unit tests build on their own. Can be configured standalone
# (cmake -S src/Engine/Net) for a fast test loop, or pulled in by the root CMakeLists via add_subdirectory(). The
# gameplay and net engine libraries (cmake/StrukturLibraries.cmake) sit on top of it.
cmake_minimum_required(VERSION 3.15)

if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    project(StrukturNet CXX)
    set(CMAKE_CXX_STANDARD 20)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_CXX_EXTENSIONS OFF)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
        set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
    set(STRUKTUR_NET_STANDALONE TRUE)
    option(STRUKTUR_NET_BUILD_TESTS "Build the StrukturNet unit tests" ON)
else()
    set(STRUKTUR_NET_STANDALONE FALSE)
endif()

# Repo root - includes are written repo-style ("Engine/Net/Core/NetTypes.h").
get_filename_component(STRUKTUR_REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)

set(NET_SOURCES
    Core/NetTypes.h         Core/NetTypes.cpp
    Core/NetKnowledge.h     Core/NetKnowledge.cpp
    Core/NetRoles.h
    Core/NetSerialise.h
    Core/NetRequests.h      Core/NetRequests.cpp
    Core/NetState.h
)

add_library(StrukturNet STATIC ${NET_SOURCES})
target_include_directories(StrukturNet PUBLIC ${STRUKTUR_REPO_ROOT}/src)
target_compile_features(StrukturNet PUBLIC cxx_std_20)
if(MSVC)
    target_compile_options(StrukturNet PRIVATE /W4)
endif()

if(STRUKTUR_NET_BUILD_TESTS)
    include(FetchContent)
    # doctest (MIT) - the same pinned release tarball and hash as StrukturFitness. Only the single header is used;
    # SOURCE_SUBDIR points at a folder with no CMakeLists so doctest's own project is never added to this build.
    FetchContent_Declare(doctest
        URL https://github.com/doctest/doctest/archive/refs/tags/v2.4.12.tar.gz
        URL_HASH SHA256=73381c7aa4dee704bd935609668cf41880ea7f19fa0504a200e13b74999c2d70
        SOURCE_SUBDIR header-only-not-a-cmake-dir
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(doctest)

    add_executable(StrukturNetTests
        Tests/TestMain.cpp
        Tests/NetTypesTests.cpp
        Tests/NetKnowledgeTests.cpp
        Tests/NetRolesTests.cpp
        Tests/NetSerialiseTests.cpp
        Tests/NetRequestsTests.cpp
        Tests/NetStateTests.cpp
    )
    target_include_directories(StrukturNetTests PRIVATE ${doctest_SOURCE_DIR}/doctest)
    target_link_libraries(StrukturNetTests PRIVATE StrukturNet)
    if(MSVC)
        target_compile_options(StrukturNetTests PRIVATE /W4)
    endif()

    enable_testing()
    add_test(NAME StrukturNetTests COMMAND StrukturNetTests)

    # The net library's EnTT parts (identities, roles, the knowledge table and its validator), compiled straight into
    # their own test program so StrukturNet itself stays free of EnTT.
    set(ENTT_INCLUDE_DIR ${STRUKTUR_REPO_ROOT}/third_party/entt/src)
    if(EXISTS ${ENTT_INCLUDE_DIR}/entt/entt.hpp)
        add_executable(StrukturNetEcsTests
            Tests/TestMain.cpp
            Tests/KnowledgeTableTests.cpp
            Tests/NetRolesEcsTests.cpp
            Ecs/KnowledgeTable.h    Ecs/KnowledgeTable.cpp
            Ecs/NetRoles.h          Ecs/NetRoles.cpp
        )
        target_include_directories(StrukturNetEcsTests PRIVATE ${doctest_SOURCE_DIR}/doctest)
        target_include_directories(StrukturNetEcsTests SYSTEM PRIVATE ${ENTT_INCLUDE_DIR})
        target_link_libraries(StrukturNetEcsTests PRIVATE StrukturNet)
        if(MSVC)
            target_compile_options(StrukturNetEcsTests PRIVATE /W4)
        endif()
        add_test(NAME StrukturNetEcsTests COMMAND StrukturNetEcsTests)
    else()
        message(STATUS "StrukturNet: EnTT not found at ${ENTT_INCLUDE_DIR}; StrukturNetEcsTests not built")
    endif()
endif()
