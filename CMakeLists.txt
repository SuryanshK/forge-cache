cmake_minimum_required(VERSION 3.16)
project(ForgeCache VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(forgecache_core
    src/store.cpp
    src/protocol.cpp
    src/persistence.cpp
    src/server.cpp
)
target_include_directories(forgecache_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(forgecache_core PRIVATE -Wall -Wextra -Wpedantic)

find_package(Threads REQUIRED)
target_link_libraries(forgecache_core PUBLIC Threads::Threads)

add_executable(forgecache src/main.cpp)
target_link_libraries(forgecache PRIVATE forgecache_core)

include(CTest)
if(BUILD_TESTING)
    add_executable(test_store tests/test_store.cpp)
    target_link_libraries(test_store PRIVATE forgecache_core)
    target_compile_options(test_store PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME forgecache_unit_tests COMMAND test_store)

    find_package(Python3 COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME forgecache_tcp_integration
                 COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/integration_test.py $<TARGET_FILE:forgecache>)
    endif()
endif()
