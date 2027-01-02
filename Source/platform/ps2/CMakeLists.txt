include(functions/devilutionx_library)

add_devilutionx_object_library(libdevilutionx_ps2
  sdl_ps2_fixes.cpp
)

# Keep --wrap hook symbols out of LTO so GNU ld always resolves __wrap_* and __real_*.
set_source_files_properties(sdl_ps2_fixes.cpp PROPERTIES COMPILE_OPTIONS "-fno-lto")

target_link_libraries(libdevilutionx_ps2 PUBLIC
  DevilutionX::SDL
)

target_link_options(libdevilutionx_ps2 INTERFACE
  "LINKER:--wrap=SDL_CreateThreadInternal"
  "LINKER:--wrap=gsKit_init_global_custom"
  "LINKER:--wrap=_open_r"
  "LINKER:--wrap=_read_r"
  "LINKER:--wrap=_write_r"
  "LINKER:--wrap=_lseek_r"
  "LINKER:--wrap=_close_r"
  "LINKER:--wrap=_stat_r"
  "LINKER:--wrap=_fstat_r"
  "LINKER:--wrap=_unlink_r"
  "LINKER:--wrap=_rename_r"
  "LINKER:--wrap=audsrv_wait_audio"
)
