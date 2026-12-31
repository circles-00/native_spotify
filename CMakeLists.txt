cmake_minimum_required(VERSION 3.20)
if(NOT DEFINED NATIVE_VERSION)
  file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" NATIVE_VERSION LIMIT_COUNT 1)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")
endif()

# NOTE: Release builds may carry a prerelease suffix (0.34.0-beta.3). CMake
# project versions must be numeric, so the project uses the core version.
if(NOT NATIVE_VERSION MATCHES "^([0-9]+\\.[0-9]+\\.[0-9]+)(-(alpha|beta)\\.[0-9]+)?$")
  message(FATAL_ERROR "NATIVE_VERSION must look like 1.2.3 or 1.2.3-beta.4, got '${NATIVE_VERSION}'")
endif()
set(NATIVE_VERSION_CORE "${CMAKE_MATCH_1}")
project(native_spotify VERSION ${NATIVE_VERSION_CORE} LANGUAGES C)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
option(ENABLE_SANITIZERS "Enable address/undefined sanitizers" OFF)
option(ENABLE_SPOTIFY_BRIDGE "Enable the librespot Rust bridge (Listening Activity, Spotify radio)" ON)
option(ENABLE_WAYLAND "Enable native Wayland support on Linux" ON)

add_library(yyjson STATIC vendor/yyjson/yyjson.c)
target_include_directories(yyjson PUBLIC vendor/yyjson)
target_compile_definitions(yyjson PRIVATE YYJSON_DISABLE_UTILS=1)

add_library(qrcodegen STATIC vendor/qrcodegen/qrcodegen.c)
target_include_directories(qrcodegen PUBLIC vendor/qrcodegen)

add_library(core STATIC
  src/core/core.c
  src/core/qr.c
  src/core/catalog.c
  src/core/collection.c
  src/core/browse.c
  src/core/browse_parse.c
  src/core/browse_rank.c
  src/core/browse_text.c
  src/core/browse_cache.c
  src/core/recommend.c
  src/core/recommend_pool.c
  src/core/recommend_rank.c
  src/core/player.c
  src/core/lyrics.c
  src/core/lyrics_yaml.c
  src/core/friends.c
  src/core/credits.c
  src/core/shazam.c
  src/core/shazam_dsp.c
  src/core/api.c
  src/core/api_catalog.c
  src/core/api_player.c
  src/core/api_radio.c
  src/core/spotify_bridge.c
  src/core/spotify_bridge_playlists.c
  src/core/spotify_bridge_profile.c
  src/core/spotify_bridge_search.c
  src/core/app_profile_social.c
  src/core/profile_top.c
  src/core/playlist_source.c
  src/core/playlist_source_spclient.c
  src/core/playlist_source_webapi.c
  src/core/playlist_track_cache.c
  src/core/rec_provider.c
  src/core/rec_provider_crawl.c
  src/core/rec_crawl_playlists.c
  src/core/rec_provider_station.c
  src/core/api_recommend.c
  src/core/api_playlist.c
  src/core/artwork.c
  src/core/engine.c
  src/core/app.c
  src/core/app_settings.c
  src/core/app_restore.c
  src/core/app_commands.c
  src/core/app_poll.c
  src/core/app_items.c
  src/core/app_view.c
  src/core/app_cache.c
  src/core/app_collection.c
  src/core/app_content.c
  src/core/app_home.c
  src/core/app_library.c
  src/core/app_likes.c
  src/core/app_liked_sync.c
  src/core/liked_set.c
  src/core/app_mixes.c
  src/core/app_navigation.c
  src/core/app_playlists.c
  src/core/app_preview.c
  src/core/app_seeds.c
  src/core/app_tracks.c
  src/core/app_queue.c
  src/core/app_workers.c
  src/core/announcements.c
  src/core/app_announcements.c
  src/core/app_worker_lanes.c
  src/core/app_messages.c
  src/core/chat.c
  src/core/app_chat.c
  src/core/app_jam.c
  src/core/app_shared_queue.c
  src/core/app_chat_worker.c
  src/core/app_worker_updates.c
  src/core/app_worker_player.c
  src/platform/loopback.c
)
include(cmake/Announcements.cmake)
configure_announcements(core)
target_include_directories(core PUBLIC src src/core src/platform)
target_link_libraries(core PUBLIC yyjson qrcodegen)

set(EMBEDDED_INTER_REGULAR "${CMAKE_CURRENT_BINARY_DIR}/inter_regular_ttf.c")
set(EMBEDDED_INTER_BOLD "${CMAKE_CURRENT_BINARY_DIR}/inter_bold_ttf.c")

add_custom_command(
  OUTPUT "${EMBEDDED_INTER_REGULAR}"
  COMMAND ${CMAKE_COMMAND}
    -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/assets/Inter-Regular.ttf
    -DOUTPUT=${EMBEDDED_INTER_REGULAR}
    -DSYMBOL=inter_regular_ttf
    -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_font.cmake
  DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/Inter-Regular.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_font.cmake"
  VERBATIM
)

add_custom_command(
  OUTPUT "${EMBEDDED_INTER_BOLD}"
  COMMAND ${CMAKE_COMMAND}
    -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/assets/Inter-Bold.ttf
    -DOUTPUT=${EMBEDDED_INTER_BOLD}
    -DSYMBOL=inter_bold_ttf
    -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_font.cmake
  DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/Inter-Bold.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_font.cmake"
  VERBATIM
)

add_library(presentation STATIC
  src/ui/controller.c
  src/ui/scene.c
  src/ui/scene_geometry.c
  src/ui/scene_lists.c
  src/ui/scene_layout.c
  src/ui/scene_actions.c
  src/ui/scene_controls.c
  src/ui/scene_dialogs.c
  src/ui/scene_navigation.c
  src/ui/scene_input.c
  src/ui/scene_text.c
  src/ui/scene_keys.c
  src/ui/scene_widgets.c
  src/ui/scene_sidebar.c
  src/ui/create_dialog.c
  src/ui/jam_ui.c
  src/ui/panel_jam.c
  src/ui/list_scene.c
  src/ui/scene_chrome.c
  src/ui/scene_auth.c
  src/ui/scene_overlays.c
  src/ui/credits_dialog.c
  src/ui/scene_draw.c
  src/ui/search_scene.c
  src/ui/home_scene.c
  src/ui/panel_devices.c
  src/ui/panel_scene.c
  src/ui/panel_friends.c
  src/ui/panel_chat.c
  src/ui/panel_chat_thread.c
  src/ui/panel_chat_shares.c
  src/ui/panel_chat_compose.c
  src/ui/panel_chat_recipients.c
  src/ui/share_dialog.c
  src/ui/lyrics_scene.c
  src/ui/mini_player.c
  src/ui/collection_scene.c
  src/ui/profile_scene.c
  src/ui/profile_scene_pin.c
  src/ui/profile_top_scene.c
  src/ui/profile_playlist_scene.c
  src/ui/profile_people_scene.c
  src/ui/settings_scene.c
  src/ui/builder_scene.c
  src/ui/builder_layout.c
  src/ui/builder_draw.c
  src/ui/scroll.c
  src/ui/frame_pacing.c
  src/ui/icons.c
  src/ui/canvas_raster.c
  src/ui/raster_shapes.c
  src/ui/raster_image.c
  src/ui/artwork_cache.c
  src/ui/artwork_disk.c
  src/ui/artwork_store.c
  "${EMBEDDED_INTER_REGULAR}"
  "${EMBEDDED_INTER_BOLD}"
)
target_include_directories(presentation PUBLIC src/ui)
target_link_libraries(presentation PUBLIC core)

if(WIN32)
  target_sources(core PRIVATE src/platform/win32_system.c src/platform/win32_image.c
    src/platform/win32_engine.c src/platform/win32_data_dir.c)
  target_compile_definitions(core PUBLIC UNICODE _UNICODE WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0a00)
  target_link_libraries(core PUBLIC winhttp bcrypt advapi32 shell32 ws2_32 ole32 windowscodecs uuid winmm)

  if(ENABLE_SPOTIFY_BRIDGE)
    set(SPOTIFY_BRIDGE_WIN_GNU_LIB
        "${CMAKE_CURRENT_SOURCE_DIR}/rust/spotify_bridge/target/x86_64-pc-windows-gnu/release/libspotify_bridge.a")
    set(SPOTIFY_BRIDGE_WIN_MSVC_LIB
        "${CMAKE_CURRENT_SOURCE_DIR}/rust/spotify_bridge/target/release/spotify_bridge.lib")

    if(EXISTS "${SPOTIFY_BRIDGE_WIN_GNU_LIB}")
      target_compile_definitions(core PRIVATE HAVE_SPOTIFY_BRIDGE=1)
      target_link_libraries(core PUBLIC
        "${SPOTIFY_BRIDGE_WIN_GNU_LIB}"
        unwind crypt32 secur32 ncrypt ntdll userenv iphlpapi powrprof psapi pdh netapi32 oleaut32 propsys
      )
    elseif(EXISTS "${SPOTIFY_BRIDGE_WIN_MSVC_LIB}")
      target_compile_definitions(core PRIVATE HAVE_SPOTIFY_BRIDGE=1)
      target_link_libraries(core PUBLIC
        "${SPOTIFY_BRIDGE_WIN_MSVC_LIB}"
        crypt32 secur32 ncrypt ntdll userenv iphlpapi powrprof psapi pdh netapi32 oleaut32 propsys
      )
    else()
      message(FATAL_ERROR
        "ENABLE_SPOTIFY_BRIDGE is ON, but the Windows bridge library was not found. "
        "Expected ${SPOTIFY_BRIDGE_WIN_GNU_LIB} or ${SPOTIFY_BRIDGE_WIN_MSVC_LIB}. "
        "Build rust/spotify_bridge first (see docs/BUILDING.md), or pass -DENABLE_SPOTIFY_BRIDGE=OFF "
        "to build without Listening Activity, Messages and Spotify radio.")
    endif()
  endif()
  set(NATIVE_UI
    src/platform/win32_window.c
    src/platform/win32_input.c
    src/platform/win32_frame.c
    src/platform/win32_mini.c
    src/platform/win32_canvas.c
    src/platform/win32_canvas_text.c
    src/platform/win32_canvas_buffer.c
    src/platform/win32_media.c
  )
  set(NATIVE_RC "${CMAKE_CURRENT_BINARY_DIR}/native_spotify.rc")
  configure_file(cmake/native_spotify.rc.in "${NATIVE_RC}" @ONLY)

  if(ZIG_EXECUTABLE)
    find_program(LLVM_WINDRES NAMES llvm-windres x86_64-w64-mingw32-windres windres)
    if(LLVM_WINDRES)
      set(NATIVE_RES "${CMAKE_CURRENT_BINARY_DIR}/native_spotify_res.o")
      add_custom_command(
        OUTPUT "${NATIVE_RES}"
        COMMAND "${LLVM_WINDRES}" --target=pe-x86-64 "${NATIVE_RC}" -O coff -o "${NATIVE_RES}"
        DEPENDS "${NATIVE_RC}" "${CMAKE_CURRENT_SOURCE_DIR}/assets/native_spotify.ico"
        VERBATIM
      )
      list(APPEND NATIVE_UI "${NATIVE_RES}")
    endif()
  else()
    list(APPEND NATIVE_UI "${NATIVE_RC}")
  endif()

  add_executable(native_spotify WIN32 src/main.c ${NATIVE_UI})
  target_link_libraries(native_spotify PRIVATE presentation gdi32 user32 msimg32 dwmapi)

  if(ZIG_EXECUTABLE)
    target_link_options(native_spotify PRIVATE -Wl,--subsystem,windows -Wl,--stack,8388608)
  elseif(MSVC)
    target_link_options(native_spotify PRIVATE /STACK:8388608)
  endif()
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  find_package(PkgConfig REQUIRED)

  pkg_check_modules(PLATFORM REQUIRED IMPORTED_TARGET libcurl openssl gio-2.0)
  pkg_check_modules(UI REQUIRED IMPORTED_TARGET x11 xext xrandr cairo pangocairo fontconfig)
  pkg_check_modules(WEBP QUIET IMPORTED_TARGET libwebp)
  find_package(JPEG REQUIRED)
  find_package(PNG REQUIRED)

  find_package(Threads REQUIRED)

  target_sources(core PRIVATE src/platform/posix_common.c src/platform/linux_system.c src/platform/linux_image.c src/platform/linux_engine.c)
  target_link_libraries(core PUBLIC PkgConfig::PLATFORM Threads::Threads JPEG::JPEG PNG::PNG)
  target_link_libraries(presentation PUBLIC m)

  if(WEBP_FOUND)
    target_compile_definitions(core PRIVATE HAVE_LIBWEBP=1)
    target_link_libraries(core PUBLIC PkgConfig::WEBP)
  endif()

  if(ENABLE_SPOTIFY_BRIDGE)
    find_program(CARGO_EXECUTABLE NAMES cargo)
    set(SPOTIFY_BRIDGE_MANIFEST "${CMAKE_CURRENT_SOURCE_DIR}/rust/spotify_bridge/Cargo.toml")
    set(SPOTIFY_BRIDGE_LIB "${CMAKE_CURRENT_SOURCE_DIR}/rust/spotify_bridge/target/release/libspotify_bridge.a")
    file(GLOB SPOTIFY_BRIDGE_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/rust/spotify_bridge/src/*.rs")

    if(CARGO_EXECUTABLE AND EXISTS "${SPOTIFY_BRIDGE_MANIFEST}")
      add_custom_command(
        OUTPUT "${SPOTIFY_BRIDGE_LIB}"
        COMMAND "${CARGO_EXECUTABLE}" build --release --locked --manifest-path "${SPOTIFY_BRIDGE_MANIFEST}"
        DEPENDS
          "${SPOTIFY_BRIDGE_MANIFEST}"
          ${SPOTIFY_BRIDGE_SOURCES}
        COMMENT "Building Rust librespot spotify_bridge static library"
        VERBATIM
      )
      add_custom_target(spotify_bridge_build DEPENDS "${SPOTIFY_BRIDGE_LIB}")
      add_dependencies(core spotify_bridge_build)
      target_compile_definitions(core PRIVATE HAVE_SPOTIFY_BRIDGE=1)
      target_link_libraries(core PUBLIC "${SPOTIFY_BRIDGE_LIB}" ${CMAKE_DL_LIBS} m)
    endif()
  endif()

  set(NATIVE_UI
    src/platform/linux_backend.c
    src/platform/linux_keys.c
    src/platform/linux_window.c
    src/platform/linux_input.c
    src/platform/linux_mini.c
    src/platform/linux_canvas.c
    src/platform/linux_media.c
    src/platform/linux_media_controls.c
    src/platform/linux_media_state.c
  )

  set(HAVE_WAYLAND_BACKEND FALSE)

  if(ENABLE_WAYLAND)
    pkg_check_modules(WAYLAND QUIET IMPORTED_TARGET wayland-client wayland-cursor xkbcommon)
    find_program(WAYLAND_SCANNER NAMES wayland-scanner)

    if(WAYLAND_FOUND AND WAYLAND_SCANNER)
      set(HAVE_WAYLAND_BACKEND TRUE)
      set(WL_GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/wayland-protocols")
      file(MAKE_DIRECTORY "${WL_GEN_DIR}")

      set(WL_PROTOCOLS
        xdg-shell
        viewporter
        xdg-decoration-unstable-v1
        fractional-scale-v1
        cursor-shape-v1
        tablet-unstable-v2
        xdg-activation-v1
        xdg-toplevel-icon-v1
      )

      set(WL_PROTOCOL_SOURCES)
      set(WL_PROTOCOL_HEADERS)

      foreach(proto ${WL_PROTOCOLS})
        set(xml "${CMAKE_CURRENT_SOURCE_DIR}/vendor/wayland-protocols/${proto}.xml")
        set(hdr "${WL_GEN_DIR}/${proto}-client-protocol.h")
        set(src "${WL_GEN_DIR}/${proto}-protocol.c")

        add_custom_command(
          OUTPUT "${hdr}"
          COMMAND "${WAYLAND_SCANNER}" client-header "${xml}" "${hdr}"
          DEPENDS "${xml}"
          VERBATIM
        )
        add_custom_command(
          OUTPUT "${src}"
          COMMAND "${WAYLAND_SCANNER}" private-code "${xml}" "${src}"
          DEPENDS "${xml}" "${hdr}"
          VERBATIM
        )

        list(APPEND WL_PROTOCOL_HEADERS "${hdr}")
        list(APPEND WL_PROTOCOL_SOURCES "${src}")
      endforeach()

      add_library(wayland_protocols STATIC ${WL_PROTOCOL_SOURCES} ${WL_PROTOCOL_HEADERS})
      target_include_directories(wayland_protocols PUBLIC "${WL_GEN_DIR}")
      target_link_libraries(wayland_protocols PUBLIC PkgConfig::WAYLAND)

      list(APPEND NATIVE_UI
        src/platform/linux_wl_shm.c
        src/platform/linux_wl_registry.c
        src/platform/linux_wl_clipboard.c
        src/platform/linux_wl_pointer.c
        src/platform/linux_wl_keyboard.c
        src/platform/linux_wl_csd.c
        src/platform/linux_wl_mini.c
        src/platform/linux_wl_window.c
      )
    else()
      message(STATUS "Wayland client libraries or wayland-scanner not found; building Linux X11 backend only")
    endif()
  endif()

  add_executable(native_spotify src/main.c ${NATIVE_UI})
  target_link_libraries(native_spotify PRIVATE presentation PkgConfig::UI)

  if(HAVE_WAYLAND_BACKEND)
    target_compile_definitions(native_spotify PRIVATE HAVE_WAYLAND=1)
    target_link_libraries(native_spotify PRIVATE wayland_protocols)
  endif()
else()
  message(FATAL_ERROR "Frontends implemented: Windows and Linux. macOS adapter is not implemented yet.")
endif()

install(TARGETS native_spotify RUNTIME DESTINATION .)
install(FILES README.md LICENSE THIRD_PARTY_NOTICES.md DESTINATION .)
install(FILES vendor/yyjson/LICENSE DESTINATION licenses RENAME yyjson-LICENSE)
install(FILES vendor/qrcodegen/LICENSE DESTINATION licenses RENAME qrcodegen-LICENSE)
install(FILES vendor/wayland-protocols/LICENSE DESTINATION licenses RENAME wayland-protocols-LICENSE)
install(FILES assets/Inter-LICENSE.txt DESTINATION licenses RENAME Inter-LICENSE.txt)
install(DIRECTORY docs DESTINATION .)
set(CPACK_PACKAGE_NAME "Native Spotify")
set(CPACK_PACKAGE_VENDOR "Native Spotify contributors")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_INSTALL_DIRECTORY "Native Spotify")
set(CPACK_GENERATOR ZIP)
set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY ON)
set(CPACK_PACKAGE_FILE_NAME "native-spotify-${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}")

# NOTE: Windows also gets a per-machine NSIS installer with Start menu and
# uninstall entries when makensis is available (it is on GitHub runners).
if(WIN32)
  find_program(NATIVE_MAKENSIS makensis)

  if(NATIVE_MAKENSIS)
    list(APPEND CPACK_GENERATOR NSIS)
    set(CPACK_NSIS_DISPLAY_NAME "Native Spotify")
    set(CPACK_NSIS_PACKAGE_NAME "Native Spotify")
    set(CPACK_NSIS_MUI_ICON "${CMAKE_CURRENT_SOURCE_DIR}/assets/native_spotify.ico")
    set(CPACK_NSIS_MUI_UNIICON "${CMAKE_CURRENT_SOURCE_DIR}/assets/native_spotify.ico")
    set(CPACK_NSIS_INSTALLED_ICON_NAME "native_spotify.exe")
    set(CPACK_NSIS_EXECUTABLES_DIRECTORY ".")
    set(CPACK_PACKAGE_EXECUTABLES "native_spotify;Native Spotify")
    set(CPACK_CREATE_DESKTOP_LINKS "native_spotify")
    set(CPACK_NSIS_MUI_FINISHPAGE_RUN "native_spotify.exe")
    set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL ON)
    set(CPACK_NSIS_URL_INFO_ABOUT "https://github.com/circles-00/native_spotify")
    set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")
  endif()
endif()

include(CPack)

if(MSVC)
  target_compile_options(core PUBLIC /utf-8)
  target_compile_options(core PRIVATE /W4)
  target_compile_options(native_spotify PRIVATE /W4)
  target_compile_options(presentation PRIVATE /W4)
else()
  foreach(target core presentation native_spotify)
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Werror)
  endforeach()

  if(ENABLE_SANITIZERS)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)

    foreach(target core yyjson qrcodegen presentation native_spotify)
      target_compile_options(${target} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    endforeach()

    target_link_options(native_spotify PRIVATE -fsanitize=address,undefined)
  endif()
endif()

include(CTest)

if(BUILD_TESTING)
  find_package(Python3 COMPONENTS Interpreter)

  if(Python3_Interpreter_FOUND)
    add_test(NAME release_version_tests
             COMMAND Python3::Interpreter -I "${CMAKE_CURRENT_SOURCE_DIR}/tests/release_version_tests.py")
  endif()

  add_executable(announcement_tests tests/announcement_tests.c)
  target_link_libraries(announcement_tests PRIVATE core)
  add_test(NAME announcement_tests COMMAND announcement_tests)

  add_executable(core_tests tests/core_tests.c)
  target_link_libraries(core_tests PRIVATE core)
  add_test(NAME core_tests COMMAND core_tests)
  set_tests_properties(core_tests PROPERTIES TIMEOUT 15)

  add_executable(content_tests tests/content_tests.c)
  target_link_libraries(content_tests PRIVATE core)
  add_test(NAME content_tests COMMAND content_tests)

  add_executable(liked_set_tests tests/liked_set_tests.c)
  target_link_libraries(liked_set_tests PRIVATE core)
  add_test(NAME liked_set_tests COMMAND liked_set_tests)

  add_executable(browse_tests tests/browse_tests.c)
  target_link_libraries(browse_tests PRIVATE core)
  add_test(NAME browse_tests COMMAND browse_tests)

  add_executable(playlist_cache_tests tests/playlist_cache_tests.c tests/test_storage.c)
  target_include_directories(playlist_cache_tests PRIVATE tests)
  target_link_libraries(playlist_cache_tests PRIVATE core)
  add_test(NAME playlist_cache_tests COMMAND playlist_cache_tests)

  add_executable(profile_top_tests tests/profile_top_tests.c)
  target_link_libraries(profile_top_tests PRIVATE core)
  add_test(NAME profile_top_tests COMMAND profile_top_tests)

  add_executable(spotify_refresh_tests tests/spotify_refresh_tests.c)
  target_link_libraries(spotify_refresh_tests PRIVATE core)
  add_test(NAME spotify_refresh_tests COMMAND spotify_refresh_tests)

  add_executable(app_dispatch_tests tests/app_dispatch_tests.c tests/test_storage.c)
  target_link_libraries(app_dispatch_tests PRIVATE core)
  add_test(NAME app_dispatch_tests COMMAND app_dispatch_tests)

  add_executable(player_tests tests/player_tests.c)
  target_link_libraries(player_tests PRIVATE core)
  add_test(NAME player_tests COMMAND player_tests)

  add_executable(artwork_tests tests/artwork_tests.c)
  target_link_libraries(artwork_tests PRIVATE core)
  add_test(NAME artwork_tests COMMAND artwork_tests)

  add_executable(chat_tests tests/chat_tests.c)
  target_link_libraries(chat_tests PRIVATE core)
  add_test(NAME chat_tests COMMAND chat_tests)

  add_executable(shazam_tests tests/shazam_tests.c)
  target_link_libraries(shazam_tests PRIVATE core)
  add_test(NAME shazam_tests COMMAND shazam_tests)

  add_executable(artwork_store_tests tests/artwork_store_tests.c)
  target_link_libraries(artwork_store_tests PRIVATE presentation)
  add_test(NAME artwork_store_tests COMMAND artwork_store_tests)

  add_executable(artwork_disk_tests tests/artwork_disk_tests.c tests/test_storage.c)
  target_link_libraries(artwork_disk_tests PRIVATE presentation)
  add_test(NAME artwork_disk_tests COMMAND artwork_disk_tests)

  add_executable(engine_tests tests/engine_tests.c)
  target_link_libraries(engine_tests PRIVATE core)
  add_test(NAME engine_tests COMMAND engine_tests)
  set_tests_properties(engine_tests PROPERTIES TIMEOUT 30)

  # Compile the intro renderer with a fixed animation clock for the golden frames.
  add_executable(scene_draw_tests tests/scene_draw_tests.c src/ui/scene_auth.c)
  target_compile_definitions(scene_draw_tests PRIVATE platform_milliseconds=fixture_milliseconds)
  target_link_libraries(scene_draw_tests PRIVATE presentation)
  add_test(NAME scene_draw_tests COMMAND scene_draw_tests)

  add_executable(interaction_tests tests/interaction_tests.c tests/test_storage.c ${NATIVE_UI})
  target_link_libraries(interaction_tests PRIVATE presentation)

  if(WIN32)
    target_link_libraries(interaction_tests PRIVATE gdi32 user32 msimg32 dwmapi)

    # NOTE: Test fixtures exceed Windows default 1 MiB stack.
    if(MSVC)
      target_link_options(interaction_tests PRIVATE /STACK:8388608)
    else()
      target_link_options(interaction_tests PRIVATE -Wl,--stack,8388608)
    endif()
  else()
    target_link_libraries(interaction_tests PRIVATE PkgConfig::UI)

    if(HAVE_WAYLAND_BACKEND)
      target_compile_definitions(interaction_tests PRIVATE HAVE_WAYLAND=1)
      target_link_libraries(interaction_tests PRIVATE wayland_protocols)
    endif()
  endif()

  add_test(NAME interaction_tests COMMAND interaction_tests)
  set_tests_properties(interaction_tests PROPERTIES TIMEOUT 15)

  add_executable(profile_scene_tests tests/profile_scene_tests.c tests/test_storage.c ${NATIVE_UI})
  target_link_libraries(profile_scene_tests PRIVATE presentation)

  if(WIN32)
    target_link_libraries(profile_scene_tests PRIVATE gdi32 user32 msimg32 dwmapi)

    if(MSVC)
      target_link_options(profile_scene_tests PRIVATE /STACK:8388608)
    else()
      target_link_options(profile_scene_tests PRIVATE -Wl,--stack,8388608)
    endif()
  else()
    target_link_libraries(profile_scene_tests PRIVATE PkgConfig::UI)

    if(HAVE_WAYLAND_BACKEND)
      target_compile_definitions(profile_scene_tests PRIVATE HAVE_WAYLAND=1)
      target_link_libraries(profile_scene_tests PRIVATE wayland_protocols)
    endif()
  endif()

  add_test(NAME profile_scene_tests COMMAND profile_scene_tests)
  set_tests_properties(profile_scene_tests PROPERTIES TIMEOUT 20)

  foreach(target announcement_tests spotify_refresh_tests app_dispatch_tests core_tests content_tests browse_tests player_tests artwork_tests shazam_tests artwork_store_tests artwork_disk_tests engine_tests interaction_tests scene_draw_tests profile_top_tests profile_scene_tests)
    if(MSVC)
      target_compile_options(${target} PRIVATE /W4)
    else()
      target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Werror)
    endif()
  endforeach()
endif()
