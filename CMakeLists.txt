cmake_minimum_required(VERSION 3.15)
project(LogDeltaFPSI LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type")

find_package(OpenMP REQUIRED)
find_package(Threads REQUIRED)

set(OPENSSL_ROOT_DIR /usr/local/openssl)
set(OPENSSL_CRYPTO_LIBRARY /usr/local/openssl/lib64/libcrypto.a)
set(OPENSSL_SSL_LIBRARY /usr/local/openssl/lib64/libssl.a)
find_package(OpenSSL REQUIRED)

message(STATUS "OpenSSL include directory: ${OPENSSL_INCLUDE_DIR}")
message(STATUS "OpenSSL libraries: ${OPENSSL_LIBRARIES}")

find_package(volePSI REQUIRED HINTS "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/libvolepsi")

set(FPSI_SECUREJOIN_ROOT "${CMAKE_SOURCE_DIR}/../FPSI/thirdparty/out/install" CACHE PATH "FPSI secureJoin install root")
if(EXISTS "${FPSI_SECUREJOIN_ROOT}/lib/libsecureJoin.a")
    if(NOT TARGET visa::secureJoin)
        add_library(visa::secureJoin STATIC IMPORTED)
        set_target_properties(visa::secureJoin PROPERTIES
            IMPORTED_LOCATION "${FPSI_SECUREJOIN_ROOT}/lib/libsecureJoin.a"
            INTERFACE_INCLUDE_DIRECTORIES "${FPSI_SECUREJOIN_ROOT}/include;${FPSI_SECUREJOIN_ROOT}/include/secureJoin"
            INTERFACE_LINK_LIBRARIES "oc::libOTe"
            INTERFACE_COMPILE_OPTIONS "-std=c++20"
        )
    endif()
else()
    message(FATAL_ERROR "secureJoin is required for sOPRF. Expected ${FPSI_SECUREJOIN_ROOT}/lib/libsecureJoin.a")
endif()

add_library(log_delta_options INTERFACE)
target_compile_options(log_delta_options INTERFACE -w)
target_compile_definitions(log_delta_options INTERFACE
    LOG_DELTA_PS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/ps"
)
target_include_directories(log_delta_options INTERFACE
    ${OPENSSL_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(log_delta_options INTERFACE
    visa::volePSI
    ${OPENSSL_LIBRARIES}
    OpenMP::OpenMP_CXX
    Threads::Threads
    ${CMAKE_DL_LIBS}
)

include(cmake/LogDeltaTargets.cmake)
