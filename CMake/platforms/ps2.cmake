set_property(GLOBAL PROPERTY TARGET_SUPPORTS_SHARED_LIBS FALSE)

set(ASAN OFF)
set(UBSAN OFF)
set(NONET ON)
set(BUILD_TESTING OFF)
set(PREFILL_PLAYER_NAME ON)
set(NOEXIT ON)
set(DEVILUTIONX_GAMEPAD_TYPE PlayStation)
set(DEVILUTIONX_SYSTEM_SDL_IMAGE OFF)
set(DEVILUTIONX_SYSTEM_BZIP2 OFF)
set(DEVILUTIONX_SYSTEM_SHEENBIDI OFF)
set(DEVILUTIONX_STATIC_CXX_STDLIB OFF)

# Save EE RAM on the 32 MiB PS2: smaller MPQ buffers, disable the 128 KiB
# transparency LUT, and optimize non-hot code for size (-Os).
# Hot rendering files still override to -O2 in Source/CMakeLists.txt.
# Note: Do not set STREAM_ALL_AUDIO_MIN_FILE_SIZE without UNPACKED_MPQS — each
# streamed MPQ audio handle calls mpqfs_clone() -> mpqfs_open(), which exhausts
# PS2 iomanX/fatfs open file descriptors during sound_init().
set(MPQFS_FILE_BUFFER_SIZE 16384)
set(DEVILUTIONX_PALETTE_TRANSPARENCY_BLACK_16_LUT OFF)
add_compile_options("$<$<NOT:$<CONFIG:Debug>>:-Os>")

list(APPEND DEVILUTIONX_PLATFORM_SUBDIRECTORIES platform/ps2)
list(APPEND DEVILUTIONX_PLATFORM_LINK_LIBRARIES libdevilutionx_ps2)

# ps2sdk's prebuilt liblua.a is compiled with LUA_USE_PS2 (enabling LUA_32BITS
# for 32-bit integers and hardware single-precision floats on the EE FPU).
add_compile_definitions(LUA_USE_PS2)

# Work around a GCC 15 MIPS R5900 ICE in expand_fn_using_insn when libstdc++'s
# <bit> uses __builtin_clzg on 128-bit integers (triggered by std::format).
add_compile_definitions(_GLIBCXX_DO_NOT_USE_BUILTIN_TRAITS)

# 16-bit ABGR1555 (GS_PSM_CT16) is a native texture format of the PS2 GS
# and halves VRAM and DMA bandwidth usage compared to 32-bit textures.
set(DEVILUTIONX_DISPLAY_TEXTURE_FORMAT SDL_PIXELFORMAT_ABGR1555)

# Use lower resampling quality and disable per-pixel lighting for PS2 EE performance.
set(DEFAULT_AUDIO_RESAMPLING_QUALITY 2)
set(DEFAULT_PER_PIXEL_LIGHTING false)
