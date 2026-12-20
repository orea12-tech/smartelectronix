cmake_minimum_required(VERSION 3.22)
project(supatrigga_core LANGUAGES CXX)

# Header-only core (no JUCE). The JUCE plugin should link/include this, not duplicate it.
add_library(supatrigga_core INTERFACE)
target_include_directories(supatrigga_core INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(supatrigga_core INTERFACE cxx_std_17)

enable_testing()
add_executable(test_core tests/test_core.cpp)
target_link_libraries(test_core PRIVATE supatrigga_core)
if(NOT MSVC)
  target_compile_options(test_core PRIVATE -Wall -Wextra)
endif()
add_test(NAME core COMMAND test_core)
