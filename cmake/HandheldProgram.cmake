include_guard(GLOBAL)

# The program for Linux handhelds (MSCHARGED_GLES): the game alone, started by
# PortMaster's script. It reads recharged.ini and the disc image from its own
# folder, as the desktop program does when started with a disc.
add_library(charged_session_log STATIC src/platform/session_log.cpp)
target_include_directories(charged_session_log PUBLIC src)
target_compile_features(charged_session_log PRIVATE cxx_std_20)
target_link_libraries(charged_session_log PUBLIC SDL3::SDL3 ${CMAKE_DL_LIBS})

add_executable(mscharged src/platform/handheld/main.cpp src/platform/switch/launcher_services.cpp)
set_target_properties(mscharged PROPERTIES OUTPUT_NAME recharged)
target_compile_features(mscharged PRIVATE cxx_std_20)
target_include_directories(mscharged PRIVATE src)
target_link_libraries(mscharged PRIVATE mscharged_build_info charged_host sqlite3 charged_session_log)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$")
    target_sources(mscharged PRIVATE src/platform/handheld/thp_fast_decode.cpp)
endif()

# Beside the program, as on PC: the renderer configurations prepared at start
# and the overlay's fonts.
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/PipelineCatalog.cmake")
mscharged_stage_pipeline_catalog(mscharged)
add_custom_command(TARGET mscharged POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:mscharged>/assets/launcher"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${MSCHARGED_IMGUI_PREPARED}/misc/fonts/Roboto-Medium.ttf"
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/launcher/LiberationSans-Bold.ttf"
            "$<TARGET_FILE_DIR:mscharged>/assets/launcher"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/LICENSES/Apache-2.0.txt"
            "$<TARGET_FILE_DIR:mscharged>/assets/launcher/LICENSE-APACHE"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/LICENSES/OFL-Liberation.txt"
            "$<TARGET_FILE_DIR:mscharged>/assets/launcher/LICENSE-LIBERATION"
    VERBATIM)
