
cmake_minimum_required(VERSION 3.16)
project(studyrag CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Debug)
endif()
add_compile_options(-Wall -Wextra)

find_package(Threads REQUIRED)

set(SRAG_INCLUDES ${CMAKE_SOURCE_DIR}/shared ${CMAKE_SOURCE_DIR}/backend)

add_library(ds INTERFACE)
target_include_directories(ds INTERFACE ${SRAG_INCLUDES})

# Person 1 (Fuzail)
add_library(engine STATIC backend/engine/Engine.cpp)
target_link_libraries(engine PUBLIC ds)

add_executable(engine_cli backend/engine/engine_cli.cpp)
target_link_libraries(engine_cli PRIVATE engine)

# Person 2 (Abdullah)
add_library(platform STATIC backend/platform/mock/MockKnowledgeEngine.cpp)
target_link_libraries(platform PUBLIC ds)

add_library(api STATIC backend/http/Api.cpp)
target_include_directories(api PUBLIC ${CMAKE_SOURCE_DIR}/third_party)
target_link_libraries(api PUBLIC ds Threads::Threads)

add_executable(studyrag_server backend/main.cpp)
target_link_libraries(studyrag_server PRIVATE api platform engine)

# Tests
enable_testing()
add_executable(tests_engine tests/engine/test_main.cpp
  tests/common/test_binaryfile.cpp tests/common/test_shared_ds.cpp)
target_include_directories(tests_engine PRIVATE tests/common)
target_link_libraries(tests_engine PRIVATE ds engine)
add_test(NAME tests_engine COMMAND tests_engine)

add_executable(tests_platform tests/platform/test_main.cpp tests/platform/test_stack.cpp
  tests/platform/test_mock_engine.cpp tests/platform/test_sha256.cpp tests/platform/test_auth.cpp
  tests/platform/test_config.cpp tests/platform/test_rooms.cpp tests/platform/test_docs.cpp
  tests/platform/test_ratelimiter.cpp tests/platform/test_answercache.cpp tests/platform/test_worker.cpp
  tests/platform/test_json.cpp tests/platform/test_quiz.cpp tests/platform/test_events.cpp tests/platform/test_leaderboard.cpp
  tests/common/test_binaryfile.cpp tests/common/test_shared_ds.cpp)
target_include_directories(tests_platform PRIVATE tests/common)
target_link_libraries(tests_platform PRIVATE ds platform Threads::Threads)
add_test(NAME tests_platform COMMAND tests_platform)

add_executable(test_real_engine tests/engine/test_engine.cpp)
target_link_libraries(test_real_engine PRIVATE engine)
add_test(NAME real_engine COMMAND test_real_engine WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
