#ifndef NATIVE_APP_SESSION_INTERNAL_H
#define NATIVE_APP_SESSION_INTERNAL_H

#include "app_internal.h"

bool app_join_data_path(char path[PLATFORM_PATH_CAPACITY], const char *dir, const char *name);
bool app_data_file_path(const char *name, char path[PLATFORM_PATH_CAPACITY]);
void app_load_settings(void);
void app_save_settings_locked(void);
void app_load_playlist_usage(void);
void app_load_search_history(void);

void app_load_saved_playback_locked(void);
void app_clear_saved_playback(void);

bool app_command(Job job);
bool app_submit_command(Job job);

bool app_visible_song_like(const char *id, bool confirmed);

#endif
