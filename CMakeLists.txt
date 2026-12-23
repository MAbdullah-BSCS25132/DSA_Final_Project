cmake_minimum_required(VERSION 3.16)
project(studyrag CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Debug)
endif()
add_compile_options(-Wall -Wextra)

# ON  = std-container stubs (development only, backend/ds_stub)
# OFF = our own hand-written structures (backend/ds). Final build must be OFF.
option(USE_STUB_DS "Use std-container stubs for shared data structures" ON)

set(SRAG_INCLUDES ${CMAKE_SOURCE_DIR}/shared ${CMAKE_SOURCE_DIR}/backend)
if(USE_STUB_DS)
  list(INSERT SRAG_INCLUDES 0 ${CMAKE_SOURCE_DIR}/backend/ds_stub)
endif()

add_library(ds INTERFACE)
target_include_directories(ds INTERFACE ${SRAG_INCLUDES})
if(USE_STUB_DS)
  target_compile_definitions(ds INTERFACE USE_STUB_DS=1)
endif()

# Person 1 (Fuzail)
add_library(engine STATIC backend/engine/engine_placeholder.cpp)
target_link_libraries(engine PUBLIC ds)

add_executable(engine_cli backend/engine/engine_cli.cpp)
target_link_libraries(engine_cli PRIVATE engine)

# Person 2 (Abdullah)
add_library(platform STATIC backend/platform/mock/MockKnowledgeEngine.cpp)
target_link_libraries(platform PUBLIC ds)

add_executable(studyrag_server backend/main.cpp)
target_link_libraries(studyrag_server PRIVATE platform engine)

# Tests
enable_testing()
add_executable(tests_engine tests/engine/test_main.cpp
  tests/common/test_binaryfile.cpp tests/common/test_shared_ds.cpp)
target_include_directories(tests_engine PRIVATE tests/common)
target_link_libraries(tests_engine PRIVATE ds engine)
add_test(NAME tests_engine COMMAND tests_engine)

add_executable(tests_platform tests/platform/test_main.cpp tests/platform/test_stack.cpp
  tests/common/test_binaryfile.cpp tests/common/test_shared_ds.cpp)
target_include_directories(tests_platform PRIVATE tests/common)
target_link_libraries(tests_platform PRIVATE ds platform)
add_test(NAME tests_platform COMMAND tests_platform)

# Real (hand-written) Stack, always tested directly, whatever USE_STUB_DS is.
add_executable(tests_stack_real tests/platform/test_stack_main.cpp tests/platform/test_stack.cpp)
target_include_directories(tests_stack_real PRIVATE tests/common ${CMAKE_SOURCE_DIR}/backend)
add_test(NAME tests_stack_real COMMAND tests_stack_real)
