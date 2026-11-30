cmake_minimum_required(VERSION 3.22.1)
project(tacz_camera LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CARAMEL_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../CaramelClient" CACHE PATH "CaramelClient root")

add_library(tacz_camera SHARED
    src/main.cpp
)

target_include_directories(tacz_camera PRIVATE
    ${CARAMEL_ROOT}/app/src/main/cpp/sweetloader/include
    ${CARAMEL_ROOT}/third_party/nlohmann_json/include
)

find_library(log-lib log)
find_library(gles-lib GLESv3)

target_link_libraries(tacz_camera PRIVATE
    ${log-lib}
    ${gles-lib}
)
