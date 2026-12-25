cmake_minimum_required(VERSION 3.24)
project(SearchWV LANGUAGES C CXX RC)

set(SWV_VERSION "0.1.0" CACHE STRING "Search WV release version")

if(NOT WIN32)
    message(FATAL_ERROR "Search WV requires Windows.")
endif()

if(NOT EXISTS "${WEBVIEW2_SDK_DIR}/build/native/include/WebView2.h")
    message(FATAL_ERROR "WebView2 SDK missing.")
endif()

if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/assets/search_wv.ico")
    message(FATAL_ERROR "Required search_wv.ico missing.")
endif()

# The normal build uses the bundled C search implementation. It has no
# generated search source or external search compiler dependency.
message(STATUS "Using the lightweight bundled C search provider implementation")
set(SEARCHWV_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/src")

add_executable(SearchWV WIN32
    src/app.c
    src/webview2_adapter.cpp
    src/svg_icons.cpp
    src/accounts.cpp
    src/searchwv.rc
)

target_compile_definitions(SearchWV PRIVATE SWV_SEARCH_FALLBACK)

set_target_properties(SearchWV PROPERTIES OUTPUT_NAME "Search WV")

target_compile_features(SearchWV PRIVATE c_std_11 cxx_std_17)

target_compile_definitions(SearchWV PRIVATE
    UNICODE _UNICODE
    WINVER=0x0A00
    _WIN32_WINNT=0x0A00
    SWV_VERSION=L"${SWV_VERSION}"
)

target_include_directories(SearchWV PRIVATE
    "${SEARCHWV_SRC_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${WEBVIEW2_SDK_DIR}/build/native/include"
)

target_link_directories(SearchWV PRIVATE
    "${WEBVIEW2_SDK_DIR}/build/native/x64"
)

target_link_libraries(SearchWV PRIVATE
    WebView2LoaderStatic
    user32 gdi32 gdiplus
    ole32 oleaut32 uuid
    advapi32 shell32 shlwapi comctl32 urlmon
)

if(MSVC)
    target_compile_options(SearchWV PRIVATE
        "$<$<COMPILE_LANGUAGE:C,CXX>:/utf-8;/GL;/Gw;/GF;/Oy;/Gy;/Oi;/Ot>"
        "$<$<AND:$<COMPILE_LANGUAGE:C,CXX>,$<CONFIG:Release>>:/O2;/GL;/Gw;/GF;/Oy;/Gy;/Oi;/Ot>")
    target_link_options(SearchWV PRIVATE "$<$<CONFIG:Release>:/OPT:REF;/OPT:ICF;/INCREMENTAL:NO;/LTCG;/OPT:LBR>")
endif()

target_sources(SearchWV PRIVATE
    src/swv_downloads.cpp
    src/swv_vault_ui.cpp
    src/swv_menu.cpp
)

add_executable(SearchWV-Setup WIN32 src/swv_setup.cpp src/searchwv.rc)
set_target_properties(SearchWV-Setup PROPERTIES OUTPUT_NAME "Search WV Setup")

target_compile_features(SearchWV-Setup PRIVATE cxx_std_17)
target_compile_definitions(SearchWV-Setup PRIVATE UNICODE _UNICODE SWV_VERSION=L"${SWV_VERSION}")
target_link_libraries(SearchWV-Setup PRIVATE shell32 shlwapi advapi32 winhttp)

add_executable(SearchWV-Updater WIN32 src/swv_updater.cpp src/searchwv.rc)
set_target_properties(SearchWV-Updater PROPERTIES OUTPUT_NAME "Search WV Updater")

target_compile_features(SearchWV-Updater PRIVATE cxx_std_17)
target_compile_definitions(SearchWV-Updater PRIVATE UNICODE _UNICODE SWV_VERSION=L"${SWV_VERSION}")
target_link_libraries(SearchWV-Updater PRIVATE winhttp wintrust crypt32 bcrypt shell32 shlwapi advapi32)
