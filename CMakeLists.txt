cmake_minimum_required(VERSION 3.16)
project(CChat VERSION 1.0.0 DESCRIPTION "Multi-user terminal chat over TCP" LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

option(CHAT_BUILD_TESTS "Build the unit and end-to-end tests" ON)

# Strict C11 hides the POSIX functions we use (sockets, threads, flockfile);
# these definitions make them visible again.
add_compile_definitions($<$<COMPILE_LANGUAGE:C>:_POSIX_C_SOURCE=200809L>)
if(APPLE)
  # On macOS, _POSIX_C_SOURCE hides a few BSD extras the socket headers use.
  add_compile_definitions($<$<COMPILE_LANGUAGE:C>:_DARWIN_C_SOURCE>)
endif()

find_package(Threads REQUIRED)

# --- chatcore: the code shared by the server, the client and the tests ---
add_library(chatcore STATIC
  src/protocol.c
  src/client_list.c
  src/net.c
)
target_include_directories(chatcore PUBLIC ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(chatcore PUBLIC Threads::Threads)
target_compile_options(chatcore PRIVATE -Wall -Wextra -Wpedantic -Wshadow)

# --- programs ----------------------------------------------------------
add_executable(chat_server src/server.c)
target_link_libraries(chat_server PRIVATE chatcore)
target_compile_options(chat_server PRIVATE -Wall -Wextra -Wpedantic -Wshadow)

add_executable(chat_client src/client.c)
target_link_libraries(chat_client PRIVATE chatcore)
target_compile_options(chat_client PRIVATE -Wall -Wextra -Wpedantic -Wshadow)

# --- tests -------------------------------------------------------------
if(CHAT_BUILD_TESTS)
  enable_testing()

  # Prefer an installed GoogleTest (conda or Homebrew); download it otherwise.
  find_package(GTest CONFIG QUIET)
  if(NOT GTest_FOUND)
    include(FetchContent)
    FetchContent_Declare(googletest
      URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.tar.gz)
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)
  endif()

  add_executable(chat_tests
    tests/test_protocol.cpp
    tests/test_client_list.cpp
    tests/test_net.cpp
  )
  target_link_libraries(chat_tests PRIVATE chatcore GTest::gtest_main)

  include(GoogleTest)
  gtest_discover_tests(chat_tests)

  # End-to-end: real server, two real clients, messages and a file between them.
  add_test(NAME end_to_end
    COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tests/end_to_end.sh
            $<TARGET_FILE:chat_server> $<TARGET_FILE:chat_client>)
endif()
