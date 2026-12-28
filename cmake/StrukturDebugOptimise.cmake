# A Debug build with some of it optimised (STRUKTUR_DEBUG_OPTIMISE, see StrukturPlatform.cmake). The debug CRT, asserts and
# symbols stay. What goes, unless it is NONE: the standard library's checked iterators, which every library in a program
# has to agree on, and in the optimised code /RTC1's stack and uninitialised-variable checks.
# To step through one file of an ALL build, put #pragma optimize("", off) at its top.
if(STRUKTUR_DEBUG_OPTIMISE STREQUAL "NONE")
    return()
endif()
add_compile_definitions(_ITERATOR_DEBUG_LEVEL=0)

# /O2 can't be combined with the flags CMake gives every Debug target, so they come off here and go back on, target by
# target, once all the targets exist.
foreach(language IN ITEMS C CXX)
    foreach(flag IN ITEMS /Od /Ob0 /RTC1)
        string(REPLACE "${flag}" "" CMAKE_${language}_FLAGS_DEBUG "${CMAKE_${language}_FLAGS_DEBUG}")
    endforeach()
endforeach()

# Files a game spends its frame in, optimised along with the third-party code. Call it from the directory that declares
# `target`. The whole target loses /RTC1 (it can't be on for some files and /O2 for others); its other files stay
# unoptimised.
function(struktur_debug_hot_sources target)
    if(STRUKTUR_DEBUG_OPTIMISE STREQUAL "DEPENDENCIES")
        set_property(SOURCE ${ARGN} APPEND PROPERTY COMPILE_OPTIONS /O2 /Ob2)
        set_property(TARGET ${target} PROPERTY STRUKTUR_DEBUG_HOT TRUE)
    endif()
endfunction()

# Sets every compiled target in `directory` and under it.
function(_struktur_set_debug_optimisation directory)
    get_property(subdirectories DIRECTORY "${directory}" PROPERTY SUBDIRECTORIES)
    foreach(subdirectory IN LISTS subdirectories)
        _struktur_set_debug_optimisation("${subdirectory}")
    endforeach()
    get_property(targets DIRECTORY "${directory}" PROPERTY BUILDSYSTEM_TARGETS)
    foreach(target IN LISTS targets)
        get_target_property(type ${target} TYPE)
        if(type STREQUAL "UTILITY" OR type STREQUAL "INTERFACE_LIBRARY")
            continue()
        endif()
        get_target_property(source_directory ${target} SOURCE_DIR)
        get_target_property(sources ${target} SOURCES)
        # Third-party code is what lives under third_party\ (wren, imgui and the like are declared by the engine itself).
        if(STRUKTUR_DEBUG_OPTIMISE STREQUAL "ALL" OR source_directory MATCHES "/third_party(/|$)" OR sources MATCHES "/third_party/")
            target_compile_options(${target} PRIVATE /O2 /Ob2)
        else()
            target_compile_options(${target} PRIVATE /Od /Ob0)
            get_target_property(hot ${target} STRUKTUR_DEBUG_HOT)
            if(NOT hot)
                target_compile_options(${target} PRIVATE /RTC1)
            endif()
        endif()
    endforeach()
endfunction()
cmake_language(DEFER DIRECTORY ${CMAKE_SOURCE_DIR} CALL _struktur_set_debug_optimisation "${CMAKE_SOURCE_DIR}")
