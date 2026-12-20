#ifndef NATIVE_APP_WORKERS_INTERNAL_H
#define NATIVE_APP_WORKERS_INTERNAL_H

#include "app_internal.h"

void worker_configure_lanes(void);
bool worker_transport(Action action);
bool worker_same_transport(const Job *left, const Job *right);
bool worker_supersedes(Action queued, Action incoming);
void worker_lane_begin(Spotify *spotify);
void worker_lane_end(Spotify *spotify);
bool worker_queued_action(const Worker *worker, Action action);

enum { FOLLOW_TRACK_START = 1, FOLLOW_RADIO = 2 };

bool worker_engine_ready(void);
void worker_playback_followup(Spotify *spotify, const Playback *playback, unsigned flags, unsigned session);
void worker_run_lyrics(const Job *job);
void worker_run_friends(const Job *job);
void worker_run_messages(const Job *job);
void worker_run_chat(const Job *job);
void worker_run_credits(const Job *job);
Playback worker_engine_target(void);
bool worker_queue_search_radio(Spotify *spotify, const CatalogItem *seed, unsigned session);
void worker_apply_restored_controls(Spotify *spotify, const Playback *target);
void worker_run_devices(Spotify *spotify, const Job *job);

#endif
