cmake_minimum_required(VERSION 3.20)
project(swv_engine CXX)

if(NOT WIN32)
    message(FATAL_ERROR "swv_engine currently targets Windows (Win32/GDI + MSVC SpiderMonkey archive).")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# The prebuilt SpiderMonkey static libraries use the release DLL C runtime; use
# the same runtime for every configuration so allocations can cross the boundary.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")

# ---------------------------------------------------------------------------
# Prebuilt SpiderMonkey host (Rust staticlib in js_host/)
# ---------------------------------------------------------------------------
set(MOZJS_ARCHIVE "${CMAKE_CURRENT_SOURCE_DIR}/third_party/mozjs-download/libmozjs-x86_64-pc-windows-msvc.tar.gz"
    CACHE FILEPATH "Path to libmozjs-x86_64-pc-windows-msvc.tar.gz")
if(NOT EXISTS "${MOZJS_ARCHIVE}")
    message(FATAL_ERROR "SpiderMonkey archive not found: ${MOZJS_ARCHIVE}. Set -DMOZJS_ARCHIVE=<path>.")
endif()

find_program(CARGO_EXECUTABLE cargo
    HINTS "$ENV{USERPROFILE}/.cargo/bin" "$ENV{CARGO_HOME}/bin"
    REQUIRED)
message(STATUS "cargo: ${CARGO_EXECUTABLE}")
message(STATUS "MOZJS_ARCHIVE: ${MOZJS_ARCHIVE}")

set(RUST_TARGET_DIR "${CMAKE_BINARY_DIR}/rust-target"
    CACHE PATH "Cargo target directory for the JS host staticlib")
set(JS_HOST_LIB "${RUST_TARGET_DIR}/release/swv_js_host.lib")
file(GLOB_RECURSE JS_HOST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/js_host/src/*.rs")

add_custom_command(
    OUTPUT "${JS_HOST_LIB}"
    COMMAND "${CMAKE_COMMAND}" -E env "MOZJS_ARCHIVE=${MOZJS_ARCHIVE}"
            "${CARGO_EXECUTABLE}" build --release --target-dir "${RUST_TARGET_DIR}"
            --manifest-path "${CMAKE_CURRENT_SOURCE_DIR}/js_host/Cargo.toml"
    DEPENDS ${JS_HOST_SOURCES} "${CMAKE_CURRENT_SOURCE_DIR}/js_host/Cargo.toml" "${MOZJS_ARCHIVE}"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/js_host"
    COMMENT "Building SpiderMonkey JS host (Rust staticlib)"
    VERBATIM)

add_custom_target(swv_js_host_build DEPENDS "${JS_HOST_LIB}")

add_library(swv_js_host STATIC IMPORTED GLOBAL)
set_target_properties(swv_js_host PROPERTIES IMPORTED_LOCATION "${JS_HOST_LIB}")
add_dependencies(swv_js_host swv_js_host_build)

# ---------------------------------------------------------------------------
# Engine static library
# ---------------------------------------------------------------------------
set(SWV_ENGINE_SOURCES
    src/util.cpp
    src/dom.cpp
    src/css_color.cpp
    src/css_selector.cpp
    src/css_parser.cpp
    src/css_props.cpp
    src/css_style.cpp
    src/html.cpp
    src/gdi_text.cpp
    src/layout.cpp
    src/paint.cpp
    src/net.cpp
    src/js_host.cpp
    src/engine.cpp
    src/c_api.cpp
)

add_library(swv_engine STATIC ${SWV_ENGINE_SOURCES})
target_include_directories(swv_engine
    PUBLIC
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
        "$<INSTALL_INTERFACE:include>")
target_include_directories(swv_engine PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_definitions(swv_engine PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS UNICODE _UNICODE)
target_compile_options(swv_engine PRIVATE
    /utf-8 /W3 /EHsc /MP /GF /Oi /Ot
    "$<$<CONFIG:Release>:/O2;/Ob2;/GL;/Gy;/Gw;/fp:fast;/favor:blend>")
target_link_libraries(swv_engine PUBLIC
    swv_js_host
    winhttp
    gdi32
    user32
    advapi32
    shell32
    ole32
    oleaut32
    uuid
    bcrypt
    ws2_32
    userenv
    dbghelp
    winmm
    version
    kernel32
    synchronization
    ntdll
)

# ---------------------------------------------------------------------------
# Demo application
# ---------------------------------------------------------------------------
add_executable(swv_engine_demo WIN32 demo/main.cpp)
target_compile_definitions(swv_engine_demo PRIVATE NOMINMAX UNICODE _UNICODE)
target_compile_options(swv_engine_demo PRIVATE /utf-8 /W3 /EHsc /O2 /Ob2 /GL /Gy /Gw)
target_link_libraries(swv_engine_demo PRIVATE swv_engine)
set_target_properties(swv_engine_demo PROPERTIES OUTPUT_NAME "SearchWV Engine Demo")
set_property(TARGET swv_engine_demo APPEND PROPERTY LINK_OPTIONS /LTCG)

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
enable_testing()
add_executable(swv_engine_tests tests/test_main.cpp)
target_include_directories(swv_engine_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_definitions(swv_engine_tests PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS UNICODE _UNICODE)
target_compile_options(swv_engine_tests PRIVATE /utf-8 /W3 /EHsc /O2 /Ob2 /GL /Gy /Gw)
target_link_libraries(swv_engine_tests PRIVATE swv_engine)
add_test(NAME swv_engine_tests COMMAND swv_engine_tests)

# Stable, agent-1-friendly integration exports. This does not add the engine to
# or modify the Search WV target: it only lets the browser opt into it later.
include(GNUInstallDirs)
install(TARGETS swv_engine swv_engine_demo swv_engine_tests
    EXPORT swv_engineTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT swv_engineTargets
    FILE swv_engineTargets.cmake
    NAMESPACE swv_engine::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/swv_engine)
include(CMakePackageConfigHelpers)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/swv_engineConfigVersion.cmake"
    VERSION 0.1.0 COMPATIBILITY SameMajorVersion)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/swv_engineConfig.cmake"
     "include(\"${CMAKE_CURRENT_LIST_DIR}/swv_engineTargets.cmake\")\n")
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/swv_engineConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/swv_engineConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/swv_engine)
