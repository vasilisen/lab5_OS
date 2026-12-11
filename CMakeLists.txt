cmake_minimum_required(VERSION 3.10)
project(Lab5 CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
foreach(cfg DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
  set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${cfg} ${CMAKE_BINARY_DIR}/bin)
endforeach()

find_package(Threads REQUIRED)

add_executable(Server Server.cpp common.h)
add_executable(Client Client.cpp common.h)
add_executable(vmbridge tools/vmbridge.cpp)

target_link_libraries(Server PRIVATE ws2_32 Threads::Threads)
target_link_libraries(Client PRIVATE ws2_32)
target_link_libraries(vmbridge PRIVATE Threads::Threads)
