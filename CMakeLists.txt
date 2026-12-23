cmake_minimum_required(VERSION 3.25)
# The version is the release tag's (scripts/version.sh); KF_VERSION adds the commit, for bug reports.
execute_process(COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/scripts/version.sh OUTPUT_VARIABLE KF_RELEASE_VERSION
  OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
project(verdite2 VERSION ${KF_RELEASE_VERSION} LANGUAGES C CXX)

# Verdite2 on the King's Field II decomp (US release). The layout:
#   decomp/       the decomp's us-port-native branch, a submodule pinned at a commit; never edited
#   patches/      Verdite2's edits to the generated game code, one diff per copied directory
#                 (tools/patches.py), relative to the export in patches/BASE
#   port/         the platform layer, renderer, audio, runtime and the PlayStation library headers:
#                 ours, edited in place
# At configure time the generated game code (KF_COPIED) is exported from patches/BASE, the patches
# are applied to the export, and the result (build/<preset>/decomp_src/) is compiled with port/.

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
add_compile_options(-fno-rtti)

# The game builds for 64-bit and 32-bit hosts. Records read from the disc or written to a save keep
# the retail layout on both (kf/lib/image_pointer.h); the others grow with the pointers they hold.
# The 32-bit build (preset linux32) is the reference the 64-bit one is compared with.

option(KF_SANITIZE "Enable address and undefined behavior sanitizers" OFF)
if(KF_SANITIZE)
  # Callbacks are stored through generic function-pointer types, as in the original.
  add_compile_options(-fsanitize=address,undefined -fno-sanitize=function -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
endif()

if(WIN32)
  add_compile_options(-funwind-tables) # -fno-exceptions drops them, and Windows needs them to report a fault
  add_link_options(-static) # the C++ runtime is linked in: the game needs only SDL3.dll beside it
endif()

execute_process(COMMAND ${CMAKE_CXX_COMPILER} -print-resource-dir
  OUTPUT_VARIABLE KF_COMPILER_RESOURCE_DIR OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
find_package(Git REQUIRED)
set(KF_COMMIT "$ENV{VERDITE2_BUILD}") # for a build made outside a checkout
if(KF_COMMIT STREQUAL "")
  execute_process(COMMAND ${GIT_EXECUTABLE} -C ${CMAKE_SOURCE_DIR} rev-parse --short=9 HEAD
    OUTPUT_VARIABLE KF_COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE rc)
  if(NOT rc EQUAL 0)
    set(KF_COMMIT local)
  endif()
endif()
set(KF_VERSION "${PROJECT_VERSION}+${KF_COMMIT}")

# ---- The decomp's generated game code, patched ----------------------------------------------------
# KF_COPIED must match COPIED in tools/patches.py. These are the four original programs' sources and
# headers, and GAME's region code modules (src/fdatNN, include/kf/area); port/ holds everything else
# the decomp has.
set(KF_COPIED include/kf/area include/kf/end include/kf/game include/kf/lib include/kf/open
    src/end src/game src/lib src/open src/psx
    src/fdat02 src/fdat05 src/fdat08 src/fdat11 src/fdat14 src/fdat17 src/fdat20 src/fdat23)
set(KF_DECOMP ${CMAKE_SOURCE_DIR}/decomp)
set(KF_BASE_FILE ${CMAKE_SOURCE_DIR}/patches/BASE)
set(KF_STAGE ${CMAKE_BINARY_DIR}/decomp_stage)
set(KF_SRC ${CMAKE_BINARY_DIR}/decomp_src)
if(NOT EXISTS ${KF_DECOMP}/build.json)
  message(FATAL_ERROR "decomp/ is missing: run git submodule update --init decomp")
endif()

file(STRINGS ${KF_BASE_FILE} KF_BASE LIMIT_COUNT 1)
file(GLOB KF_PATCHES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/patches/*/*.patch
  ${CMAKE_SOURCE_DIR}/patches/*/*/*.patch)
list(SORT KF_PATCHES)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${KF_BASE_FILE} ${KF_PATCHES})
# moving the decomp pin re-runs configure: git's HEAD file of the submodule changes with it
execute_process(COMMAND ${GIT_EXECUTABLE} -C ${KF_DECOMP} rev-parse --git-path HEAD
  OUTPUT_VARIABLE KF_DECOMP_HEAD OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE rc)
if(rc EQUAL 0)
  get_filename_component(KF_DECOMP_HEAD ${KF_DECOMP_HEAD} ABSOLUTE BASE_DIR ${KF_DECOMP})
  if(EXISTS ${KF_DECOMP_HEAD})
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${KF_DECOMP_HEAD})
  endif()
endif()

# decomp/ must stay unedited: an edit there would be compiled without being in a patch
execute_process(COMMAND ${GIT_EXECUTABLE} -C ${KF_DECOMP} status --porcelain
  OUTPUT_VARIABLE KF_DECOMP_EDITS OUTPUT_STRIP_TRAILING_WHITESPACE
  ERROR_VARIABLE out RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "git status failed in ${KF_DECOMP}:\n${out}")
endif()
if(NOT "${KF_DECOMP_EDITS}" STREQUAL "")
  message(FATAL_ERROR "decomp/ has local changes:\n${KF_DECOMP_EDITS}\n"
    "decomp/ must stay unedited. Game-code edits go in patches/ (tools/patches.py).")
endif()

# The staging copy: the generated code at patches/BASE with the patches applied, rebuilt from
# scratch every configure. It is exported from the decomp's git history, not its checkout, because
# the checkout (the pin) already carries the port's edits.
file(REMOVE_RECURSE ${KF_STAGE})
file(MAKE_DIRECTORY ${KF_STAGE})
execute_process(COMMAND ${GIT_EXECUTABLE} -C ${KF_DECOMP} archive --format=tar ${KF_BASE} -- ${KF_COPIED}
  OUTPUT_FILE ${KF_STAGE}.tar RESULT_VARIABLE rc ERROR_VARIABLE out)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "git archive ${KF_BASE} failed in ${KF_DECOMP} (is the base commit fetched?):\n${out}")
endif()
execute_process(COMMAND ${CMAKE_COMMAND} -E tar xf ${KF_STAGE}.tar WORKING_DIRECTORY ${KF_STAGE}
  RESULT_VARIABLE rc ERROR_VARIABLE out)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "unpacking the base export failed:\n${out}")
endif()
file(REMOVE ${KF_STAGE}.tar)
# its own repo, so that git apply works on paths relative to the copy's root (not this repo's)
execute_process(COMMAND ${GIT_EXECUTABLE} init -q WORKING_DIRECTORY ${KF_STAGE} RESULT_VARIABLE rc
  OUTPUT_VARIABLE out ERROR_VARIABLE out)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "git init failed in ${KF_STAGE}:\n${out}")
endif()
foreach(patch ${KF_PATCHES})
  execute_process(COMMAND ${GIT_EXECUTABLE} apply --whitespace=nowarn ${patch}
    WORKING_DIRECTORY ${KF_STAGE} RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE out)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "patch ${patch} does not apply to the base export:\n${out}")
  endif()
endforeach()
file(REMOVE_RECURSE ${KF_STAGE}/.git)

# Sync the staging copy into decomp_src/. COPY_FILE leaves a file alone when it is already the same,
# so its timestamp, and the object built from it, survive. decomp_src/ stays read-only between
# configures (below), so make it writable for the sync.
if(EXISTS ${KF_SRC})
  file(CHMOD_RECURSE ${KF_SRC}
    FILE_PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ
    DIRECTORY_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
endif()
file(GLOB_RECURSE KF_STAGED LIST_DIRECTORIES false RELATIVE ${KF_STAGE} ${KF_STAGE}/*)
foreach(rel ${KF_STAGED})
  get_filename_component(dir ${KF_SRC}/${rel} DIRECTORY)
  file(MAKE_DIRECTORY ${dir})
  file(COPY_FILE ${KF_STAGE}/${rel} ${KF_SRC}/${rel} ONLY_IF_DIFFERENT)
endforeach()
# What decomp_src/ has and the staging copy does not (a patch's removed file) goes.
if(EXISTS ${KF_SRC})
  file(GLOB_RECURSE KF_OLD LIST_DIRECTORIES true RELATIVE ${KF_SRC} ${KF_SRC}/*)
  foreach(rel ${KF_OLD})
    if(NOT EXISTS ${KF_STAGE}/${rel})
      file(REMOVE_RECURSE ${KF_SRC}/${rel})
    endif()
  endforeach()
endif()
file(REMOVE_RECURSE ${KF_STAGE})
# decomp_src/ is generated: compiler errors point into it, but an edit there is lost at the next
# configure. Its files are read-only so that the edit fails instead; edit work/ (tools/patches.py).
file(CHMOD_RECURSE ${KF_SRC}
  FILE_PERMISSIONS OWNER_READ GROUP_READ WORLD_READ
  DIRECTORY_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)

# ---- Port layer and libraries -----------------------------------------------------------------------
if(NOT EMSCRIPTEN)
  find_package(SDL3 CONFIG REQUIRED)
endif()
set(KF_SYSTEM_SOURCES port/src/platform/crash_handler_posix.cpp port/src/runtime/linked_section_elf.cpp)
if(WIN32)
  set(KF_SYSTEM_SOURCES port/src/platform/crash_handler_windows.cpp port/src/runtime/linked_section_windows.cpp)
endif()

# Platform, renderer, audio and the transitional PlayStation library runtime.
# libverdite: the game-agnostic library the Verdite ports share (Verdite1's
# libverdite/, its agent channel so far). Nothing from the game on its include path.
# Third-party code, vendored unchanged (third_party/).
add_library(cjson STATIC third_party/cjson/cJSON.c)
target_include_directories(cjson SYSTEM PUBLIC third_party/cjson)

add_library(verdite STATIC libverdite/src/agent.cpp libverdite/src/frame_profile.cpp libverdite/src/fuzz.cpp libverdite/src/menu_model.cpp
  libverdite/src/option_menu.cpp libverdite/src/options.cpp libverdite/src/quick_history.cpp
  libverdite/src/rml_text.cpp libverdite/src/setup.cpp libverdite/src/state_file.cpp libverdite/src/state_store.cpp
  libverdite/src/state_trace.cpp libverdite/src/stick.cpp)
target_include_directories(verdite PUBLIC libverdite/include)
find_package(Threads REQUIRED) # the save states' writer
target_link_libraries(verdite PUBLIC Threads::Threads)
target_compile_options(verdite PRIVATE -Wall -Wextra -Werror)
if(WIN32)
  target_link_libraries(verdite PUBLIC ws2_32)
endif()

# libverdite's interface (verdite/ui.h) on RmlUi and FreeType: documents and canvases recorded as
# triangles, which the renderer draws over the game's picture.
include(cmake/rmlui.cmake)
add_library(verdite_ui STATIC libverdite/src/ui.cpp libverdite/src/ui_canvas.cpp libverdite/src/ui_files.cpp
  libverdite/src/ui_recorder.cpp libverdite/src/ui_keycaps.cpp libverdite/src/keycap_pictures.cpp
  libverdite/src/keycap_letters.cpp libverdite/src/ui_sdl.cpp)
target_link_libraries(verdite_ui PUBLIC verdite SDL3::SDL3 PRIVATE verdite_rmlui)
target_compile_options(verdite_ui PRIVATE -Wall -Wextra -Werror)

include(cmake/libchdr.cmake) # .chd disc images

# The renderer's parts that know no graphics API: batching (on its own thread), video memory and its
# texture layers, smoothing. Tested on their own.
add_library(kf_frontend STATIC
  port/src/renderer/batch_thread.cpp
  port/src/renderer/frame_batch.cpp
  port/src/renderer/light_sets.cpp
  port/src/renderer/model_transform.cpp
  port/src/renderer/picture_rect.cpp
  port/src/renderer/picture_ring_size.cpp
  port/src/renderer/texture_layers.cpp
  port/src/renderer/texture_mips.cpp
  port/src/renderer/textures.cpp
  port/src/renderer/vertex_carry.cpp
  port/src/renderer/view_rotation.cpp
  port/src/renderer/view_smoothing.cpp)
target_include_directories(kf_frontend PUBLIC port/include)
target_link_libraries(kf_frontend PUBLIC Threads::Threads)
target_compile_options(kf_frontend PRIVATE -Wall -Wextra -Werror)

# The Vulkan backend: Vulkan 1.1 core, through volk, VMA and vk-bootstrap. Its GLSL shaders are
# compiled to SPIR-V and embedded as arrays (generated/shaders/<name>.h).
find_package(VulkanHeaders CONFIG REQUIRED)
find_package(volk CONFIG REQUIRED)
find_package(VulkanMemoryAllocator CONFIG REQUIRED)
find_package(vk-bootstrap CONFIG REQUIRED)
find_program(KF_GLSLANG glslangValidator REQUIRED)
set(KF_SHADER_DIR ${CMAKE_SOURCE_DIR}/port/src/renderer/vulkan/shaders)
set(KF_SHADER_OUT ${CMAKE_BINARY_DIR}/generated/shaders)
set(KF_SHADER_HEADERS)
file(GLOB KF_SHADER_INCLUDES CONFIGURE_DEPENDS ${KF_SHADER_DIR}/*.glsl)
foreach(shader world.vert world.frag surface.frag fullscreen.vert downsample.frag occlusion.frag
    occlusion_blur.frag ui.vert ui.frag screen_scanlines.frag screen_crt.frag screen_crt_curved.frag
    screen_sharp_bilinear.frag screen_lcd.frag screen_hyllian_lines.frag screen_hyllian.frag)
  string(REPLACE "." "_" symbol ${shader})
  add_custom_command(OUTPUT ${KF_SHADER_OUT}/${symbol}.h
    COMMAND ${CMAKE_COMMAND} -E make_directory ${KF_SHADER_OUT}
    COMMAND ${KF_GLSLANG} -V --target-env vulkan1.1 --vn ${symbol} -o ${KF_SHADER_OUT}/${symbol}.h
      ${KF_SHADER_DIR}/${shader}
    DEPENDS ${KF_SHADER_DIR}/${shader} ${KF_SHADER_INCLUDES} VERBATIM)
  list(APPEND KF_SHADER_HEADERS ${KF_SHADER_OUT}/${symbol}.h)
endforeach()
# Third-party code: built with its own warnings, not ours.
add_library(kf_vulkan_libraries STATIC port/src/renderer/vulkan/vulkan_libraries.cpp)
target_compile_definitions(kf_vulkan_libraries PUBLIC VK_NO_PROTOTYPES VMA_STATIC_VULKAN_FUNCTIONS=0
  VMA_DYNAMIC_VULKAN_FUNCTIONS=1)
target_link_libraries(kf_vulkan_libraries PUBLIC Vulkan::Headers volk::volk GPUOpen::VulkanMemoryAllocator
  vk-bootstrap::vk-bootstrap)
add_library(kf_vulkan STATIC
  port/src/renderer/vulkan/vulkan_ambient_occlusion.cpp
  port/src/renderer/vulkan/vulkan_backend.cpp
  port/src/renderer/vulkan/vulkan_device.cpp
  port/src/renderer/vulkan/vulkan_downsample.cpp
  port/src/renderer/vulkan/vulkan_pass_timer.cpp
  port/src/renderer/vulkan/vulkan_picture_ring.cpp
  port/src/renderer/vulkan/vulkan_pipelines.cpp
  port/src/renderer/vulkan/vulkan_render_pass.cpp
  port/src/renderer/vulkan/vulkan_resources.cpp
  port/src/renderer/vulkan/vulkan_screen_pass.cpp
  port/src/renderer/vulkan/vulkan_surfaces.cpp
  port/src/renderer/vulkan/vulkan_water.cpp
  port/src/renderer/vulkan/vulkan_swapchain.cpp
  port/src/renderer/vulkan/vulkan_ui.cpp
  port/src/renderer/vulkan/vulkan_wait.cpp
  ${KF_SHADER_HEADERS})
target_include_directories(kf_vulkan PRIVATE ${KF_SHADER_OUT})
target_link_libraries(kf_vulkan PUBLIC kf_vulkan_libraries kf_frontend SDL3::SDL3 verdite)
target_compile_options(kf_vulkan PRIVATE -Wall -Wextra -Werror)

# The interface's files (documents, the style sheet, fonts, alpha masks) as arrays in the binary.
file(GLOB KF_UI_FONTS CONFIGURE_DEPENDS RELATIVE ${CMAKE_SOURCE_DIR}/libverdite/res
  ${CMAKE_SOURCE_DIR}/libverdite/res/fonts/*.ttf)
file(GLOB KF_UI_DOCUMENTS CONFIGURE_DEPENDS RELATIVE ${CMAKE_SOURCE_DIR}/port/src/interface/res
  ${CMAKE_SOURCE_DIR}/port/src/interface/res/*.rml ${CMAKE_SOURCE_DIR}/port/src/interface/res/*.rcss
  ${CMAKE_SOURCE_DIR}/port/src/interface/res/*.alpha ${CMAKE_SOURCE_DIR}/port/src/interface/res/*.txt)
set(KF_UI_ENTRIES)
set(KF_UI_FILES)
foreach(name ${KF_UI_FONTS})
  list(APPEND KF_UI_ENTRIES "${CMAKE_SOURCE_DIR}/libverdite/res|${name}")
  list(APPEND KF_UI_FILES ${CMAKE_SOURCE_DIR}/libverdite/res/${name})
endforeach()
foreach(name ${KF_UI_DOCUMENTS})
  list(APPEND KF_UI_ENTRIES "${CMAKE_SOURCE_DIR}/port/src/interface/res|${name}")
  list(APPEND KF_UI_FILES ${CMAKE_SOURCE_DIR}/port/src/interface/res/${name})
endforeach()
string(REPLACE ";" "^" KF_UI_ENTRY_LIST "${KF_UI_ENTRIES}") # one argument: ui_assets.cmake splits at ^
add_custom_command(OUTPUT ${CMAKE_BINARY_DIR}/generated/ui_assets.cpp
  COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/generated
  COMMAND ${CMAKE_COMMAND} -DOUT=${CMAKE_BINARY_DIR}/generated/ui_assets.cpp -DNAME=kf2_ui_assets
    "-DENTRIES=${KF_UI_ENTRY_LIST}" -P ${CMAKE_SOURCE_DIR}/cmake/ui_assets.cmake
  DEPENDS ${CMAKE_SOURCE_DIR}/cmake/ui_assets.cmake ${KF_UI_FILES} VERBATIM)

add_library(kf_port STATIC ${KF_SYSTEM_SOURCES}
  ${CMAKE_BINARY_DIR}/generated/ui_assets.cpp
  port/src/interface/binding_capture.cpp
  port/src/interface/commands.cpp
  port/src/interface/debug_pages.cpp
  port/src/interface/debug_panel.cpp
  port/src/interface/map_drawing.cpp
  port/src/interface/map_window.cpp
  port/src/interface/menu_input.cpp
  port/src/interface/notices.cpp
  port/src/interface/profiler_panel.cpp
  port/src/interface/profiler_view.cpp
  port/src/interface/rml.cpp
  port/src/interface/words.cpp
  port/src/interface/settings_options.cpp
  port/src/interface/settings_window.cpp
  port/src/interface/setup_list.cpp
  port/src/interface/setup_spec.cpp
  port/src/interface/setup_window.cpp
  port/src/interface/update_window.cpp
  port/src/interface/shell.cpp
  port/src/interface/theme.cpp
  port/src/interface/windows.cpp
  port/src/audio/codec.cpp
  port/src/audio/xa.cpp
  port/src/audio/sound.cpp
  port/src/audio/wav_file.cpp
  port/src/audio/cd_input.cpp
  port/src/audio/interpolation.cpp
  port/src/audio/note.cpp
  port/src/audio/positional.cpp
  port/src/audio/reverb.cpp
  port/src/audio/spatial_aim.cpp
  port/src/audio/spatial_voice.cpp
  port/src/audio/sound_state.cpp
  port/src/platform/controls.cpp
  port/src/platform/agent.cpp
  port/src/platform/analog.cpp
  port/src/platform/area_map.cpp
  port/src/platform/area_plan.cpp
  port/src/platform/area_warp.cpp
  port/src/platform/map_seen.cpp
  port/src/platform/binding_rows.cpp
  port/src/platform/mouse_look.cpp
  port/src/platform/death_reload.cpp
  port/src/platform/bookmarks.cpp
  port/src/platform/debug_commands.cpp
  port/src/platform/debug_tools.cpp
  port/src/platform/item_names.cpp
  port/src/platform/noclip.cpp
  port/src/platform/enemy_turn.cpp
  port/src/platform/capture_files.cpp
  port/src/platform/flash_recorder.cpp
  port/src/platform/frame_schedule.cpp
  port/src/platform/far_cells.cpp
  port/src/platform/look_lead.cpp
  port/src/platform/gold_pickup.cpp
  port/src/platform/shortcuts.cpp
  port/src/platform/loadout.cpp
  port/src/platform/shortcut_keys.cpp
  port/src/platform/pad_layout.cpp
  port/src/platform/cross_look.cpp
  port/src/platform/icon_pose.cpp
  port/src/platform/spell_crystal.cpp
  port/src/platform/hit_flash.cpp
  port/src/platform/hit_flash_hook.cpp
  port/src/platform/key_bindings.cpp
  port/src/platform/map_key.cpp
  port/src/platform/cursor_memory.cpp
  port/src/platform/crash_report.cpp
  port/src/platform/conversation.cpp
  port/src/platform/item_turn.cpp
  port/src/platform/picture_writer.cpp
  port/src/platform/preview_drag.cpp
  port/src/platform/profiler.cpp
  port/src/platform/menu_mouse.cpp
  port/src/platform/gyro.cpp
  port/src/platform/bow_rumble.cpp
  port/src/platform/bow_rumble_hook.cpp
  port/src/platform/pad_rumble.cpp
  port/src/platform/rumble_wave.cpp
  port/src/platform/item_turn_hook.cpp
  port/src/platform/gear_compare.cpp
  port/src/platform/settings.cpp
  port/src/platform/settings_apply.cpp
  port/src/platform/settings_file.cpp
  port/src/platform/menu_pointer.cpp
  port/src/platform/menu_pointer_hooks.cpp
  port/src/platform/settings_page.cpp
  port/src/platform/settings_rows.cpp
  port/src/platform/disc_choice.cpp
  port/src/platform/desktop_dialog.cpp
  port/src/platform/disc_dialog.cpp
  port/src/platform/language_choice.cpp
  port/src/platform/card_icon.cpp
  port/src/platform/desktop_entry.cpp
  port/src/platform/window_icon.cpp
  port/src/platform/update_check.cpp
  port/src/platform/update_news.cpp
  port/src/platform/web_page.cpp
  port/src/platform/user_folder.cpp
  port/src/platform/user_folder_sdl.cpp
  port/src/platform/fuzz.cpp
  port/src/platform/console_clock.cpp
  port/src/platform/save_states.cpp
  port/src/platform/screen_message.cpp
  port/src/platform/host.cpp
  port/src/renderer/frontend.cpp
  port/src/renderer/null_backend.cpp
  port/src/runtime/area_modules.cpp
  port/src/runtime/cd.cpp
  port/src/runtime/display_picture.cpp
  port/src/runtime/disc.cpp
  port/src/platform/chd_source.cpp port/src/platform/disc_image.cpp
  port/src/runtime/effect_glow.cpp
  port/src/runtime/effect_lights.cpp
  port/src/runtime/etc.cpp
  port/src/runtime/glowing_effects.cpp
  port/src/runtime/gpu.cpp
  port/src/runtime/gte.cpp
  port/src/runtime/kernel.cpp
  port/src/runtime/machine_state.cpp
  port/src/runtime/state_memory.cpp
  port/src/runtime/card_packets.cpp
  port/src/runtime/mdec.cpp
  port/src/runtime/press.cpp
  port/src/runtime/scene_recorder.cpp
  port/src/runtime/scrolling_textures.cpp
  port/src/runtime/sound.cpp
  port/src/runtime/water.cpp
  port/src/runtime/water_field.cpp
  port/src/runtime/mirror_plane.cpp
  port/src/text/character_map.cpp
  port/src/text/disc_letters.cpp
  port/src/text/disc_text.cpp
  port/src/text/font.cpp
  port/src/platform/zip_entry.cpp
  port/src/text/disc_fonts.cpp
  port/src/text/font_characters.cpp
  port/src/text/spreadsheet.cpp
  port/src/text/workbook.cpp
  port/src/text/font_files.cpp
  port/src/text/hud_text.cpp
  port/src/text/japanese_disc.cpp
  port/src/text/japanese_font.cpp
  port/src/text/japanese_layer.cpp
  port/src/text/japanese_menu.cpp
  port/src/text/japanese_script.cpp
  port/src/text/japanese_words.cpp
  port/src/text/letter_case.cpp
  port/src/text/lettering.cpp
  port/src/text/menu_text.cpp
  port/src/text/movie_song.cpp
  port/src/text/picture_reader.cpp
  port/src/text/picture_text.cpp
  port/src/text/program_reader.cpp
  port/src/text/retranslation.cpp
  port/src/text/script.cpp
  port/src/text/song_file.cpp)
# The port's fonts are part of the program (#embed, a C23 directive Clang has in C++ too).
set_source_files_properties(port/src/text/font_files.cpp PROPERTIES COMPILE_OPTIONS -Wno-c23-extensions)
target_include_directories(kf_port PUBLIC port/include)
if(WIN32)
  target_sources(kf_port PRIVATE port/src/platform/shortcut_icon_windows.cpp)
  target_link_libraries(kf_port PRIVATE ole32 shell32 uuid)
endif()
target_link_libraries(kf_port PUBLIC SDL3::SDL3 verdite verdite_ui cjson kf_frontend kf_vulkan PRIVATE verdite_libchdr)
target_compile_options(kf_port PRIVATE -Wall -Wextra -Werror)

# ---- The four original programs ---------------------------------------------------------------------
# Each original program (PSX, OPEN, GAME, END) is compiled from build.json, the decomp's own program
# membership. A generated wrapper places each unit in the program's namespace and in program-owned
# data/BSS sections, so the runtime can reload a program's globals the way loading its executable did.
file(READ "${KF_DECOMP}/build.json" KF_BUILD_MANIFEST)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${KF_DECOMP}/build.json")
string(JSON KF_IMAGE_COUNT LENGTH "${KF_BUILD_MANIFEST}" images)
math(EXPR KF_IMAGE_LAST "${KF_IMAGE_COUNT} - 1")
set(KF_PROGRAM_OBJECTS)
foreach(image_index RANGE ${KF_IMAGE_LAST})
  string(JSON image_name GET "${KF_BUILD_MANIFEST}" images ${image_index} name)
  string(REGEX REPLACE "\\.EXE$" "" program "${image_name}")
  string(TOLOWER "${program}" program)
  string(JSON unit_count LENGTH "${KF_BUILD_MANIFEST}" images ${image_index} units)
  math(EXPR unit_last "${unit_count} - 1")
  set(program_wrappers)
  foreach(unit_index RANGE ${unit_last})
    string(JSON unit_source GET "${KF_BUILD_MANIFEST}" images ${image_index} units ${unit_index} source)
    string(JSON define_count LENGTH "${KF_BUILD_MANIFEST}" images ${image_index} units ${unit_index} options defines)
    set(unit_defines)
    if(define_count GREATER 0)
      math(EXPR define_last "${define_count} - 1")
      foreach(define_index RANGE ${define_last})
        string(JSON define GET "${KF_BUILD_MANIFEST}" images ${image_index} units ${unit_index} options defines ${define_index})
        list(APPEND unit_defines "${define}")
      endforeach()
    endif()
    string(REPLACE "/" "_" wrapper_name "${unit_source}")
    set(wrapper "${CMAKE_BINARY_DIR}/programs/${program}/${wrapper_name}")
    set(KF_WRAPPER_PROGRAM "${program}")
    set(KF_WRAPPER_SOURCE "${KF_SRC}/${unit_source}")
    if(program MATCHES "^fdat")
      # A region module runs inside GAME: see cmake/area_unit.cpp.in.
      file(STRINGS "${KF_WRAPPER_SOURCE}" unit_includes REGEX "^#include <")
      # The wrapper copies the unit's includes: configure again when they change.
      set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${KF_WRAPPER_SOURCE}")
      list(JOIN unit_includes "\n" KF_WRAPPER_INCLUDES)
      configure_file("${CMAKE_SOURCE_DIR}/cmake/area_unit.cpp.in" "${wrapper}" @ONLY)
    else()
      configure_file("${CMAKE_SOURCE_DIR}/cmake/program_unit.cpp.in" "${wrapper}" @ONLY)
    endif()
    set_source_files_properties("${wrapper}" PROPERTIES COMPILE_DEFINITIONS "${unit_defines}")
    list(APPEND program_wrappers "${wrapper}")
  endforeach()
  if(program STREQUAL "game")
    # The port's bridge into GAME (kf/platform/game_bridge.h) is compiled as a GAME unit.
    list(APPEND program_wrappers "${CMAKE_SOURCE_DIR}/port/game/bridge.cpp")
    list(APPEND program_wrappers "${CMAKE_SOURCE_DIR}/port/game/gear_compare.cpp")
    list(APPEND program_wrappers "${CMAKE_SOURCE_DIR}/port/game/enemy_track.cpp")
    list(APPEND program_wrappers "${CMAKE_SOURCE_DIR}/port/game/debug_tools.cpp")
    list(APPEND program_wrappers "${CMAKE_SOURCE_DIR}/port/game/gold_pickup.cpp")
    list(APPEND program_wrappers "${CMAKE_SOURCE_DIR}/port/game/far_cells.cpp")
    list(APPEND program_wrappers "${CMAKE_SOURCE_DIR}/port/game/pools.cpp")
    list(APPEND program_wrappers "${CMAKE_SOURCE_DIR}/port/game/map_faces.cpp")
    list(APPEND program_wrappers "${CMAKE_SOURCE_DIR}/port/game/world_redraw.cpp")
    list(APPEND program_wrappers "${CMAKE_SOURCE_DIR}/port/game/shortcuts.cpp")
    list(APPEND program_wrappers "${CMAKE_SOURCE_DIR}/port/game/shortcut_cards.cpp")
    list(APPEND program_wrappers "${CMAKE_SOURCE_DIR}/port/game/effect_faces.cpp")
    list(APPEND program_wrappers "${CMAKE_SOURCE_DIR}/port/game/held_item.cpp")
    list(APPEND program_wrappers "${CMAKE_SOURCE_DIR}/port/game/trace.cpp")
    list(APPEND program_wrappers "${CMAKE_SOURCE_DIR}/port/game/settings_page.cpp")
    list(APPEND program_wrappers "${CMAKE_SOURCE_DIR}/port/game/menu_pointer.cpp")
    list(APPEND program_wrappers "${CMAKE_SOURCE_DIR}/port/game/preview_box.cpp")
    list(APPEND program_wrappers "${CMAKE_SOURCE_DIR}/port/game/state_routines.cpp")
    list(APPEND program_wrappers "${CMAKE_SOURCE_DIR}/port/game/screen_message.cpp")
  endif()
  add_library(kf_program_${program} OBJECT ${program_wrappers})
  target_include_directories(kf_program_${program} PRIVATE
    ${CMAKE_SOURCE_DIR}/port/include/psx-sdk ${CMAKE_SOURCE_DIR}/port/include ${KF_SRC}/include)
  target_compile_options(kf_program_${program} PRIVATE
    -ffreestanding -nostdinc -isystem "${KF_COMPILER_RESOURCE_DIR}/include"
    -fno-exceptions -fwrapv -fno-strict-aliasing
    -Wno-deprecated-anon-enum-enum-conversion -Wno-c++23-extensions -Wno-writable-strings)
  list(APPEND KF_PROGRAM_OBJECTS $<TARGET_OBJECTS:kf_program_${program}>)
endforeach()

# Save states hold GAME's memory as it lies: its layout's fingerprint says which builds they load in.
set(KF_STATE_OBJECTS "${CMAKE_BINARY_DIR}/state_layout.objects")
set(KF_STATE_PROGRAMS game fdat02 fdat05 fdat08 fdat11 fdat14 fdat17 fdat20 fdat23)
list(TRANSFORM KF_STATE_PROGRAMS REPLACE "(.+)" "$<TARGET_OBJECTS:kf_program_\\1>" OUTPUT_VARIABLE KF_STATE_OBJECT_LISTS)
file(GENERATE OUTPUT "${KF_STATE_OBJECTS}" CONTENT "$<JOIN:${KF_STATE_OBJECT_LISTS},\n>\n")
add_custom_command(OUTPUT "${CMAKE_BINARY_DIR}/generated/state_layout.h"
  COMMAND ${CMAKE_COMMAND} -DNM=${CMAKE_NM} -DOUT=${CMAKE_BINARY_DIR}/generated/state_layout.h
    -DOBJECTS_FILE=${KF_STATE_OBJECTS} -P "${CMAKE_SOURCE_DIR}/cmake/state_layout.cmake"
  DEPENDS ${KF_STATE_OBJECT_LISTS} "${CMAKE_SOURCE_DIR}/cmake/state_layout.cmake" "${KF_STATE_OBJECTS}" VERBATIM)
target_sources(kf_port PRIVATE "${CMAKE_BINARY_DIR}/generated/state_layout.h")
target_include_directories(kf_port PRIVATE "${CMAKE_BINARY_DIR}/generated")

# ---- The executable ---------------------------------------------------------------------------------
add_executable(verdite2 port/src/platform/entry.cpp ${KF_PROGRAM_OBJECTS})
target_link_libraries(verdite2 PRIVATE kf_port)
target_compile_options(verdite2 PRIVATE -Wall -Wextra)
target_compile_definitions(verdite2 PRIVATE KF_VERSION="${KF_VERSION}")
if(WIN32)
  enable_language(RC)
  configure_file(packaging/windows/verdite2.rc.in verdite2.rc @ONLY)
  target_sources(verdite2 PRIVATE ${CMAKE_BINARY_DIR}/verdite2.rc)
  target_link_options(verdite2 PRIVATE -mwindows) # no console window
  set_target_properties(verdite2 PROPERTIES OUTPUT_NAME Verdite2)
  add_custom_command(TARGET verdite2 POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:SDL3::SDL3> $<TARGET_FILE_DIR:verdite2>)
endif()
install(TARGETS verdite2 RUNTIME DESTINATION bin)

# ---- Unit tests -------------------------------------------------------------------------------------
enable_testing()
add_executable(mdec_test tests/mdec_test.cpp port/src/runtime/mdec.cpp)
target_include_directories(mdec_test PRIVATE port/src/runtime port/include)
target_compile_options(mdec_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME mdec COMMAND mdec_test)
add_executable(xa_test tests/xa_test.cpp port/src/audio/xa.cpp)
target_include_directories(xa_test PRIVATE port/include)
target_compile_options(xa_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME xa COMMAND xa_test)
add_executable(sound_dsp_test tests/sound_dsp_test.cpp port/src/audio/cd_input.cpp port/src/audio/interpolation.cpp
  port/src/audio/note.cpp port/src/audio/reverb.cpp port/src/audio/wav_file.cpp)
target_include_directories(sound_dsp_test PRIVATE port/include)
target_compile_options(sound_dsp_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME sound_dsp COMMAND sound_dsp_test)
add_executable(codec_test tests/codec_test.cpp port/src/audio/codec.cpp)
target_include_directories(codec_test PRIVATE port/include)
target_compile_options(codec_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME codec COMMAND codec_test)
add_executable(spatial_sound_test tests/spatial_sound_test.cpp port/src/audio/spatial_aim.cpp port/src/audio/spatial_voice.cpp)
target_include_directories(spatial_sound_test PRIVATE port/include)
target_compile_options(spatial_sound_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME spatial_sound COMMAND spatial_sound_test)
add_executable(analog_test tests/analog_test.cpp port/src/platform/analog.cpp)
target_include_directories(analog_test PRIVATE port/include)
target_link_libraries(analog_test PRIVATE verdite)
target_compile_options(analog_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME analog COMMAND analog_test)
add_executable(settings_test tests/settings_test.cpp port/src/platform/settings.cpp
  port/src/platform/shortcut_keys.cpp
  port/src/platform/settings_file.cpp port/src/platform/key_bindings.cpp)
target_include_directories(settings_test PRIVATE port/include)
target_link_libraries(settings_test PRIVATE verdite cjson)
target_compile_options(settings_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME settings COMMAND settings_test)
add_executable(menu_pointer_test tests/menu_pointer_test.cpp port/src/platform/menu_pointer.cpp)
target_include_directories(menu_pointer_test PRIVATE port/include)
target_compile_options(menu_pointer_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME menu_pointer COMMAND menu_pointer_test)
add_executable(preview_drag_test tests/preview_drag_test.cpp port/src/platform/preview_drag.cpp)
target_include_directories(preview_drag_test PRIVATE port/include)
target_compile_options(preview_drag_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME preview_drag COMMAND preview_drag_test)
add_executable(picture_rect_test tests/picture_rect_test.cpp port/src/renderer/picture_rect.cpp)
target_include_directories(picture_rect_test PRIVATE port/include)
target_compile_options(picture_rect_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME picture_rect COMMAND picture_rect_test)
add_executable(settings_rows_test tests/settings_rows_test.cpp port/src/platform/settings_rows.cpp
  port/src/platform/shortcut_keys.cpp
  port/src/platform/settings.cpp port/src/platform/settings_file.cpp port/src/platform/key_bindings.cpp
  port/src/text/disc_text.cpp port/src/text/japanese_font.cpp port/src/text/japanese_words.cpp)
target_include_directories(settings_rows_test PRIVATE port/include)
target_link_libraries(settings_rows_test PRIVATE verdite cjson)
target_compile_options(settings_rows_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME settings_rows COMMAND settings_rows_test)
add_executable(mouse_look_test tests/mouse_look_test.cpp port/src/platform/mouse_look.cpp)
target_include_directories(mouse_look_test PRIVATE port/include)
target_compile_options(mouse_look_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME mouse_look COMMAND mouse_look_test)
add_executable(enemy_turn_test tests/enemy_turn_test.cpp port/src/platform/enemy_turn.cpp)
target_include_directories(enemy_turn_test PRIVATE port/include)
target_compile_options(enemy_turn_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME enemy_turn COMMAND enemy_turn_test)
add_executable(key_bindings_test tests/key_bindings_test.cpp port/src/platform/key_bindings.cpp)
target_include_directories(key_bindings_test PRIVATE port/include)
target_compile_options(key_bindings_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME key_bindings COMMAND key_bindings_test)
add_executable(map_key_test tests/map_key_test.cpp)
target_include_directories(map_key_test PRIVATE port/include)
target_compile_options(map_key_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME map_key COMMAND map_key_test)
add_executable(cursor_memory_test tests/cursor_memory_test.cpp port/src/platform/cursor_memory.cpp)
target_include_directories(cursor_memory_test PRIVATE port/include)
target_compile_options(cursor_memory_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME cursor_memory COMMAND cursor_memory_test)
add_executable(death_reload_test tests/death_reload_test.cpp)
target_include_directories(death_reload_test PRIVATE port/include)
target_compile_options(death_reload_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME death_reload COMMAND death_reload_test)
add_executable(crash_report_test tests/crash_report_test.cpp port/src/platform/crash_report.cpp ${KF_SYSTEM_SOURCES})
target_include_directories(crash_report_test PRIVATE port/include)
target_compile_options(crash_report_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME crash_report COMMAND crash_report_test)
add_executable(conversation_test tests/conversation_test.cpp port/src/platform/conversation.cpp)
target_include_directories(conversation_test PRIVATE port/include)
target_compile_options(conversation_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME conversation COMMAND conversation_test)
add_executable(hit_flash_test tests/hit_flash_test.cpp port/src/platform/hit_flash.cpp)
target_include_directories(hit_flash_test PRIVATE port/include)
target_compile_options(hit_flash_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME hit_flash COMMAND hit_flash_test)

add_executable(item_turn_test tests/item_turn_test.cpp port/src/platform/item_turn.cpp port/src/platform/gyro.cpp)
target_include_directories(item_turn_test PRIVATE port/include)
target_link_libraries(item_turn_test PRIVATE verdite)
target_compile_options(item_turn_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME item_turn COMMAND item_turn_test)

add_executable(menu_mouse_test tests/menu_mouse_test.cpp port/src/platform/menu_mouse.cpp)
target_include_directories(menu_mouse_test PRIVATE port/include)
target_link_libraries(menu_mouse_test PRIVATE SDL3::SDL3)
target_compile_options(menu_mouse_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME menu_mouse COMMAND menu_mouse_test)

add_executable(gyro_test tests/gyro_test.cpp port/src/platform/gyro.cpp)
target_include_directories(gyro_test PRIVATE port/include)
target_compile_options(gyro_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME gyro COMMAND gyro_test)

add_executable(bow_rumble_test tests/bow_rumble_test.cpp port/src/platform/bow_rumble.cpp port/src/platform/rumble_wave.cpp)
target_include_directories(bow_rumble_test PRIVATE port/include)
target_compile_options(bow_rumble_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME bow_rumble COMMAND bow_rumble_test)
add_executable(gear_compare_test tests/gear_compare_test.cpp port/src/platform/gear_compare.cpp)
target_include_directories(gear_compare_test PRIVATE port/include)
target_compile_options(gear_compare_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME gear_compare COMMAND gear_compare_test)
add_executable(noclip_test tests/noclip_test.cpp port/src/platform/noclip.cpp)
target_include_directories(noclip_test PRIVATE port/include)
target_compile_options(noclip_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME noclip COMMAND noclip_test)
add_executable(debug_data_test tests/debug_data_test.cpp port/src/platform/bookmarks.cpp port/src/platform/item_names.cpp)
target_include_directories(debug_data_test PRIVATE port/include)
target_link_libraries(debug_data_test PRIVATE cjson)
target_compile_options(debug_data_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME debug_data COMMAND debug_data_test)
add_executable(user_folder_test tests/user_folder_test.cpp port/src/platform/user_folder.cpp)
target_include_directories(user_folder_test PRIVATE port/include)
target_compile_options(user_folder_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME user_folder COMMAND user_folder_test)
add_executable(disc_test tests/disc_test.cpp port/src/runtime/disc.cpp port/src/platform/chd_source.cpp port/src/platform/disc_image.cpp port/src/platform/disc_choice.cpp)
target_include_directories(disc_test PRIVATE port/src/runtime port/include)
target_link_libraries(disc_test PRIVATE verdite_libchdr)
target_compile_options(disc_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME disc COMMAND disc_test)
add_executable(japanese_text_test tests/japanese_text_test.cpp port/src/platform/chd_source.cpp port/src/platform/disc_image.cpp
  port/src/text/character_map.cpp port/src/text/font_characters.cpp port/src/text/disc_text.cpp port/src/text/font.cpp port/src/text/japanese_font.cpp
  port/src/text/japanese_layer.cpp port/src/text/japanese_menu.cpp port/src/text/japanese_script.cpp
  port/src/text/japanese_words.cpp port/src/text/menu_text.cpp port/src/text/program_reader.cpp
  port/src/text/song_file.cpp)
target_include_directories(japanese_text_test PRIVATE port/include)
target_link_libraries(japanese_text_test PRIVATE cjson verdite_libchdr)
target_compile_options(japanese_text_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME japanese_text COMMAND japanese_text_test)
add_executable(disc_image_test tests/disc_image_test.cpp port/src/platform/chd_source.cpp port/src/platform/disc_image.cpp)
target_include_directories(disc_image_test PRIVATE port/include)
target_link_libraries(disc_image_test PRIVATE verdite_libchdr)
target_compile_options(disc_image_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME disc_image COMMAND disc_image_test)
# GAME's model heap, compiled as GAME compiles it (the patched decomp source).
add_executable(memory_arena_test tests/memory_arena_test.cpp)
target_include_directories(memory_arena_test PRIVATE
  ${CMAKE_SOURCE_DIR}/port/include/psx-sdk ${CMAKE_SOURCE_DIR}/port/include ${KF_SRC}/include ${KF_SRC})
target_compile_options(memory_arena_test PRIVATE
  -ffreestanding -nostdinc -isystem "${KF_COMPILER_RESOURCE_DIR}/include"
  -fno-exceptions -fwrapv -fno-strict-aliasing
  -Wno-deprecated-anon-enum-enum-conversion -Wno-c++23-extensions -Wno-writable-strings)
add_test(NAME memory_arena COMMAND memory_arena_test)
set_tests_properties(memory_arena PROPERTIES TIMEOUT 30) # the unpatched compaction walks forever

# libverdite's agent tests (doctest comes from the nix shell)
find_package(doctest CONFIG QUIET)
if(doctest_FOUND)
  add_executable(verdite_tests libverdite/tests/main.cpp libverdite/tests/agent.cpp
    libverdite/tests/frame_profile.cpp libverdite/tests/fuzz.cpp libverdite/tests/menu_model.cpp libverdite/tests/option_menu.cpp
    libverdite/tests/options.cpp libverdite/tests/quick_history.cpp libverdite/tests/setup.cpp libverdite/tests/state_file.cpp
    libverdite/tests/state_trace.cpp libverdite/tests/stick.cpp libverdite/tests/ui.cpp
    libverdite/tests/ui_keycaps.cpp)
  target_link_libraries(verdite_tests PRIVATE verdite verdite_ui verdite_rmlui doctest::doctest)
  target_compile_definitions(verdite_tests PRIVATE
    VERDITE_TEST_FONT="${CMAKE_SOURCE_DIR}/libverdite/res/fonts/Cabin-Regular.ttf")
  add_test(NAME libverdite COMMAND verdite_tests)

  add_executable(notices_test tests/notices_test.cpp port/src/interface/notices.cpp)
  target_include_directories(notices_test PRIVATE port/src/interface)
  target_link_libraries(notices_test PRIVATE doctest::doctest)
  target_compile_options(notices_test PRIVATE -Wall -Wextra -Werror)
  add_test(NAME notices COMMAND notices_test)

  add_executable(picture_ring_test tests/picture_ring_test.cpp)
  target_include_directories(picture_ring_test PRIVATE port/src/renderer)
  target_link_libraries(picture_ring_test PRIVATE kf_frontend doctest::doctest)
  target_compile_options(picture_ring_test PRIVATE -Wall -Wextra -Werror)
  add_test(NAME picture_ring COMMAND picture_ring_test)

  add_executable(picture_writer_test tests/picture_writer_test.cpp port/src/platform/picture_writer.cpp)
  target_include_directories(picture_writer_test PRIVATE port/include port/src/platform)
  target_link_libraries(picture_writer_test PRIVATE SDL3::SDL3 Threads::Threads doctest::doctest)
  target_compile_options(picture_writer_test PRIVATE -Wall -Wextra -Werror)
  add_test(NAME picture_writer COMMAND picture_writer_test)

  add_executable(theme_test tests/theme_test.cpp port/src/interface/theme.cpp)
  target_include_directories(theme_test PRIVATE port/include port/src/interface)
  target_link_libraries(theme_test PRIVATE doctest::doctest)
  target_compile_options(theme_test PRIVATE -Wall -Wextra -Werror)
  add_test(NAME theme COMMAND theme_test)

  add_executable(words_test tests/words_test.cpp port/src/interface/words.cpp
    port/src/interface/settings_options.cpp port/src/interface/setup_list.cpp port/src/interface/setup_spec.cpp
    port/src/platform/binding_rows.cpp port/src/platform/key_bindings.cpp port/src/platform/settings.cpp
    port/src/platform/settings_file.cpp port/src/platform/shortcut_keys.cpp)
  target_include_directories(words_test PRIVATE port/include port/src/interface)
  target_compile_definitions(words_test PRIVATE KF_WORDS="${CMAKE_SOURCE_DIR}/port/src/interface/res/words.txt")
  target_link_libraries(words_test PRIVATE verdite cjson doctest::doctest)
  target_compile_options(words_test PRIVATE -Wall -Wextra -Werror)
  add_test(NAME words COMMAND words_test)

  add_executable(settings_options_test tests/settings_options_test.cpp port/src/interface/settings_options.cpp
    port/src/platform/binding_rows.cpp port/src/platform/key_bindings.cpp port/src/platform/settings.cpp
    port/src/platform/settings_file.cpp port/src/platform/shortcut_keys.cpp)
  target_include_directories(settings_options_test PRIVATE port/include port/src/interface)
  target_link_libraries(settings_options_test PRIVATE verdite cjson doctest::doctest)
  target_compile_options(settings_options_test PRIVATE -Wall -Wextra -Werror)
  add_test(NAME settings_options COMMAND settings_options_test)

  add_executable(workbook_test tests/workbook_test.cpp port/src/platform/zip_entry.cpp port/src/text/disc_text.cpp
    port/src/text/font.cpp port/src/text/font_characters.cpp port/src/text/menu_text.cpp port/src/text/program_reader.cpp
    port/src/text/retranslation.cpp port/src/text/spreadsheet.cpp port/src/text/workbook.cpp)
  target_include_directories(workbook_test PRIVATE port/include)
  target_link_libraries(workbook_test PRIVATE verdite_libchdr doctest::doctest)
  target_compile_options(workbook_test PRIVATE -Wall -Wextra -Werror)
  add_test(NAME workbook COMMAND workbook_test)

  add_executable(text_test tests/text_test.cpp port/src/text/character_map.cpp port/src/text/font_characters.cpp port/src/text/disc_fonts.cpp port/src/text/disc_letters.cpp
    port/src/text/disc_text.cpp port/src/text/font.cpp port/src/text/hud_text.cpp port/src/text/letter_case.cpp
    port/src/text/menu_text.cpp port/src/text/picture_reader.cpp port/src/text/picture_text.cpp port/src/text/retranslation.cpp
    port/src/text/script.cpp)
  target_include_directories(text_test PRIVATE port/include)
  target_link_libraries(text_test PRIVATE cjson)
  target_compile_options(text_test PRIVATE -Wall -Wextra -Werror)
  add_test(NAME text COMMAND text_test)

  add_executable(area_map_test tests/area_map_test.cpp port/src/platform/area_plan.cpp
    port/src/platform/map_seen.cpp)
  target_include_directories(area_map_test PRIVATE port/include)
  target_link_libraries(area_map_test PRIVATE doctest::doctest)
  target_compile_options(area_map_test PRIVATE -Wall -Wextra -Werror)
  add_test(NAME area_map COMMAND area_map_test)

  # The panel's pages over the real debug tools; the test stands in for the game and the host.
  add_executable(debug_pages_test tests/debug_pages_test.cpp port/src/interface/debug_pages.cpp
    port/src/interface/rml.cpp port/src/platform/bookmarks.cpp port/src/platform/debug_tools.cpp
    port/src/platform/item_names.cpp port/src/platform/noclip.cpp)
  target_include_directories(debug_pages_test PRIVATE port/include port/src/interface)
  target_link_libraries(debug_pages_test PRIVATE verdite cjson SDL3::SDL3 doctest::doctest)
  target_compile_options(debug_pages_test PRIVATE -Wall -Wextra -Werror)
  add_test(NAME debug_pages COMMAND debug_pages_test)

  add_executable(profiler_view_test tests/profiler_view_test.cpp port/src/interface/profiler_view.cpp
    port/src/interface/rml.cpp)
  target_include_directories(profiler_view_test PRIVATE port/src/interface)
  target_link_libraries(profiler_view_test PRIVATE verdite_ui doctest::doctest)
  target_compile_options(profiler_view_test PRIVATE -Wall -Wextra -Werror)
  add_test(NAME profiler_view COMMAND profiler_view_test)

  add_executable(rumble_wave_test tests/rumble_wave_test.cpp port/src/platform/rumble_wave.cpp)
  target_include_directories(rumble_wave_test PRIVATE port/include)
  target_link_libraries(rumble_wave_test PRIVATE doctest::doctest)
  target_compile_options(rumble_wave_test PRIVATE -Wall -Wextra -Werror)
  add_test(NAME rumble_wave COMMAND rumble_wave_test)
  add_executable(language_choice_test tests/language_choice_test.cpp port/src/platform/language_choice.cpp)
  target_include_directories(language_choice_test PRIVATE port/include)
  target_link_libraries(language_choice_test PRIVATE doctest::doctest)
  target_compile_options(language_choice_test PRIVATE -Wall -Wextra -Werror)
  add_test(NAME language_choice COMMAND language_choice_test)
  add_executable(card_icon_test tests/card_icon_test.cpp port/src/platform/card_icon.cpp
    port/src/platform/desktop_entry.cpp port/src/platform/chd_source.cpp port/src/platform/disc_image.cpp)
  target_include_directories(card_icon_test PRIVATE port/include)
  target_link_libraries(card_icon_test PRIVATE verdite_libchdr doctest::doctest)
  target_compile_options(card_icon_test PRIVATE -Wall -Wextra -Werror)
  add_test(NAME card_icon COMMAND card_icon_test)
  add_executable(update_news_test tests/update_news_test.cpp port/src/platform/update_news.cpp)
  target_include_directories(update_news_test PRIVATE port/include)
  target_link_libraries(update_news_test PRIVATE cjson doctest::doctest)
  target_compile_options(update_news_test PRIVATE -Wall -Wextra -Werror)
  add_test(NAME update_news COMMAND update_news_test)
  add_executable(setup_spec_test tests/setup_spec_test.cpp port/src/interface/settings_options.cpp
    port/src/interface/setup_list.cpp port/src/interface/setup_spec.cpp
    port/src/platform/binding_rows.cpp port/src/platform/key_bindings.cpp port/src/platform/settings.cpp
    port/src/platform/settings_file.cpp port/src/platform/shortcut_keys.cpp)
  target_include_directories(setup_spec_test PRIVATE port/include port/src/interface)
  target_link_libraries(setup_spec_test PRIVATE verdite cjson doctest::doctest)
  target_compile_options(setup_spec_test PRIVATE -Wall -Wextra -Werror)
  add_test(NAME setup_spec COMMAND setup_spec_test)

  add_executable(renderer_test tests/renderer_test.cpp)
  target_include_directories(renderer_test PRIVATE port/src/renderer)
  target_link_libraries(renderer_test PRIVATE kf_frontend doctest::doctest)
  target_compile_options(renderer_test PRIVATE -Wall -Wextra -Werror)
  add_test(NAME renderer COMMAND renderer_test)

  add_executable(scene_recorder_test tests/scene_recorder_test.cpp port/src/runtime/scene_recorder.cpp)
  target_include_directories(scene_recorder_test PRIVATE port/src/runtime)
  target_link_libraries(scene_recorder_test PRIVATE kf_frontend doctest::doctest)
  target_compile_options(scene_recorder_test PRIVATE -Wall -Wextra -Werror)
  add_test(NAME scene_recorder COMMAND scene_recorder_test)

  add_executable(scrolling_textures_test tests/scrolling_textures_test.cpp port/src/runtime/scrolling_textures.cpp)
  target_include_directories(scrolling_textures_test PRIVATE port/src/runtime)
  target_link_libraries(scrolling_textures_test PRIVATE kf_frontend doctest::doctest)
  target_compile_options(scrolling_textures_test PRIVATE -Wall -Wextra -Werror)
  add_test(NAME scrolling_textures COMMAND scrolling_textures_test)

  add_executable(mirror_plane_test tests/mirror_plane_test.cpp port/src/runtime/mirror_plane.cpp)
  target_include_directories(mirror_plane_test PRIVATE port/src/runtime port/include)
  target_link_libraries(mirror_plane_test PRIVATE doctest::doctest)
  target_compile_options(mirror_plane_test PRIVATE -Wall -Wextra -Werror)
  add_test(NAME mirror_plane COMMAND mirror_plane_test)

  add_executable(effect_lights_test tests/effect_lights_test.cpp port/src/runtime/effect_glow.cpp
                 port/src/runtime/effect_lights.cpp)
  target_include_directories(effect_lights_test PRIVATE port/src/runtime)
  target_link_libraries(effect_lights_test PRIVATE kf_frontend doctest::doctest)
  target_compile_options(effect_lights_test PRIVATE -Wall -Wextra -Werror)
  add_test(NAME effect_lights COMMAND effect_lights_test)
  add_executable(shortcuts_test tests/shortcuts_test.cpp port/src/platform/loadout.cpp port/src/platform/pad_layout.cpp
    port/src/platform/shortcut_keys.cpp port/src/platform/cross_look.cpp port/src/platform/spell_crystal.cpp
    port/src/platform/icon_pose.cpp port/src/runtime/card_packets.cpp)
  target_include_directories(shortcuts_test PRIVATE port/include port/src/runtime)
  target_link_libraries(shortcuts_test PRIVATE doctest::doctest)
  target_compile_options(shortcuts_test PRIVATE -Wall -Wextra -Werror)
  add_test(NAME shortcuts COMMAND shortcuts_test)

  add_executable(water_field_test tests/water_field_test.cpp port/src/runtime/water_field.cpp)
  target_include_directories(water_field_test PRIVATE port/src/runtime port/include)
  target_link_libraries(water_field_test PRIVATE doctest::doctest)
  target_compile_options(water_field_test PRIVATE -Wall -Wextra -Werror)
  add_test(NAME water_field COMMAND water_field_test)

  add_executable(display_picture_test tests/display_picture_test.cpp port/src/runtime/display_picture.cpp)
  target_include_directories(display_picture_test PRIVATE port/src/runtime)
  target_link_libraries(display_picture_test PRIVATE kf_frontend doctest::doctest)
  target_compile_options(display_picture_test PRIVATE -Wall -Wextra -Werror)
  add_test(NAME display_picture COMMAND display_picture_test)

  # The Vulkan backend offscreen on the host's GPU and on its software driver, with the validation
  # layers on: any validation error fails it. 77: no such device, skipped. Host layers that insert
  # themselves (overlays, frame generators) stay out, and leaks are not looked for: the drivers' own
  # are reported, and a leaked Vulkan object is a validation error.
  add_executable(vulkan_test tests/vulkan_test.cpp)
  target_include_directories(vulkan_test PRIVATE port/src/renderer)
  target_link_libraries(vulkan_test PRIVATE kf_vulkan kf_frontend doctest::doctest)
  target_compile_options(vulkan_test PRIVATE -Wall -Wextra -Werror)
  set(KF_HOST_LIBRARY_PATH /usr/lib64 CACHE PATH "Where the host's libvulkan.so.1 is, for the Vulkan tests")
  foreach(device gpu llvmpipe)
    add_test(NAME vulkan_${device} COMMAND vulkan_test)
    set(environment KF_VK_VALIDATION=1 LD_LIBRARY_PATH=${KF_HOST_LIBRARY_PATH} VK_LOADER_LAYERS_DISABLE=~implicit~
      ASAN_OPTIONS=detect_leaks=0)
    if(device STREQUAL llvmpipe)
      list(APPEND environment KF_VK_DEVICE=llvmpipe)
    endif()
    set_tests_properties(vulkan_${device} PROPERTIES ENVIRONMENT "${environment}" SKIP_RETURN_CODE 77
      FAIL_REGULAR_EXPRESSION "\\[vulkan\\] error")
  endforeach()

  add_executable(word_size_test tests/word_size_test.cpp)
  target_include_directories(word_size_test PRIVATE port/include ${KF_SRC}/include)
  target_link_libraries(word_size_test PRIVATE doctest::doctest)
  target_compile_options(word_size_test PRIVATE -Wall -Wextra -Werror)
  add_test(NAME word_size COMMAND word_size_test)
  add_executable(frame_schedule_test tests/frame_schedule_test.cpp port/src/platform/frame_schedule.cpp)
  target_include_directories(frame_schedule_test PRIVATE port/include)
  target_link_libraries(frame_schedule_test PRIVATE doctest::doctest)
  target_compile_options(frame_schedule_test PRIVATE -Wall -Wextra -Werror)
  add_test(NAME frame_schedule COMMAND frame_schedule_test)

  add_executable(far_cells_test tests/far_cells_test.cpp port/src/platform/far_cells.cpp)
  target_link_libraries(far_cells_test PRIVATE kf_frontend doctest::doctest)
  target_compile_options(far_cells_test PRIVATE -Wall -Wextra -Werror)
  add_test(NAME far_cells COMMAND far_cells_test)

  add_executable(look_lead_test tests/look_lead_test.cpp port/src/platform/look_lead.cpp)
  target_link_libraries(look_lead_test PRIVATE kf_frontend doctest::doctest)
  target_compile_options(look_lead_test PRIVATE -Wall -Wextra -Werror)
  add_test(NAME look_lead COMMAND look_lead_test)
endif()
