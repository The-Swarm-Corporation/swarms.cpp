cmake_minimum_required(VERSION 3.20)

project(swarms_cpp
  VERSION 0.1.0
  DESCRIPTION "A minimal C++ implementation of the swarms multi-agent framework"
  LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
  set(SWARMS_IS_TOP_LEVEL ON)
else()
  set(SWARMS_IS_TOP_LEVEL OFF)
endif()

option(SWARMS_BUILD_EXAMPLES "Build the examples" ${SWARMS_IS_TOP_LEVEL})
option(SWARMS_BUILD_TESTS "Build the unit tests" ${SWARMS_IS_TOP_LEVEL})
option(SWARMS_BUILD_BENCHMARKS "Build the benchmark harness" OFF)

find_package(CURL REQUIRED)
find_package(Threads REQUIRED)

add_library(swarms
  swarms/agent.cc
  swarms/concurrent_workflow.cc
  swarms/conversation.cc
  swarms/http.cc
  swarms/json.cc
  swarms/llm.cc
  swarms/mixture_of_agents.cc
  swarms/multi_agent_exec.cc
  swarms/providers.cc
  swarms/sequential_workflow.cc
  swarms/status.cc
  swarms/wire_format.cc
)
add_library(swarms::swarms ALIAS swarms)
target_include_directories(swarms PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
  $<INSTALL_INTERFACE:include>
)
target_link_libraries(swarms
  PUBLIC Threads::Threads
  PRIVATE CURL::libcurl
)
if(NOT MSVC)
  target_compile_options(swarms PRIVATE -Wall -Wextra -Wpedantic)
endif()

install(TARGETS swarms EXPORT swarms-targets)
install(DIRECTORY swarms/ DESTINATION include/swarms FILES_MATCHING PATTERN "*.h")

if(SWARMS_BUILD_EXAMPLES)
  foreach(example
      agent
      completion
      concurrent_workflow
      mixture_of_agents
      sequential_workflow
      tool_calling)
    add_executable(${example}_example examples/${example}.cc)
    target_link_libraries(${example}_example PRIVATE swarms::swarms)
  endforeach()
endif()

if(SWARMS_BUILD_BENCHMARKS)
  add_executable(swarms_benchmark benchmarks/swarms_benchmark.cc)
  target_link_libraries(swarms_benchmark PRIVATE swarms::swarms)
endif()

if(SWARMS_BUILD_TESTS)
  enable_testing()
  find_package(GTest QUIET)
  if(NOT GTest_FOUND)
    include(FetchContent)
    FetchContent_Declare(googletest
      URL https://github.com/google/googletest/archive/refs/tags/v1.18.0.tar.gz
      DOWNLOAD_EXTRACT_TIMESTAMP ON
    )
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)
  endif()
  include(GoogleTest)

  add_executable(swarms_test
    swarms/agent_test.cc
    swarms/conversation_test.cc
    swarms/json_test.cc
    swarms/llm_test.cc
    swarms/providers_test.cc
    swarms/wire_format_test.cc
    swarms/workflows_test.cc
  )
  target_link_libraries(swarms_test PRIVATE swarms::swarms GTest::gtest_main)
  gtest_discover_tests(swarms_test)
endif()
