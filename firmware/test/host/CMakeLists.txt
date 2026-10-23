# Host-side tests: firmware code that has no hardware dependency, built and run on a laptop.
#   cmake -S firmware/test/host -B firmware/test/host/build && cmake --build firmware/test/host/build
#   ctest --test-dir firmware/test/host/build --output-on-failure
# (`uv run pytest` does the same through tests/firmware/test_host.py.)
cmake_minimum_required(VERSION 3.22)
project(hermes_host_tests CXX)

set(CMAKE_CXX_STANDARD 17)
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
  test_clock.cpp
  test_packet.cpp
  ${MAIN}/clock.cpp
  ${MAIN}/packet.cpp)
target_include_directories(host_tests PRIVATE ${MAIN})
target_compile_options(host_tests PRIVATE -Wall -Wextra -Werror)
target_compile_definitions(host_tests PRIVATE GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../../messaging/golden")
target_link_libraries(host_tests PRIVATE GTest::gtest_main nlohmann_json::nlohmann_json)

enable_testing()
include(GoogleTest)
gtest_discover_tests(host_tests)
