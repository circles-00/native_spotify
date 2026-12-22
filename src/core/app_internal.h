#ifndef NATIVE_APP_INTERNAL_H
#define NATIVE_APP_INTERNAL_H

#include "app.h"
#include "api.h"
#include "browse_cache.h"
#include "liked_set.h"
#include "platform.h"
#include "spotify_bridge.h"
#include "yyjson.h"

typedef enum {
    LANE_PLAYER,
    LANE_CONTENT,
    LANE_STATE,
    LANE_LYRICS,
    LANE_FRIENDS,
    LANE_ANNOUNCEMENTS,
    LANE_QUEUE,
    LANE_RADIO,
    LANE_SYNC,
    LANE_COUNT
} Lane;

typedef struct {
    Action action;
    BrowseRequest browse;
    CatalogItem item;
    Device device;
    Playback target;
    unsigned value;
    unsigned session;
    unsigned seq;
    unsigned browse_seq;
    uint64_t like_ticket;
    char track_ids[SONG_RADIO_LIMIT][23];
    unsigned track_count;
    bool local_seek;
    bool retried_engine;
} Job;

#define LANE_CAPACITY 16

typedef struct {
    char id[23];
    uint64_t ticket;
    bool liked;
} PendingLike;

typedef struct {
    char id[23];
    bool liked;
    bool known;
    // A check for this song is in flight.
    bool pending;
    // The answer came from the user's own like or unlike in this app, not from a server check.
    bool local;
    // When the answer was recorded, in platform milliseconds.
    uint64_t at_ms;
} LikeStatus;

#define LIKE_STATUS_CAPACITY 256
#define LIKES_LIMIT 500
#define PLAYLISTS_LIMIT 250
#define PLAY_ORDER_LIMIT 128
#define UP_NEXT_LIMIT 50
#define TRACK_CACHE_SLOTS 1
#define TRACK_CACHE_ITEM_LIMIT 150
#define DETAIL_CACHE_LIMIT 2

typedef struct {
    char id[23];
    char snapshot[128];
    CatalogItem *items;
    unsigned count;
    uint64_t used;
    // Unix seconds when Spotify last confirmed these songs.
    int64_t saved_at;
} TrackCacheEntry;
#define UP_NEXT_STALE_LIMIT 4

typedef struct {
    char id[23];
    uint64_t until_ms;
} StaleHandoff;

typedef struct {
    Job *jobs;
    unsigned capacity;
    unsigned head;
    unsigned count;
    bool running;
    bool active;
    Action action;
    Spotify *spotify;
} Worker;

// Single-purpose lanes only need the latest queued job.
typedef struct {
    Job jobs[LANE_QUEUE * LANE_CAPACITY + (LANE_COUNT - LANE_QUEUE)];
    Spotify clients[LANE_COUNT];
} WorkerStorage;

typedef struct {
    CollectionInfo info;
    uint64_t fetched_ms;
} DetailCacheEntry;

typedef struct {
    char id[23];
    uint64_t last_played;
} PlaylistUsage;

#define SHARED_QUEUE_PENDING (2 * UP_NEXT_LIMIT)

typedef struct {
    char id[23];
    bool add;
} SharedQueuePending;

// The app queue lives in one private Spotify playlist, so every device signed
// in to the same account sees and edits one queue. Guarded by platform_lock.
typedef struct {
    char id[23];
    bool active;
    // The bridge session needed to reach the playlist is there (checked off-lock).
    bool available;
    bool writing;
    bool dirty;
    // This account's queue was already read from the playlist once.
    bool synced;
    uint64_t sync_ms;
    // Bumped by every local edit; a sync only publishes when nothing changed.
    unsigned generation;
    // Local edits the playlist does not know yet.
    SharedQueuePending pending[SHARED_QUEUE_PENDING];
    unsigned pending_count;
    // The app queue was replaced wholesale; the playlist should match it.
    bool replace_pending;
    // Repeated service failures return playback to the local queue.
    unsigned failures;
    uint64_t retry_ms;
} SharedQueue;

typedef struct {
    RecPreviewTrack tracks[REC_RESULT_LIMIT];
    unsigned count;
} CustomHomeMix;

typedef struct {
    View view;
    Announcements announcements;
    Worker workers[LANE_COUNT];
    WorkerStorage *worker_storage;
    Tokens tokens;
    BrowseCache browse_cache;
    PlayerSync sync;
    PlayerSeek seek;
    Job delayed_seek;
    uint64_t seek_due_ms;
    uint64_t seek_sent_ms;
    Job delayed_volume;
    uint64_t volume_due_ms;
    uint64_t volume_sent_ms;
    uint64_t next_paint_ms;
    uint64_t next_devices_ms;
    uint64_t next_content_refresh_ms;
    // Unix seconds when Spotify last answered for the whole sidebar playlist list and for Home.
    int64_t library_synced_at;
    int64_t home_synced_at;
    unsigned command_seq;
    unsigned browse_seq;
    bool shutting_down;
    bool startup_home_done;
    bool startup_library_done;
    bool restored_pending;
    bool restored_controls_synced;
    uint64_t playback_saved_ms;
    Job deferred;
    bool has_deferred;
    unsigned rec_build_seq;
    RecPreviewTrack *rec_preview_tracks;
    unsigned rec_seed_seq;
    RecSeedItem *rec_seed_items;
    ProfilePerson *profile_people_items;
    ProfilePeopleCacheEntry profile_people_cache[PROFILE_CACHE_SLOTS];
    ProfileSocialCacheEntry profile_social_cache[PROFILE_CACHE_SLOTS];
    uint64_t profile_cache_clock;
    unsigned profile_social_seq;
    unsigned profile_people_seq;
    CustomHomeMix *custom_home_mixes;
    char library_filter[SEARCH_CAPACITY];
    CatalogItem *collection;
    unsigned collection_capacity;
    unsigned collection_count;
    unsigned *order;
    unsigned order_capacity;
    CatalogItem radio_seed;
    CatalogItem *likes;
    unsigned likes_count, likes_capacity, likes_offset;
    bool likes_ready;
    bool likes_scanning;
    PendingLike pending_likes[LANE_CAPACITY + 1];
    uint64_t like_ticket;
    CatalogItem *play_order;
    unsigned play_order_count;
    unsigned play_order_capacity;
    unsigned play_order_pos;
    unsigned play_order_followed;
    char play_order_context[128];
    BrowseRequest play_order_source;
    bool play_order_follow;
    unsigned queue_first;
    TrackCacheEntry track_cache[TRACK_CACHE_SLOTS];
    uint64_t track_cache_clock;
    char loading_snapshot[128];
    CatalogItem up_next[UP_NEXT_LIMIT];
    unsigned up_next_count;
    unsigned up_next_revision;
    unsigned up_next_generation;
    char handoff_id[23];
    bool handoff_inflight;
    StaleHandoff stale_handoffs[UP_NEXT_STALE_LIMIT];
    SharedQueue shared_queue;
    LikedSet liked;
    LikedSet liked_build;
    uint64_t liked_base_ms;
    uint64_t liked_build_ms;
    uint64_t liked_sync_ms;
    uint64_t liked_retry_ms;
    unsigned liked_offset;
    unsigned liked_delta_pages;
    unsigned liked_delta_count;
    bool liked_loaded;
    bool liked_syncing;
    LikeStatus like_status[LIKE_STATUS_CAPACITY];
    unsigned like_status_next;
    bool like_status_inflight;
    uint64_t like_status_retry_ms;
    unsigned viewport_first;
    // Rust playlist cover generation already applied to the current playlist view.
    unsigned playlist_covers_generation;
    CatalogItem *playlists;
    unsigned playlist_capacity;
    PlaylistUsage *playlist_usage;
    unsigned playlist_usage_count;
    unsigned playlist_usage_capacity;
    uint64_t playlist_usage_clock;
    char last_played_playlist_id[23];
    CatalogItem search_radio_seed;
    bool restored_radio_seed;
    uint64_t search_transition_until_ms;
    unsigned library_first;
    uint64_t queue_track_due_ms;
    uint64_t next_queue_check_ms;
    bool connect_live;
    bool queue_visible;
    bool devices_visible;
    bool main_lyrics_visible;
    bool mini_lyrics_visible;
    bool lyrics_visible;
    bool friends_visible;
    uint64_t lyrics_next_request_ms;
    uint64_t next_friends_ms;
    uint64_t next_profile_social_ms;
    uint64_t next_profile_people_ms;
    char radio_guarded_uri[128];
    uint64_t radio_retry_ms;
    DetailCacheEntry detail_cache[DETAIL_CACHE_LIMIT];
    AppWake wake;
} AppState;

extern AppState app_state;

void app_wake(void);
void app_run_announcements(Action action);
bool app_poll_announcements_locked(uint64_t now, uint64_t *deadline, bool *paint);
void app_optimistic(const Job *job);
void app_reset_session(void);
bool app_selected_item(CatalogItem *item);

bool app_collection_store(const BrowseRequest *request, const BrowsePage *page, bool append);
CatalogItem *app_list_item(unsigned index);
void app_arrange_list_locked(void);
bool app_collection_store_radio(const BrowseRequest *request, const SongRadio *radio);
void app_store_library(const BrowseRequest *request, const BrowsePage *page);
bool app_begin_browse(Job job);
bool app_song_liked(const char *id, const char *isrc);
bool app_song_like_known(const char *id, const char *isrc);
void app_resolve_song_like_locked(CatalogItem *item, bool in_liked_songs);
void app_remember_like_locked(const char *id, bool liked);
void app_request_like_status(const View *view);
void app_finish_like_status(const Job *job, const bool *liked);
void app_finish_playlist_add(const Job *job, const char *error);
void app_finish_song_like(const Job *job, const char *error);
void app_scan_likes(void);
bool app_liked_ready_locked(void);
void app_request_liked_sync(void);
void app_run_liked_sync(Spotify *spotify, const Job *job);
void app_finish_liked_sync(const Job *job, bool ok);
void app_liked_apply_locked(const char *id, const char *isrc, bool liked);
char *app_liked_text_locked(void);
void app_liked_save(char *text);
void app_liked_reset_locked(void);
void app_record_playlist_used_locked(const char *id);
void app_sort_playlists_locked(CatalogItem *items, unsigned count);
void app_save_playback_locked(bool force);
void app_sync_startup_intro_locked(void);

void app_queue_target_locked(const char *id);
bool app_queue_controls_locked(const Playback *playback);
void app_replace_up_next_locked(void);
void app_explicit_play_locked(const char *id);
void app_append_up_next_locked(const CatalogItem *items, unsigned count);
void app_compose_queue_locked(const Queue *spotify, Queue *out, unsigned first);
unsigned app_queue_total_locked(const Queue *spotify);
const CatalogItem *app_queue_at_locked(const Queue *spotify, unsigned index);
const CatalogItem *app_queue_next_locked(void);
void app_capture_play_order_locked(const Job *job);
void app_capture_play_order_items_locked(const CatalogItem *items, unsigned count);
void app_follow_play_order_locked(bool append);
bool app_up_next_skip(Spotify *spotify, const Playback *target, unsigned session);
bool app_skip_command(Spotify *spotify, const Playback *target, const char *command, unsigned session);
bool app_enqueue_command(Spotify *spotify, const Playback *target, const CatalogItem *item, unsigned session);
void app_up_next_sync(Spotify *spotify, const Playback *playback, const char *previous_uri, unsigned session);
void app_up_next_save_locked(yyjson_mut_doc *doc, yyjson_mut_val *root);
void app_up_next_restore_locked(yyjson_val *root);

// The shared queue playlist (app_queue_playlist.c). It is only used when the
// Spotify bridge is signed in; otherwise the queue stays in local state.
#define QUEUE_PLAYLIST_VISIBLE_MS 2000u
#define QUEUE_PLAYLIST_BACKGROUND_MS 5000u
#define QUEUE_PLAYLIST_NAME "Native Queue (do not edit)"
enum { QUEUE_PLAYLIST_SYNC, QUEUE_PLAYLIST_ADD, QUEUE_PLAYLIST_REMOVE, QUEUE_PLAYLIST_REPLACE };

bool app_queue_playlist_available(void);
bool app_queue_playlist_hidden(const CatalogItem *item);
void app_queue_playlist_hide_page_locked(BrowsePage *page, BrowseKind kind);
bool app_queue_playlist_active_locked(void);
bool app_queue_playlist_mirror_locked(void);
void app_queue_playlist_note_locked(const char *track_id, bool add);
void app_queue_playlist_replace_pending_locked(void);
void app_queue_playlist_session_locked(bool available);
void app_queue_playlist_flush_pending(void);
void app_queue_playlist_save_locked(yyjson_mut_doc *doc, yyjson_mut_val *root);
void app_queue_playlist_restore_locked(yyjson_val *root);
bool app_queue_playlist_take_play_order_locked(Job *job);
bool app_queue_playlist_batch_locked(Job *batch);
void app_queue_playlist_finish_locked(const Job *batch, bool ok);
bool app_queue_playlist_publish_locked(const BridgePlaylistPage *page, unsigned generation);
void app_run_queue_playlist(const Job *job);

void app_load_library(Spotify *spotify, unsigned session);
void app_load_custom_home(void);
void app_load_startup_cache_locked(void);
void app_save_startup_cache(void);
// Whether the sidebar and Home shown from the startup cache are recent enough to skip fetching them.
bool app_startup_cache_fresh_locked(int64_t now);
void app_run_content(Spotify *spotify, const Job *job);
void app_run_player(Spotify *spotify, const Job *job);
void app_run_profile_top(Spotify *spotify, const Job *job);
void app_profile_top_abort(const Job *job, const char *error);
const CatalogItem *app_profile_top_tracks_locked(unsigned *count);
void app_profile_top_apply_locked(const CatalogItem *artists, unsigned artist_count,
                                  const CatalogItem *tracks, unsigned track_count, uint64_t now);
void app_profile_top_failed_locked(const char *error, bool rate_limited, uint64_t now);

// Worker responses and layout requests carry their session so stale work is dropped under the lock.
bool app_profile_social_request_for_session(const char *user, unsigned session);
void app_profile_social_failure_for_session(const char *user, const char *error, unsigned session);
void app_profile_social_seed_for_session(const char *user, const ProfileInfo *profile,
                                         const ProfileCounts *counts, unsigned session);
bool app_profile_previews_request_for_session(const char *user, unsigned session);
bool app_profile_social_retry_locked(uint64_t now, uint64_t *deadline, char user[64]);
bool app_profile_people_retry_locked(uint64_t now, uint64_t *deadline, int *kind, char user[64]);

Lane app_lane_for(Action action);
bool app_player_command(Action action);
bool app_submit(Job job);
bool app_jam_allows_locked(Action action);
void app_jam_clear_locked(void);
const char *app_jam_poll_operation_locked(void);
bool app_jam_due_locked(uint64_t now, uint64_t *deadline, bool *paint);
bool app_jam_apply_locked(const char *json, JamAction action);
unsigned app_up_next_release_locked(CatalogItem *out, unsigned limit);
void app_up_next_restore_front_locked(const CatalogItem *items, unsigned count);
void app_run_jam(const Job *job);
void app_run_clear_shared_queue(const Job *job);
bool app_queue_live_locked(void);
bool app_playback_changed_locked(void);
bool app_queue_poll_locked(uint64_t now, bool playback_due, bool live, bool changed);
// Applies background-built playlist covers to open lists in place, without network requests.
bool app_apply_playlist_covers_locked(unsigned covers_generation);
bool app_fetch_queue(Spotify *spotify, Queue *queue, const Job *job);
bool app_queue_from_push_locked(Queue *queue, yyjson_val *root);
void app_jam_connect_locked(const char *playing, yyjson_val *next);
bool app_queue_prefetch_locked(const Playback *playback);
bool app_queue_keep_stale_locked(const Queue *fetched, uint64_t now);
void app_queue_expect_push_locked(void);
bool app_shared_queue_due_locked(uint64_t now, uint64_t *deadline, bool *pushed);
void app_queue_note_change_locked(void);
void app_chat_clear_locked(void);
bool app_chat_poll_locked(uint64_t now, uint64_t *deadline, Job *job);
bool app_command_pending(void);
void app_replace_tokens(const Tokens *replacement);
bool app_signed_in(void);
void app_set_status(unsigned session, const char *message);
void app_workers_configure(void);
bool app_workers_save_key(const char *key, size_t size);
void app_workers_forget_key(void);

#endif
