# Host-side tests: firmware code that has no hardware dependency, built and run on a laptop.
#   cmake -S firmware/test/host -B firmware/test/host/build && cmake --build firmware/test/host/build
#   ctest --test-dir firmware/test/host/build --output-on-failure
# (`uv run pytest` does the same through tests/firmware/test_host.py.)
cmake_minimum_required(VERSION 3.22)
project(hermes_host_tests CXX)

set(CMAKE_CXX_STANDARD 17)
# Optimized like the firmware (-O2), so the tests see what optimization does to the code, e.g. fused
# multiply-add, which only appears at -O1 and above.
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(googletest
  URL https://github.com/google/googletest/archive/refs/tags/v1.17.0.tar.gz
  URL_HASH SHA256=65fab701d9829d38cb77c14acdc431d2108bfdbf8979e40eb8ae567edf10b27c
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
# JSON reader for the golden files (tests only; the firmware never parses JSON).
FetchContent_Declare(json
  URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
  URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(googletest json)

set(MAIN ${CMAKE_CURRENT_SOURCE_DIR}/../../main)

add_executable(host_tests
  test_can_source.cpp
  test_clock.cpp
  test_link.cpp
  test_packet.cpp
  test_packetizer.cpp
  test_sim_can_source.cpp
  test_stream.cpp
  test_translator.cpp
  ${MAIN}/clock.cpp
  ${MAIN}/link_loopback.cpp
  ${MAIN}/link_udp.cpp
  ${MAIN}/packet.cpp
  ${MAIN}/packetizer.cpp
  ${MAIN}/stream.cpp
  ${MAIN}/sources/can_source.cpp
  ${MAIN}/sources/sim_can_source.cpp
  ${MAIN}/translator.cpp)
target_include_directories(host_tests PRIVATE ${MAIN})
# -ffp-contract=off: no fused multiply-add, so `raw * scale + offset` rounds like Python (and the ESP32 build).
target_compile_options(host_tests PRIVATE -Wall -Wextra -Werror -ffp-contract=off)
target_compile_definitions(host_tests PRIVATE GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../../messaging/golden")
target_link_libraries(host_tests PRIVATE GTest::gtest_main nlohmann_json::nlohmann_json)

enable_testing()
include(GoogleTest)
gtest_discover_tests(host_tests PROPERTIES TIMEOUT 30)  # a hung test fails instead of blocking
