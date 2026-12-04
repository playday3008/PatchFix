# Engine types the AC games share.
add_library(PatchFix.AC INTERFACE)
target_include_directories(PatchFix.AC INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")

add_subdirectory(rogue)
add_subdirectory(syndicate)
