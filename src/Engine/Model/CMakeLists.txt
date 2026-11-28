# StrukturModelData - reads glTF binary (.glb) models into plain vertex and index arrays. Free of SDL, bgfx and the
# engine's file system, so a game's unit tests build it on their own. The model3d library (ModelCache) draws with it.
cmake_minimum_required(VERSION 3.15)

get_filename_component(STRUKTUR_REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)

add_library(StrukturModelData STATIC
    ${CMAKE_CURRENT_SOURCE_DIR}/ModelData.h
    ${CMAKE_CURRENT_SOURCE_DIR}/ModelLoader.h
    ${CMAKE_CURRENT_SOURCE_DIR}/ModelLoader.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/CgltfImpl.cpp
)
target_include_directories(StrukturModelData
    PUBLIC ${STRUKTUR_REPO_ROOT}/src
    PRIVATE ${STRUKTUR_REPO_ROOT}/third_party/cgltf ${STRUKTUR_REPO_ROOT}/third_party/glm)
target_compile_features(StrukturModelData PUBLIC cxx_std_20)
