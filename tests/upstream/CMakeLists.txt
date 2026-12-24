cmake_minimum_required(VERSION 3.18)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(sm_upstream LANGUAGES C CXX)
    enable_testing()
    include(../../cmake/Dependencies.cmake)
endif()
add_executable(sm_reset_test reset.cpp)
target_compile_features(sm_reset_test PRIVATE cxx_std_17)
add_executable(sm_bs2b_test bs2b.c)
foreach(test IN ITEMS sm_reset_test sm_bs2b_test)
    target_link_libraries(${test} PRIVATE sm_deps)
    add_test(NAME ${test} COMMAND ${test})
endforeach()

# Reverb cache regression: one program, built against the staged header and
# against a copy with patches/basics-cache.patch reverted.
set(uncached "${CMAKE_CURRENT_BINARY_DIR}/reverb-uncached")
file(REMOVE_RECURSE "${uncached}")
file(COPY "${_sm_stage}/basics/include" DESTINATION "${uncached}/basics")
execute_process(COMMAND "${SM_PATCH_EXECUTABLE}" -R -f -F 0 -p1
    -i "${_sm_root}/patches/basics-cache.patch"
    WORKING_DIRECTORY "${uncached}" RESULT_VARIABLE status)
if(NOT status STREQUAL "0")
    message(FATAL_ERROR "Cannot reverse basics-cache.patch: ${status}")
endif()
# Not linked to sm_deps: its include path would offer the cached header to both.
set(basics_cached "${_sm_stage}/basics/include")
set(basics_uncached "${uncached}/basics/include")
foreach(variant IN ITEMS cached uncached)
    set(target sm_reverb_${variant})
    add_executable(${target} reverb_cache.cpp)
    target_compile_features(${target} PRIVATE cxx_std_17)
    target_include_directories(${target} PRIVATE
        "${basics_${variant}}" "${_sm_stage}/dsp/include")
    if(MSVC)
        target_compile_options(${target} PRIVATE /fp:strict)
    else()
        target_compile_options(${target} PRIVATE -fno-fast-math -ffp-contract=off -fwrapv)
    endif()
endforeach()
add_test(NAME sm_reverb_cache_test COMMAND "${CMAKE_COMMAND}"
    "-DCACHED=$<TARGET_FILE:sm_reverb_cached>"
    "-DUNCACHED=$<TARGET_FILE:sm_reverb_uncached>"
    "-DOUT_DIR=${CMAKE_CURRENT_BINARY_DIR}"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/compare.cmake")
set_tests_properties(sm_reverb_cache_test PROPERTIES TIMEOUT 180)
