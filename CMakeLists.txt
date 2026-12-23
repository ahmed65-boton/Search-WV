cmake_minimum_required(VERSION 3.24)
project(SearchWV LANGUAGES C CXX RC)

if(NOT WIN32)
    message(FATAL_ERROR "Search WV requires Windows.")
endif()

if(NOT EXISTS "${WEBVIEW2_SDK_DIR}/build/native/include/WebView2.h")
    message(FATAL_ERROR "WebView2 SDK missing.")
endif()

if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/assets/search_wv.ico")
    message(FATAL_ERROR "Required search_wv.ico missing.")
endif()

if(GOOSE_COMPILER AND EXISTS "${GOOSE_COMPILER}")

set(GOOSE_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(GOOSE_C "${GOOSE_DIR}/goose_search.c")
set(GOOSE_H "${GOOSE_DIR}/goose_search.h")

add_custom_command(
    OUTPUT "${GOOSE_C}" "${GOOSE_H}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${GOOSE_DIR}"
    COMMAND "${GOOSE_COMPILER}" --standalone --header "${GOOSE_H}"
        -o "${GOOSE_C}" "${CMAKE_CURRENT_SOURCE_DIR}/src/goose/search.goose"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/goose/search.goose"
    VERBATIM
)

add_custom_target(GooseGenerated DEPENDS "${GOOSE_C}" "${GOOSE_H}")

else()
    message(STATUS "Using the bundled C search provider implementation")
    set(GOOSE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/src")
    add_custom_target(GooseGenerated)
endif()

add_executable(SearchWV WIN32
    src/app.c
    src/webview2_adapter.cpp
    src/svg_icons.cpp
    src/accounts.cpp
    src/searchwv.rc
    "${GOOSE_C}"
)

add_dependencies(SearchWV GooseGenerated)
if(NOT GOOSE_C)
    target_compile_definitions(SearchWV PRIVATE SWV_SEARCH_FALLBACK)
endif()

set_target_properties(SearchWV PROPERTIES OUTPUT_NAME "Search WV")

target_compile_features(SearchWV PRIVATE c_std_11 cxx_std_17)

target_compile_definitions(SearchWV PRIVATE
    UNICODE _UNICODE
    WINVER=0x0A00
    _WIN32_WINNT=0x0A00
)

target_include_directories(SearchWV PRIVATE
    "${GOOSE_DIR}"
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
    advapi32 shell32 shlwapi comctl32 version
)

if(MSVC)
    target_compile_options(SearchWV PRIVATE
        "$<$<COMPILE_LANGUAGE:C,CXX>:/utf-8>"
        "$<$<AND:$<COMPILE_LANGUAGE:C,CXX>,$<CONFIG:Release>>:/O2;/Gy;/Gw>")
    target_link_options(SearchWV PRIVATE "$<$<CONFIG:Release>:/OPT:REF;/OPT:ICF;/INCREMENTAL:NO>")
endif()

target_sources(SearchWV PRIVATE
    src/swv_downloads.cpp
    src/swv_vault_ui.cpp
    src/swv_menu.cpp
)

target_link_libraries(SearchWV PRIVATE
    urlmon
)
