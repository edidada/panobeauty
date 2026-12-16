cmake_minimum_required(VERSION 3.20)
project(panobeauty_consumer LANGUAGES CXX)

# Verifies that an installed panobeauty package can be consumed via
# find_package(panobeauty CONFIG REQUIRED) with the exported namespaced target.

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(panobeauty 1.0 CONFIG REQUIRED)

add_executable(panobeauty_consumer main.cpp)
target_link_libraries(panobeauty_consumer PRIVATE panobeauty::panobeauty)
target_compile_features(panobeauty_consumer PRIVATE cxx_std_17)