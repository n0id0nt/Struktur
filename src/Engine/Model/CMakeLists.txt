# StrukturModelData - reads glTF binary (.glb) models into plain vertex and index arrays, and poses skeletons (ozz).
# Free of SDL, bgfx and the engine's file system, so a game's unit tests build it on their own. The model3d library
# (ModelCache) draws with it.
cmake_minimum_required(VERSION 3.15)

get_filename_component(STRUKTUR_REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)

# ozz-animation (MIT, third_party): the skeleton runtime and the offline skeleton builder, without its tools, samples
# or tests. Its static runtime must match the engine's (ozz_build_msvc_rt_dll OFF).
if(NOT TARGET ozz_animation)
    set(ozz_build_tools OFF CACHE BOOL "" FORCE)
    set(ozz_build_fbx OFF CACHE BOOL "" FORCE)
    set(ozz_build_gltf OFF CACHE BOOL "" FORCE)
    set(ozz_build_data OFF CACHE BOOL "" FORCE)
    set(ozz_build_samples OFF CACHE BOOL "" FORCE)
    set(ozz_build_howtos OFF CACHE BOOL "" FORCE)
    set(ozz_build_tests OFF CACHE BOOL "" FORCE)
    set(ozz_build_postfix OFF CACHE BOOL "" FORCE)
    set(ozz_build_msvc_rt_dll OFF CACHE BOOL "" FORCE)
    if(EMSCRIPTEN)
        set(ozz_build_simd_ref ON CACHE BOOL "" FORCE)  # no wasm SIMD requirement
    endif()
    add_subdirectory(${STRUKTUR_REPO_ROOT}/third_party/ozz-animation ${CMAKE_CURRENT_BINARY_DIR}/ozz EXCLUDE_FROM_ALL)
endif()

add_library(StrukturModelData STATIC
    ${CMAKE_CURRENT_SOURCE_DIR}/ModelData.h
    ${CMAKE_CURRENT_SOURCE_DIR}/ModelLoader.h
    ${CMAKE_CURRENT_SOURCE_DIR}/ModelLoader.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Skeleton.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Skeleton.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/CgltfImpl.cpp
)
target_include_directories(StrukturModelData
    PUBLIC ${STRUKTUR_REPO_ROOT}/src ${STRUKTUR_REPO_ROOT}/third_party/glm
    PRIVATE ${STRUKTUR_REPO_ROOT}/third_party/cgltf)
target_link_libraries(StrukturModelData PRIVATE ozz_animation_offline ozz_animation ozz_base)
target_compile_features(StrukturModelData PUBLIC cxx_std_20)
