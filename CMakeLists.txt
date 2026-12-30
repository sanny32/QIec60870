cmake_minimum_required(VERSION 3.21)
project(QIec60870 LANGUAGES CXX)

option(QIEC60870_BUILD_101 "Build the serial module" ON)
option(QIEC60870_BUILD_104 "Build the TCP module" ON)

option(QIEC60870_BUILD_EXAMPLES "Build command-line examples" OFF)
option(QIEC60870_INSTALL "Install libraries, headers and CMake package" ${PROJECT_IS_TOP_LEVEL})

include(GNUInstallDirs)
find_package(Qt6 REQUIRED COMPONENTS Core)

function(qiec_module target)
    add_library(${target} STATIC ${ARGN})
    add_library(QIec60870::${target} ALIAS ${target})
    set_target_properties(${target} PROPERTIES AUTOMOC ON)
    target_compile_features(${target} PUBLIC cxx_std_17)
    target_include_directories(${target} PUBLIC
        "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>"
        "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
    target_link_libraries(${target} PUBLIC Qt6::Core)
endfunction()

add_subdirectory(src/core)
if(QIEC60870_BUILD_101)
    find_package(Qt6 REQUIRED COMPONENTS SerialPort)
    add_subdirectory(src/iec101)
endif()
if(QIEC60870_BUILD_104)
    find_package(Qt6 REQUIRED COMPONENTS Network)
    add_subdirectory(src/iec104)
endif()

if(QIEC60870_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()

if(QIEC60870_INSTALL)
    include(CMakePackageConfigHelpers)
    set(_package_dir "${CMAKE_INSTALL_LIBDIR}/cmake/QIec60870")
    set(QIEC_TRANSPORTS)
    foreach(module IN ITEMS QtIec60870Core QtIec101 QtIec104)
        if(TARGET ${module})
            if(NOT module STREQUAL "QtIec60870Core")
                list(APPEND QIEC_TRANSPORTS ${module})
            endif()
            install(TARGETS ${module} EXPORT ${module}Targets
                ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
            install(DIRECTORY "include/${module}" DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
                FILES_MATCHING PATTERN "*.h")
            install(EXPORT ${module}Targets NAMESPACE QIec60870:: DESTINATION "${_package_dir}")
        endif()
    endforeach()
    configure_package_config_file(cmake/QIec60870Config.cmake.in
        "${CMAKE_CURRENT_BINARY_DIR}/QIec60870Config.cmake" INSTALL_DESTINATION "${_package_dir}")
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/QIec60870Config.cmake" DESTINATION "${_package_dir}")
    install(FILES LICENSE DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/QIec60870")
endif()

if(PROJECT_IS_TOP_LEVEL)
    include(CTest)
    if(BUILD_TESTING)
        add_subdirectory(tests)
    endif()
endif()
