cmake_minimum_required(VERSION 3.16)
project(DaviFilmOFX VERSION 1.4.2 LANGUAGES CXX)

# OpenFX 1.5 (Metal render support for DaVinci Resolve on macOS); C++14
set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

# ---- OpenFX SDK ---------------------------------------------------------------
set(OFX_SDK_DIR "" CACHE PATH "Path to an OpenFX SDK checkout (downloaded automatically when empty)")
if(NOT OFX_SDK_DIR)
  include(FetchContent)
  FetchContent_Declare(openfx
    GIT_REPOSITORY https://github.com/AcademySoftwareFoundation/openfx.git
    GIT_TAG OFX_Release_1.5.1
    GIT_SHALLOW TRUE)
  FetchContent_GetProperties(openfx)
  if(NOT openfx_POPULATED)
    FetchContent_Populate(openfx)
  endif()
  set(OFX_SDK_DIR ${openfx_SOURCE_DIR})
endif()

set(OFX_SUPPORT_SRC
  ${OFX_SDK_DIR}/Support/Library/ofxsCore.cpp
  ${OFX_SDK_DIR}/Support/Library/ofxsImageEffect.cpp
  ${OFX_SDK_DIR}/Support/Library/ofxsInteract.cpp
  ${OFX_SDK_DIR}/Support/Library/ofxsLog.cpp
  ${OFX_SDK_DIR}/Support/Library/ofxsMultiThread.cpp
  ${OFX_SDK_DIR}/Support/Library/ofxsParams.cpp
  ${OFX_SDK_DIR}/Support/Library/ofxsProperty.cpp
  ${OFX_SDK_DIR}/Support/Library/ofxsPropertyValidation.cpp)

# ---- generate the node classes from the DCTL sources ----------------------------
set(DCTL_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../dctl/DaviFilm)
file(GLOB DCTL_FILES ${DCTL_DIR}/*.dctl ${DCTL_DIR}/*.h)
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
  set(GEN_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)
  add_custom_command(
    OUTPUT ${GEN_DIR}/df_nodes.inc
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/../tools/gen_ofx_nodes.py ${DCTL_DIR} ${GEN_DIR}/df_nodes.inc
    DEPENDS ${DCTL_FILES} ${CMAKE_CURRENT_SOURCE_DIR}/../tools/gen_ofx_nodes.py
    COMMENT "Generating OFX nodes from DCTL")
  set(GEN_SRC ${GEN_DIR}/df_nodes.inc)
else()
  message(STATUS "Python3 not found - using the pre-generated ofx/generated/df_nodes.inc")
  set(GEN_DIR ${CMAKE_CURRENT_SOURCE_DIR}/generated)
  set(GEN_SRC "")
endif()

# Metal (macOS): the GPU kernels are compiled at run time from df_gpu_kernels.h, embedded as text
set(DF_PLATFORM_SRC "")
if(APPLE)
  enable_language(OBJCXX)
  file(READ ${CMAKE_CURRENT_SOURCE_DIR}/src/df_gpu_kernels.h DF_MSL_TEXT)
  file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/msl/df_gpu_kernels_msl.inc
       "static const char* kDFMetalSource = R\"DFMSL(${DF_MSL_TEXT})DFMSL\";\n")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/df_gpu_kernels.h)
  set(DF_PLATFORM_SRC src/df_metal.mm)
  set_source_files_properties(src/df_metal.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
endif()

add_library(DaviFilm MODULE src/DaviFilmOFX.cpp src/DaviFilmAllInOne.cpp ${DF_PLATFORM_SRC} ${OFX_SUPPORT_SRC} ${GEN_SRC})
target_include_directories(DaviFilm PRIVATE
  ${GEN_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/src ${DCTL_DIR}
  ${OFX_SDK_DIR}/include ${OFX_SDK_DIR}/Support/include ${OFX_SDK_DIR}/Support/Library)
set_target_properties(DaviFilm PROPERTIES PREFIX "" SUFFIX ".ofx")
find_package(Threads REQUIRED)
target_link_libraries(DaviFilm PRIVATE Threads::Threads)
if(APPLE)
  target_include_directories(DaviFilm PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/msl)
  target_link_libraries(DaviFilm PRIVATE "-framework Metal" "-framework Foundation")
endif()

if(MSVC)
  set(DF_OPT_FLAGS /O2 /fp:fast)
  target_compile_options(DaviFilm PRIVATE ${DF_OPT_FLAGS} /W3 /wd4996 /wd4290)
  target_compile_definitions(DaviFilm PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
  set(OFX_ARCH Win64)
elseif(APPLE)
  set(DF_OPT_FLAGS -O3 -fno-trapping-math)   # (lets gcc vectorise loops with comparisons; results unchanged)
  target_compile_options(DaviFilm PRIVATE ${DF_OPT_FLAGS} -Wno-deprecated -Wno-dynamic-exception-spec)
  set(OFX_ARCH MacOS)
else()
  set(DF_OPT_FLAGS -O3 -fno-trapping-math)   # (lets gcc vectorise loops with comparisons; results unchanged)
  target_compile_options(DaviFilm PRIVATE ${DF_OPT_FLAGS} -fvisibility=hidden -Wno-deprecated)
  set(OFX_ARCH Linux-x86-64)
endif()

# render engine speed benchmark (no OFX host), built with the plug-in's own compiler flags
option(DF_BUILD_BENCH "Build the engine speed benchmark" OFF)
if(DF_BUILD_BENCH)
  add_executable(engine_bench ${CMAKE_CURRENT_SOURCE_DIR}/../tests/engine_bench.cpp)
  target_include_directories(engine_bench PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src ${DCTL_DIR})
  target_compile_options(engine_bench PRIVATE ${DF_OPT_FLAGS})
  if(MSVC)
    target_compile_definitions(engine_bench PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
  endif()
  target_link_libraries(engine_bench PRIVATE Threads::Threads)
  set_target_properties(engine_bench PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bench
                                                RUNTIME_OUTPUT_DIRECTORY_RELEASE ${CMAKE_BINARY_DIR}/bench)
  # GPU kernels vs the CPU engine (emulated on every OS, on the GPU with Metal on macOS)
  set(GPU_TEST_SRC ${CMAKE_CURRENT_SOURCE_DIR}/../tests/gpu_test.cpp)
  if(APPLE)
    list(APPEND GPU_TEST_SRC src/df_metal.mm)
  endif()
  add_executable(gpu_test ${GPU_TEST_SRC})
  target_include_directories(gpu_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src ${DCTL_DIR})
  target_compile_options(gpu_test PRIVATE ${DF_OPT_FLAGS})
  target_compile_definitions(gpu_test PRIVATE DF_LUT_GPU_EMU=1)
  if(MSVC)
    target_compile_definitions(gpu_test PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
  endif()
  target_link_libraries(gpu_test PRIVATE Threads::Threads)
  if(APPLE)
    target_compile_definitions(gpu_test PRIVATE DF_TEST_METAL=1)
    target_include_directories(gpu_test PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/msl)
    target_link_libraries(gpu_test PRIVATE "-framework Metal" "-framework Foundation")
  endif()
  set_target_properties(gpu_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bench
                                            RUNTIME_OUTPUT_DIRECTORY_RELEASE ${CMAKE_BINARY_DIR}/bench)
endif()

# ---- OFX bundle layout: DaviFilm.ofx.bundle/Contents/<arch>/DaviFilm.ofx ---------
set(BUNDLE_DIR ${CMAKE_BINARY_DIR}/bundle/DaviFilm.ofx.bundle)
set_target_properties(DaviFilm PROPERTIES
  LIBRARY_OUTPUT_DIRECTORY ${BUNDLE_DIR}/Contents/${OFX_ARCH}
  LIBRARY_OUTPUT_DIRECTORY_RELEASE ${BUNDLE_DIR}/Contents/${OFX_ARCH}
  LIBRARY_OUTPUT_DIRECTORY_DEBUG ${BUNDLE_DIR}/Contents/${OFX_ARCH}
  RUNTIME_OUTPUT_DIRECTORY ${BUNDLE_DIR}/Contents/${OFX_ARCH}
  RUNTIME_OUTPUT_DIRECTORY_RELEASE ${BUNDLE_DIR}/Contents/${OFX_ARCH})
if(APPLE)
  configure_file(${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in ${BUNDLE_DIR}/Contents/Info.plist @ONLY)
endif()

# default install location of OFX plug-ins on each OS
if(WIN32)
  set(OFX_INSTALL_DIR "C:/Program Files/Common Files/OFX/Plugins" CACHE PATH "")
elseif(APPLE)
  set(OFX_INSTALL_DIR "/Library/OFX/Plugins" CACHE PATH "")
else()
  set(OFX_INSTALL_DIR "/usr/OFX/Plugins" CACHE PATH "")
endif()
install(DIRECTORY ${BUNDLE_DIR} DESTINATION ${OFX_INSTALL_DIR} USE_SOURCE_PERMISSIONS)
