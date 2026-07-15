cmake_minimum_required(VERSION 3.15)
project(LogDeltaFPSI LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type")

find_package(OpenMP REQUIRED)
find_package(Threads REQUIRED)

find_package(volePSI REQUIRED HINTS "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/libvolepsi")

add_library(log_delta_options INTERFACE)
target_compile_options(log_delta_options INTERFACE -w)
target_compile_definitions(log_delta_options INTERFACE
    LOG_DELTA_PS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/ps"
)
target_include_directories(log_delta_options INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(log_delta_options INTERFACE
    visa::volePSI
    OpenMP::OpenMP_CXX
    Threads::Threads
    ${CMAKE_DL_LIBS}
)

include(cmake/LogDeltaTargets.cmake)
