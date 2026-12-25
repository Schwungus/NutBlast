cmake_minimum_required(VERSION 3.28.0...4.2.0 FATAL_ERROR)

project(NutBlast
    VERSION 0.1.0
    LANGUAGES C CXX)

option(NUTBLAST_BUILD_EXAMPLES "Build example binaries?" ${PROJECT_IS_TOP_LEVEL})
option(NUTBLAST_BUILD_GODOT_MODULE "Build a Godot extension DLL?" ${PROJECT_IS_TOP_LEVEL})
option(NUTBLAST_DEV_LOCALHOST "Connect to ws://localhost:36900 by default? Useful for debugging the server" OFF)

if(NOT PROJECT_IS_TOP_LEVEL)
    set(NUTBLAST_BUILD_GODOT_MODULE OFF)
endif()

set(NB_BUILD_SHARED_LIBS_ORIGINAL_VALUE ${BUILD_SHARED_LIBS})
set(BUILD_SHARED_LIBS OFF)

if(PROJECT_IS_TOP_LEVEL AND EMSCRIPTEN)
    set(CMAKE_EXECUTABLE_SUFFIX ".html")
    set(PLATFORM Web CACHE INTERNAL "")
endif()

if(EMSCRIPTEN)
    add_compile_options(-matomics -mbulk-memory -fno-exceptions)
    add_link_options(-fno-exceptions)
endif()

if(NUTBLAST_BUILD_GODOT_MODULE)
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
endif()

include(FetchContent)

if(PROJECT_IS_TOP_LEVEL)
    set(FETCHCONTENT_QUIET OFF)
endif()

add_library(NutBlast
    ${CMAKE_CURRENT_SOURCE_DIR}/src/library/NutBlast.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/include/NutBlast.h)

target_compile_features(NutBlast PUBLIC cxx_std_23)

target_include_directories(NutBlast
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)

set_target_properties(NutBlast PROPERTIES
    COMPILE_WARNING_AS_ERROR ON
    CXX_SCAN_FOR_MODULES OFF)

if(NUTBLAST_DEV_LOCALHOST)
    target_compile_definitions(NutBlast PUBLIC NUTBLAST_DEV_LOCALHOST)
endif()

FetchContent_Declare(json
    URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
    OVERRIDE_FIND_PACKAGE
    EXCLUDE_FROM_ALL)

FetchContent_MakeAvailable(json)
list(APPEND NB_LIBS nlohmann_json)

set(USE_SYSTEM_JSON ON CACHE INTERNAL "")
set(USE_SYSTEM_SRTP OFF CACHE INTERNAL "")
set(USE_SYSTEM_JUICE OFF CACHE INTERNAL "")
set(USE_SYSTEM_PLOG OFF CACHE INTERNAL "")
set(USE_SYSTEM_USRSCTP OFF CACHE INTERNAL "")
set(NO_MEDIA ON CACHE INTERNAL "")
set(NO_EXAMPLES ON CACHE INTERNAL "")
set(NO_TESTS ON CACHE INTERNAL "")
set(USE_MBEDTLS ON CACHE INTERNAL "")
set(ENABLE_PROGRAMS OFF CACHE INTERNAL "")
set(ENABLE_TESTING OFF CACHE INTERNAL "")
set(INSTALL_DEPS_LIBS OFF CACHE INTERNAL "")
set(USE_STATIC_MBEDTLS_LIBRARY ON CACHE INTERNAL "")
set(DISABLE_CONSENT_FRESHNESS ON CACHE INTERNAL "")
set(DISABLE_PACKAGE_CONFIG_AND_INSTALL OFF CACHE INTERNAL "")

set(MBEDTLS_TARGET_PREFIX "" CACHE INTERNAL "")
set(MBEDTLS_USER_CONFIG_FILE ${CMAKE_CURRENT_SOURCE_DIR}/src/library/mbedtls.h CACHE INTERNAL "")

if(EMSCRIPTEN)
    FetchContent_Declare(datachannel-wasm
        #SOURCE_DIR /home/nonk/Sources/datachannel-wasm
        GIT_REPOSITORY https://github.com/nonk123/datachannel-wasm.git
        GIT_TAG 2bda43ff36c656299629ef53f69f86da59082cbf
        EXCLUDE_FROM_ALL)
    FetchContent_MakeAvailable(datachannel-wasm)

    list(APPEND NB_LIBS datachannel-wasm)

    set(MONKE ${CMAKE_CURRENT_SOURCE_DIR}/src/library/monke.js)
    set_target_properties(NutBlast PROPERTIES INTERFACE_LINK_DEPENDS ${MONKE})
    target_link_options(NutBlast PUBLIC "-lembind" "--pre-js ${MONKE}")
else()
    FetchContent_Declare(MbedTLS
        URL https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.8/mbedtls-3.6.8.tar.bz2
        URL_HASH SHA256=bc54b818e87f49c0b3281dd85d24adaede0e63b4e822e3fbd49c005a38b9595b
        EXCLUDE_FROM_ALL)
    FetchContent_MakeAvailable(MbedTLS)

    add_library(MbedTLS::MbedTLS ALIAS mbedtls)

    FetchContent_Declare(libdatachannel
        GIT_REPOSITORY https://github.com/paullouisageneau/libdatachannel.git
        GIT_TAG v0.24.9
        EXCLUDE_FROM_ALL)
    FetchContent_MakeAvailable(libdatachannel)

    list(APPEND NB_LIBS datachannel-static)
endif()

target_link_libraries(NutBlast PRIVATE ${NB_LIBS})

install(TARGETS NutBlast ${NB_LIBS}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    PUBLIC_HEADER DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

if(NUTBLAST_BUILD_EXAMPLES)
    FetchContent_Declare(raylib
        GIT_REPOSITORY https://github.com/raysan5/raylib.git
        GIT_TAG 6.2
        EXCLUDE_FROM_ALL)

    FetchContent_Declare(S_tructures
        GIT_REPOSITORY https://github.com/Schwungus/S_tructures.git
        GIT_TAG 7ca455a0e34544fde99dcac33ea69060c4ef32c8
        EXCLUDE_FROM_ALL)

    FetchContent_MakeAvailable(raylib S_tructures)

    add_executable(NutBlast-test ${CMAKE_CURRENT_SOURCE_DIR}/examples/NutBlast-test.c)
    target_link_libraries(NutBlast-test PRIVATE NutBlast raylib S_tructures)
    set_property(TARGET NutBlast-test PROPERTY COMPILE_WARNING_AS_ERROR ON)

    add_executable(NutBlast-lobbyist ${CMAKE_CURRENT_SOURCE_DIR}/examples/NutBlast-lobbyist.c)
    target_link_libraries(NutBlast-lobbyist PRIVATE NutBlast)
    set_property(TARGET NutBlast-lobbyist PROPERTY COMPILE_WARNING_AS_ERROR ON)

    if(EMSCRIPTEN)
        # raylib's `WindowShouldClose` crashes at runtime without asyncify
        target_link_options(NutBlast-test PRIVATE "-sASYNCIFY")
    endif()
endif()

if(NUTBLAST_BUILD_GODOT_MODULE)
    set(GODOTCPP_API_VERSION "4.5" CACHE INTERNAL "")

    if(WIN32)
        if(CMAKE_SIZEOF_VOID_P EQUAL 4)
            set(NB_GODOT_SUFFIX win32)
        elseif(CMAKE_SIZEOF_VOID_P EQUAL 8)
            set(NB_GODOT_SUFFIX win)
        endif()
    elseif(EMSCRIPTEN)
        set(NB_GODOT_SUFFIX web)
    else()
        set(NB_GODOT_SUFFIX linux)
    endif()

    FetchContent_Declare(godot-cpp
        GIT_REPOSITORY https://github.com/godotengine/godot-cpp.git
        GIT_TAG 10.0.1-stable
        EXCLUDE_FROM_ALL)

    FetchContent_MakeAvailable(godot-cpp)

    add_library(NutBlast-godot SHARED ${CMAKE_SOURCE_DIR}/src/godot/NutBlast-godot.cpp)
    target_include_directories(NutBlast-godot PRIVATE ${CMAKE_SOURCE_DIR}/src/godot)
    target_link_libraries(NutBlast-godot PRIVATE NutBlast godot::cpp)

    if(EMSCRIPTEN)
        target_link_options(NutBlast-godot PRIVATE -sSHARED_MEMORY=1)
        set_property(TARGET NutBlast-godot PROPERTY SUFFIX .wasm)
    endif()

    set_target_properties(NutBlast-godot PROPERTIES
        COMPILE_WARNING_AS_ERROR ON
        CXX_SCAN_FOR_MODULES OFF
        OUTPUT_NAME NutBlast-godot.${NB_GODOT_SUFFIX}.$<IF:$<CONFIG:Debug>,debug,release>)

    set(SAMPLE_PROJECT_ADDON_DIR "${CMAKE_SOURCE_DIR}/godot/addons/NutBlast")

    add_custom_command(TARGET NutBlast-godot POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${SAMPLE_PROJECT_ADDON_DIR}/bin"

        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:NutBlast-godot>
            "${SAMPLE_PROJECT_ADDON_DIR}/bin/$<TARGET_FILE_NAME:NutBlast-godot>"

        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_SOURCE_DIR}/src/godot/NutBlast.gdextension"
            "${SAMPLE_PROJECT_ADDON_DIR}/NutBlast.gdextension"

        COMMENT "Deploying NutBlast GDExtension to sample project...")
endif()

set(BUILD_SHARED_LIBS ${NB_BUILD_SHARED_LIBS_ORIGINAL_VALUE})
