cmake_minimum_required(VERSION 3.24)
project(nbl VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_EXTENSIONS OFF)
option(NBL_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    add_compile_options(-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion
                        -fno-fast-math -ffp-contract=off)
    if(NBL_SANITIZERS)
        add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
        add_link_options(-fsanitize=address,undefined)
    endif()
else()
    message(FATAL_ERROR "The reference build requires Clang or GCC")
endif()

find_package(Threads REQUIRED)
set(NBL_SOURCES src/bandit.cpp src/rate.cpp src/n02.cpp src/n03.cpp src/campaign.cpp src/report.cpp
    src/search.cpp src/calibration.cpp src/state_file.cpp src/population_checkpoint.cpp src/pilot.cpp src/pilot_analysis.cpp
    src/pilot_cross.cpp)
set(NBL_BUILD_INPUTS CMakeLists.txt app/main.cpp ${NBL_SOURCES}
    include/nbl/bandit.hpp include/nbl/rate.hpp include/nbl/n02.hpp include/nbl/n03.hpp
    include/nbl/campaign.hpp include/nbl/calibration.hpp include/nbl/pilot.hpp
    src/search.hpp src/ordered_jobs.hpp src/run_files.hpp src/manifest.hpp src/random.hpp src/reset_detector.hpp
    src/state_file.hpp src/population_checkpoint.hpp src/pilot_analysis.hpp src/pilot_protocol.hpp)
set(NBL_BUILD_KEY
    "${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION} ${CMAKE_SYSTEM_NAME} ${CMAKE_SYSTEM_PROCESSOR} ${CMAKE_OSX_ARCHITECTURES} ${CMAKE_OSX_SYSROOT} ${CMAKE_OSX_DEPLOYMENT_TARGET} ${CMAKE_BUILD_TYPE} ${NBL_SANITIZERS} ${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_DEBUG} ${CMAKE_CXX_FLAGS_RELEASE} ${CMAKE_CXX_FLAGS_RELWITHDEBINFO} ${CMAKE_CXX_FLAGS_MINSIZEREL}")
foreach(input IN LISTS NBL_BUILD_INPUTS)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${input}")
    file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/${input}" digest)
    string(APPEND NBL_BUILD_KEY " ${digest}")
endforeach()
string(SHA256 NBL_BUILD_ID "${NBL_BUILD_KEY}")

add_library(nbl_core ${NBL_SOURCES})
target_compile_features(nbl_core PUBLIC cxx_std_20)
target_compile_definitions(nbl_core PRIVATE NBL_BUILD_ID="${NBL_BUILD_ID}")
target_include_directories(nbl_core PUBLIC include)
target_link_libraries(nbl_core PRIVATE Threads::Threads)

add_executable(nbl app/main.cpp)
target_link_libraries(nbl PRIVATE nbl_core)

include(CTest)
if(BUILD_TESTING)
    add_executable(nbl_fixtures tests/fixtures.cpp)
    target_link_libraries(nbl_fixtures PRIVATE nbl_core)
    target_include_directories(nbl_fixtures PRIVATE src)
    add_test(NAME nbl_fixtures COMMAND nbl_fixtures "${CMAKE_CURRENT_SOURCE_DIR}/configs/fixtures/E00.toml")
    add_test(NAME n03_paired_identity COMMAND nbl assay --suite n03)
    add_test(NAME e02_calibration_contract COMMAND nbl_fixtures --calibration)
    add_test(NAME e03_population_contract COMMAND nbl_fixtures --e03
        "${CMAKE_CURRENT_SOURCE_DIR}/configs/fixtures/E03-readiness.toml")
    add_test(NAME e03_analysis_contract COMMAND nbl_fixtures --e03-analysis
        "${CMAKE_CURRENT_SOURCE_DIR}/configs/fixtures/E03-pilot-smoke.toml")
endif()
