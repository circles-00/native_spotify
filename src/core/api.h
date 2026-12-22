#ifndef NATIVE_API_H
#define NATIVE_API_H
#include "core.h"
#include "browse.h"
#include "player.h"
#include "collection.h"
#include "recommend.h"

typedef struct {
    char client_id[33];
    Tokens tokens;
    uint64_t retry_at;
    char message[256];
    void (*notify)(const char *message);
    int last_status;
    unsigned timeout_ms;
    int rec_provider; // RecProviderChoice, copied from settings when a worker starts a job
} Spotify;

bool spotify_login(Spotify *spotify);
bool spotify_restore(Spotify *spotify);
bool spotify_ensure_token(Spotify *spotify);
bool spotify_disconnect(Spotify *spotify);
bool spotify_playback(Spotify *spotify, Playback *playback);
bool spotify_command(Spotify *spotify, const Playback *target, const char *command);
bool spotify_browse(Spotify *spotify, const BrowseRequest *request, BrowsePage *page);
bool spotify_play_item(Spotify *spotify, const Playback *target, const CatalogItem *item,
                       const BrowseRequest *context);
bool spotify_devices(Spotify *spotify, Devices *devices);
bool spotify_queue(Spotify *spotify, Queue *queue);
bool spotify_transfer(Spotify *spotify, const Device *device, bool playing);
bool spotify_seek(Spotify *spotify, const Playback *playback, unsigned position);
bool spotify_volume(Spotify *spotify, const Playback *playback, unsigned percent);
bool spotify_options(Spotify *spotify, const Playback *target, bool shuffle, unsigned value);
bool spotify_recent_albums(Spotify *spotify, BrowsePage *page);
bool spotify_collection(Spotify *spotify, ItemKind kind, const char *id, CollectionInfo *info);
bool spotify_popular(Spotify *spotify, const char *id, CollectionInfo *info);
bool spotify_collection_saved(Spotify *spotify, const CatalogItem *item, bool *saved);
bool spotify_save_collection(Spotify *spotify, const CatalogItem *item, bool saved);
bool spotify_song_liked(Spotify *spotify, const char *id, bool *liked);
#define LIKE_CHECK_LIMIT 40

bool spotify_songs_liked(Spotify *spotify, const char ids[][23], unsigned count, bool *liked);
bool spotify_tracks_page(Spotify *spotify, const BrowseRequest *request, TrackPage *page);
// NOTE: `artwork` may be NULL; when set, the same request also returns the playlist cover.
bool spotify_playlist_snapshot(Spotify *spotify, const char *id, char *out, size_t capacity,
                               char artwork[ARTWORK_URL_CAPACITY]);
bool spotify_save_song(Spotify *spotify, const char *id, bool liked);
bool spotify_song(Spotify *spotify, const char *id, CatalogItem *item);
#define TRACK_BATCH_LIMIT 50

// NOTE: One request for up to 50 tracks, in request order; unknown IDs are skipped.
unsigned spotify_tracks_by_id(Spotify *spotify, const char ids[][23], unsigned count, CatalogItem *out);
bool spotify_profile(Spotify *spotify, ProfileInfo *profile);
bool spotify_user_profile(Spotify *spotify, const char *id, ProfileInfo *profile);
bool spotify_top_artists(Spotify *spotify, CatalogItem *out, unsigned limit, unsigned *count);
bool spotify_top_tracks(Spotify *spotify, CatalogItem *out, unsigned limit, unsigned *count);
bool spotify_enqueue(Spotify *spotify, const Playback *target, const CatalogItem *item);
bool spotify_play_radio(Spotify *spotify, const Playback *target, const CatalogItem *seed, bool play_first);
typedef struct {
    CatalogItem tracks[SONG_RADIO_LIMIT];
    unsigned count;
} SongRadio;

unsigned spotify_radio_tracks(Spotify *spotify, const CatalogItem *seed, CatalogItem *tracks, unsigned limit);
void spotify_home_suggestions(Spotify *spotify, const CatalogItem *recent, unsigned recent_count,
                              const char *const *skip_playlists, unsigned skip_count, unsigned mask,
                              CatalogItem *playlists, unsigned *playlist_count, CatalogItem *tracks,
                              unsigned *track_count, unsigned limit);
bool spotify_song_radio(Spotify *spotify, const CatalogItem *seed, SongRadio *radio);
bool spotify_build_recommendations(Spotify *spotify, const RecEngine *engine, const CatalogItem *recent,
                                   unsigned recent_count, const CatalogItem *liked, unsigned liked_count,
                                   const CatalogItem *playlists, unsigned playlist_count,
                                   const CatalogItem *albums, unsigned album_count, RecResult *result);
bool spotify_create_playlist(Spotify *spotify, const char *user_id, const char *name,
                             const char track_ids[][23], unsigned count, char created_id[23]);
bool spotify_create_user_playlist(Spotify *spotify, const char *user_id, const char *name,
                                  const char *track_id, char created_id[23]);
bool spotify_update_playlist(Spotify *spotify, const char *playlist_id, const char *name, int make_public);
bool spotify_unfollow_playlist(Spotify *spotify, const char *playlist_id);
bool spotify_add_playlist_track(Spotify *spotify, const char *playlist_id, const char *track_id);
bool spotify_remove_playlist_track(Spotify *spotify, const char *playlist_id, const char *track_id);
bool spotify_play_tracks(Spotify *spotify, const Playback *target, const char ids[][23], unsigned count);
bool spotify_play_restored(Spotify *spotify, const Playback *target, const Playback *restored,
                           const Queue *queue);
#endif
