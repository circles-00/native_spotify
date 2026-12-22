cmake_minimum_required(VERSION 3.22)
project(native_spotify_android LANGUAGES C)
set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(repo ${CMAKE_CURRENT_SOURCE_DIR}/../../../../..)

add_library(native_spotify_android SHARED
    bridge.c
    bridge_messages.c
    bridge_playback.c
    bridge_catalog.c
    bridge_recommend.c
    bridge_snapshot.c
    ${repo}/src/core/core.c
    ${repo}/src/core/catalog.c
    ${repo}/src/core/collection.c
    ${repo}/src/core/browse.c
    ${repo}/src/core/browse_parse.c
    ${repo}/src/core/browse_rank.c
    ${repo}/src/core/browse_text.c
    ${repo}/src/core/browse_cache.c
    ${repo}/src/core/recommend.c
    ${repo}/src/core/recommend_pool.c
    ${repo}/src/core/recommend_rank.c
    ${repo}/src/core/player.c
    ${repo}/src/core/lyrics.c
    ${repo}/src/core/lyrics_yaml.c
    ${repo}/src/core/friends.c
    ${repo}/src/core/credits.c
    ${repo}/src/core/shazam.c
    ${repo}/src/core/shazam_dsp.c
    ${repo}/src/core/api.c
    ${repo}/src/core/api_catalog.c
    ${repo}/src/core/api_player.c
    ${repo}/src/core/api_radio.c
    ${repo}/src/core/spotify_bridge.c
    ${repo}/src/core/spotify_bridge_playlists.c
    ${repo}/src/core/spotify_bridge_profile.c
    ${repo}/src/core/spotify_bridge_search.c
    ${repo}/src/core/app_profile_social.c
    ${repo}/src/core/profile_top.c
    ${repo}/src/core/playlist_source.c
    ${repo}/src/core/playlist_source_spclient.c
    ${repo}/src/core/playlist_source_webapi.c
    ${repo}/src/core/playlist_track_cache.c
    ${repo}/src/core/rec_provider.c
    ${repo}/src/core/rec_provider_crawl.c
    ${repo}/src/core/rec_crawl_playlists.c
    ${repo}/src/core/rec_provider_station.c
    ${repo}/src/core/api_recommend.c
    ${repo}/src/core/api_playlist.c
    ${repo}/src/core/artwork.c
    ${repo}/src/core/engine.c
    ${repo}/src/core/app.c
    ${repo}/src/core/app_settings.c
    ${repo}/src/core/app_restore.c
    ${repo}/src/core/app_commands.c
    ${repo}/src/core/app_poll.c
    ${repo}/src/core/app_items.c
    ${repo}/src/core/app_view.c
    ${repo}/src/core/app_cache.c
    ${repo}/src/core/app_collection.c
    ${repo}/src/core/app_content.c
    ${repo}/src/core/app_home.c
    ${repo}/src/core/app_library.c
    ${repo}/src/core/app_likes.c
    ${repo}/src/core/app_liked_sync.c
    ${repo}/src/core/liked_set.c
    ${repo}/src/core/app_mixes.c
    ${repo}/src/core/app_navigation.c
    ${repo}/src/core/app_playlists.c
    ${repo}/src/core/app_preview.c
    ${repo}/src/core/app_seeds.c
    ${repo}/src/core/app_tracks.c
    ${repo}/src/core/app_queue.c
    ${repo}/src/core/app_queue_playlist.c
    ${repo}/src/core/app_workers.c
    ${repo}/src/core/announcements.c
    ${repo}/src/core/app_announcements.c
    ${repo}/src/core/app_worker_lanes.c
    ${repo}/src/core/app_messages.c
    ${repo}/src/core/chat.c
    ${repo}/src/core/app_chat.c
    ${repo}/src/core/app_jam.c
    ${repo}/src/core/app_shared_queue.c
    ${repo}/src/core/qr.c
    ${repo}/vendor/qrcodegen/qrcodegen.c
    ${repo}/src/core/app_chat_worker.c
    ${repo}/src/core/app_worker_updates.c
    ${repo}/src/core/app_worker_player.c
    ${repo}/src/platform/loopback.c
    ${repo}/src/platform/posix_common.c
    ${repo}/src/platform/android_system.c
    ${repo}/src/ui/icons.c
    ${repo}/src/ui/canvas_raster.c
    ${repo}/src/ui/raster_shapes.c
    ${repo}/src/ui/raster_image.c
    ${repo}/vendor/yyjson/yyjson.c)
include(${repo}/cmake/Announcements.cmake)
configure_announcements(native_spotify_android)
target_include_directories(native_spotify_android PRIVATE
    ${repo}/src ${repo}/src/core ${repo}/src/ui ${repo}/src/platform ${repo}/vendor/yyjson ${repo}/vendor/qrcodegen)
target_compile_definitions(native_spotify_android PRIVATE YYJSON_DISABLE_UTILS=1)
target_compile_options(native_spotify_android PRIVATE -ffunction-sections -fdata-sections -Wall -Wextra)
target_link_options(native_spotify_android PRIVATE -Wl,--gc-sections)
set_target_properties(native_spotify_android PROPERTIES C_VISIBILITY_PRESET hidden)
target_link_libraries(native_spotify_android PRIVATE m)

set(SPOTIFY_BRIDGE_LIB "${repo}/rust/spotify_bridge/target/aarch64-linux-android/release/libspotify_bridge.a")
if(EXISTS "${SPOTIFY_BRIDGE_LIB}")
    target_compile_definitions(native_spotify_android PRIVATE HAVE_SPOTIFY_BRIDGE=1)
    target_link_libraries(native_spotify_android PRIVATE "${SPOTIFY_BRIDGE_LIB}" dl)
endif()
