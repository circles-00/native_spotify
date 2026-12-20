function(configure_announcements target)
  set(ANNOUNCEMENT_URL "https://raw.githubusercontent.com/circles-00/native_spotify/main/announcements.json"
      CACHE STRING "Public announcement feed")

  # NOTE: Announcement rules compare numeric versions, so prereleases such as
  # 0.34.0-beta.3 are targeted by their core version 0.34.0.
  string(REGEX MATCH "^[0-9]+\\.[0-9]+\\.[0-9]+" version_core "${NATIVE_VERSION}")

  target_compile_definitions(${target} PRIVATE
    NATIVE_VERSION="${NATIVE_VERSION}"
    NATIVE_VERSION_CORE="${version_core}"
    ANNOUNCEMENT_URL="${ANNOUNCEMENT_URL}")
endfunction()
