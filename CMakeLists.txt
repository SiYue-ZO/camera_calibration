cmake_minimum_required(VERSION 3.16)
project(hik_camera_calibration VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
find_package(OpenCV 4 REQUIRED COMPONENTS core imgproc imgcodecs calib3d highgui)

option(HIK_ENABLE_CAMERA "Build USB camera acquisition using Hikrobot MVS" ON)
set(HIK_SDK_ROOT "/opt/MVS" CACHE PATH "Hikrobot SDK root containing include/ and lib/")

add_library(calibration_common src/common.cpp)
target_include_directories(calibration_common PUBLIC src ${OpenCV_INCLUDE_DIRS})
target_link_libraries(calibration_common PUBLIC ${OpenCV_LIBS})
target_compile_options(calibration_common PRIVATE -Wall -Wextra -Wpedantic)

add_executable(hik_calibration src/main.cpp)
set(HIK_PACKAGE_VERSION "${PROJECT_VERSION}" CACHE STRING "Version displayed by the executable")
target_compile_definitions(hik_calibration PRIVATE HIK_CALIBRATION_VERSION="${HIK_PACKAGE_VERSION}")
target_link_libraries(hik_calibration PRIVATE calibration_common)
target_compile_options(hik_calibration PRIVATE -Wall -Wextra -Wpedantic)

if(HIK_ENABLE_CAMERA)
  find_path(HIK_INCLUDE_DIR MvCameraControl.h
    HINTS "${HIK_SDK_ROOT}/include" NO_DEFAULT_PATH)
  if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$")
    set(HIK_LIB_SUFFIXES lib/aarch64 lib/arm64 lib)
  else()
    set(HIK_LIB_SUFFIXES lib/64 lib/amd64 lib/x86_64 lib)
  endif()
  find_library(HIK_LIBRARY MvCameraControl HINTS "${HIK_SDK_ROOT}"
    PATH_SUFFIXES ${HIK_LIB_SUFFIXES} NO_DEFAULT_PATH)
  if(NOT HIK_INCLUDE_DIR OR NOT HIK_LIBRARY)
    message(FATAL_ERROR
      "MVS SDK not found. Install the full Hikrobot MVS SDK and set -DHIK_SDK_ROOT=/opt/MVS, "
      "or use -DHIK_ENABLE_CAMERA=OFF for offline calibration.")
  endif()
  target_sources(hik_calibration PRIVATE src/hik_camera.cpp)
  target_include_directories(hik_calibration SYSTEM PRIVATE "${HIK_INCLUDE_DIR}")
  target_link_libraries(hik_calibration PRIVATE "${HIK_LIBRARY}")
  target_compile_definitions(hik_calibration PRIVATE HIK_ENABLE_CAMERA=1)
  get_filename_component(HIK_LIB_DIR "${HIK_LIBRARY}" DIRECTORY)
  set_target_properties(hik_calibration PROPERTIES BUILD_RPATH "${HIK_LIB_DIR}")
  message(STATUS "MVS library: ${HIK_LIBRARY}")
endif()

install(TARGETS hik_calibration RUNTIME DESTINATION bin)
install(PROGRAMS packaging/run.sh DESTINATION . RENAME hik_calibration)
install(PROGRAMS packaging/install-dependencies.sh DESTINATION .)
install(FILES config.json README.md THIRD_PARTY_NOTICES.md generate_board.py DESTINATION .)
install(DIRECTORY boards docs DESTINATION .)

include(CTest)
if(BUILD_TESTING)
  find_package(Python3 COMPONENTS Interpreter REQUIRED)
  add_executable(synthetic_data tests/synthetic_data.cpp)
  target_link_libraries(synthetic_data PRIVATE calibration_common)
  add_test(NAME offline_workflow COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_workflow.py"
    --binary "$<TARGET_FILE:hik_calibration>"
    --synthetic "$<TARGET_FILE:synthetic_data>"
    --source "${CMAKE_CURRENT_SOURCE_DIR}")
endif()
