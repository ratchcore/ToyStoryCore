cmake_minimum_required(VERSION 3.20)
set(PSXRECOMP_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../psxrecomp" CACHE PATH "Path to psxrecomp")
project(ToyStory2RecompDE LANGUAGES C CXX)
include("${PSXRECOMP_ROOT}/runtime/runtime.cmake")
set(PSX_PRELOADED_MODS "${CMAKE_CURRENT_SOURCE_DIR}/mods/preloaded")
psxrecomp_add_game_runtime(psx-runtime
    PRELOADED_MODS_DIR "${PSX_PRELOADED_MODS}"
    WINDOW_TITLE "Toy Story 2 Recomp (DE Testversion)"
    DEFAULT_GAME_CONFIG_PATH "game.toml"
    MAX_PLAYERS 1
    GEN_MARKER "generated/SLES_024.06_dispatch.c"
    GEN_FULL_GLOB "generated/SLES_024.06_full_*.c"
)
add_custom_command(TARGET psx-runtime POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/game.toml" "$<TARGET_FILE_DIR:psx-runtime>/game.toml")
target_sources(psx-runtime PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/bios_free_compat.c" "${CMAKE_CURRENT_SOURCE_DIR}/src/pc_controls.c" "${CMAKE_CURRENT_SOURCE_DIR}/src/menu.c")
target_include_directories(psx-runtime PRIVATE "${PSXRECOMP_ROOT}/runtime/include")
