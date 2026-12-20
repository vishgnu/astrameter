cmake_minimum_required(VERSION 3.20)
project(marstek_meter_host_tests CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

add_compile_options(-Wall -Wextra -Wpedantic -Werror)

include(FetchContent)
FetchContent_Declare(
  googletest
  URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.tar.gz
  URL_HASH SHA256=8ad598c73ad796e0d8280b082cebd82a630d73e73cd3c70057938a6501bba5d7
)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

# Repo root, two levels up from tests/components/marstek_meter.
get_filename_component(REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)

# The reader's protocol side and the ct002 frame codec it builds on. Built with
# AddressSanitizer: it parses datagrams off the network, so an out-of-bounds
# read on a corrupt reply is the bug worth catching.
add_executable(host_reader_test
  host_reader_test.cpp
  ${REPO_ROOT}/esphome/components/marstek_meter/reader.cpp
  ${REPO_ROOT}/esphome/components/ct002/protocol.cpp
)
target_include_directories(host_reader_test PRIVATE ${REPO_ROOT})
target_compile_options(host_reader_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(host_reader_test PRIVATE -fsanitize=address,undefined)
target_link_libraries(host_reader_test PRIVATE GTest::gtest_main)
