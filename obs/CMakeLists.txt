cmake_minimum_required(VERSION 3.22)
project(BloodChat LANGUAGES CXX)
include(vendor/obs_dock/plugin.cmake)
blood_obs_plugin(BloodChat "dev.brendonovich.blood-chat" "Blood Chat" "${CMAKE_BINARY_DIR}"
                 RESOURCES "${CMAKE_BINARY_DIR}/assets")
target_compile_definitions(BloodChat PRIVATE DOCK_SMOKE)
target_include_directories(BloodChat PRIVATE "${CMAKE_SOURCE_DIR}")

add_executable(check_chat check.cpp)
target_include_directories(check_chat PRIVATE "${CMAKE_BINARY_DIR}" vendor/obs_dock)
target_compile_features(check_chat PRIVATE cxx_std_17)
target_compile_options(check_chat PRIVATE -UNDEBUG)
target_link_libraries(check_chat PRIVATE "${CMAKE_BINARY_DIR}/libdock.a" ${BLOOD_FRAMEWORKS})
