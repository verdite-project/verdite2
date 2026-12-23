# libchdr (third_party/libchdr, BSD) with the parts of the LZMA SDK, zlib and Zstandard it decompresses with. Copied
# into the repository, so a release builds without the network. Third-party code: no warnings, optimised in every build
# type, SYSTEM includes so lint skips them.
set(VERDITE_LIBCHDR ${CMAKE_CURRENT_LIST_DIR}/../third_party/libchdr)
file(GLOB VERDITE_LIBCHDR_SOURCES CONFIGURE_DEPENDS ${VERDITE_LIBCHDR}/src/*.c ${VERDITE_LIBCHDR}/deps/lzma/*.c
  ${VERDITE_LIBCHDR}/deps/zlib/*.c ${VERDITE_LIBCHDR}/deps/zstd/common/*.c ${VERDITE_LIBCHDR}/deps/zstd/decompress/*.c)
add_library(verdite_libchdr STATIC ${VERDITE_LIBCHDR_SOURCES})
target_include_directories(verdite_libchdr SYSTEM PUBLIC ${VERDITE_LIBCHDR}/include
  ${VERDITE_LIBCHDR}/deps/zlib # for zip_entry.cpp too
  PRIVATE ${VERDITE_LIBCHDR}/deps/lzma ${VERDITE_LIBCHDR}/deps/zstd)
target_compile_definitions(verdite_libchdr PRIVATE Z7_ST ZSTD_DISABLE_ASM=1 ZSTD_LEGACY_SUPPORT=0)
target_compile_options(verdite_libchdr PRIVATE -w -O2)
set_target_properties(verdite_libchdr PROPERTIES POSITION_INDEPENDENT_CODE ON)
# The LZMA SDK stores to unaligned addresses on purpose where the processor allows it (CpuArch.h's
# MY_CPU_LE_UNALIGN, with no switch): only that one of the sanitizers' checks is off, and only in its files.
file(GLOB VERDITE_LZMA_SOURCES CONFIGURE_DEPENDS ${VERDITE_LIBCHDR}/deps/lzma/*.c)
set_source_files_properties(${VERDITE_LZMA_SOURCES} PROPERTIES COMPILE_OPTIONS "-fno-sanitize=alignment")
