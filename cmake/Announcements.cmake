function(configure_announcements target)
  set(ANNOUNCEMENT_URL "https://raw.githubusercontent.com/circles-00/native_spotify/main/announcements.json"
      CACHE STRING "Public announcement feed")
  target_compile_definitions(${target} PRIVATE
    NATIVE_VERSION="${NATIVE_VERSION}"
    ANNOUNCEMENT_URL="${ANNOUNCEMENT_URL}")
endfunction()
