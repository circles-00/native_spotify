#ifndef NATIVE_APP_H
#define NATIVE_APP_H

#include "core.h"
#include "announcements.h"
#include "browse.h"
#include "engine.h"
#include "player.h"
#include "lyrics.h"
#include "friends.h"
#include "credits.h"
#include "collection.h"
#include "profile_social.h"
#include "profile_top.h"
#include "recommend.h"
#include "spotify_bridge.h"

typedef enum {
    ACTION_RESTORE,
    ACTION_CONNECT,
    ACTION_REFRESH,
    ACTION_PREVIOUS,
    ACTION_PLAY,
    ACTION_PAUSE,
    ACTION_NEXT,
    ACTION_DISCONNECT,
    ACTION_BROWSE,
    ACTION_MORE,
    ACTION_PLAY_ITEM,
    ACTION_OPEN_LINK,
    ACTION_DEVICES,
    ACTION_QUEUE,
    ACTION_TRANSFER,
    ACTION_SEEK,
    ACTION_VOLUME,
    ACTION_SHUFFLE,
    ACTION_REPEAT,
    ACTION_SYNC,
    ACTION_LIBRARY,
    ACTION_HOME,
    ACTION_QUEUE_PANEL,
    ACTION_DETAILS,
    ACTION_SAVE_COLLECTION,
    ACTION_ENQUEUE,
    ACTION_RADIO,
    ACTION_LIKES,
    ACTION_TOGGLE_LIKE,
    ACTION_LIKE_STATUS,
    ACTION_TOGGLE_PLAYBACK,
    ACTION_LYRICS,
    ACTION_PLAYBACK_FOLLOWUP,
    ACTION_SYNC_WEB,
    ACTION_REC_BUILD,
    ACTION_REC_SEED_SEARCH,
    ACTION_REC_SEED_OPEN,
    ACTION_REC_SAVE_PLAYLIST,
    ACTION_PLAYLIST_CREATE,
    ACTION_PLAYLIST_UPDATE,
    ACTION_PLAYLIST_REMOVE,
    ACTION_PLAYLIST_ADD_TRACK,
    ACTION_PLAYLIST_REMOVE_TRACK,
    ACTION_FRIENDS_LOGIN,
    ACTION_FRIENDS_FETCH,
    ACTION_FRIENDS_UNSUBSCRIBE,
    ACTION_FRIENDS_LOGOUT,
    ACTION_CREDITS_FETCH,
    ACTION_CREDITS_LOGIN,
    ACTION_MESSAGES,
    ACTION_CHAT,
    ACTION_ANNOUNCEMENTS,
    ACTION_SAVE_DISMISSALS,
    ACTION_LIKED_SYNC,
    ACTION_JAM,
    ACTION_QUEUE_CLEAR_SHARED,
    ACTION_PROFILE_SOCIAL,
    ACTION_PROFILE_PEOPLE,
    ACTION_PROFILE_TOP
} Action;

#define LIST_WINDOW 64
#define LIST_LIMIT 1500
#define SEARCH_HISTORY_LIMIT 20
#define HOME_SUGGESTION_LIMIT 5
#define HOME_CACHE_MIXES 1u
#define HOME_CACHE_PLAYLISTS 2u
#define HOME_CACHE_TRACKS 4u
#define HOME_CACHE_ALL (HOME_CACHE_MIXES | HOME_CACHE_PLAYLISTS | HOME_CACHE_TRACKS)

typedef enum { LIST_SORT_NONE, LIST_SORT_TITLE, LIST_SORT_ALBUM, LIST_SORT_DURATION } ListSort;
typedef enum { LIBRARY_SORT_RECENT, LIBRARY_SORT_ALPHA, LIBRARY_SORT_CREATOR } LibrarySort;

typedef struct {
    BrowseRequest request;
    CatalogItem rows[LIST_WINDOW];
    ListSort sort;
    bool sort_descending;
    char filter[SEARCH_CAPACITY];
    unsigned first;
    unsigned rows_count;
    unsigned count;
    unsigned total;
    unsigned next_offset;
    char next_after[23];
    uint64_t duration_ms;
    bool duration_known;
    unsigned max_disc;
    int selected;
    bool loaded;
    bool more;
    bool loading;
    bool playlist_public;
    unsigned revision;
} ListView;

const CatalogItem *list_row(const ListView *list, unsigned index);

typedef enum { FRAME_RATE_SMOOTH = 0, FRAME_RATE_LOW_POWER = 1 } FrameRateMode;

typedef struct {
    bool search_radio;
    bool lyrics_hide_player_bar;
    int rec_provider; // RecProviderChoice: where radio and mixes get their songs
    int frame_rate_mode; // FrameRateMode: smooth matches the display up to 165 fps
    float library_width;
    float panel_width;
    bool library_collapsed;
    int zoom_percent; // interface zoom on top of the display scale, 100 = default
    char client_id[33];
} AppSettings;

#define PLAYLIST_ADD_HISTORY 24

typedef enum { SONG_ADD_IDLE, SONG_ADD_PENDING, SONG_ADD_DONE, SONG_ADD_FAILED } SongAddState;

typedef struct {
    char playlist_id[23];
    char track_id[23];
    unsigned revision;
    SongAddState state;
} PlaylistAddition;

#define REC_SEED_RESULTS_LIMIT 50

typedef struct {
    ItemKind kind;
    char id[23];
    char title[96];
    char detail[96];
    char artwork[128];
    char release_date[11];
    unsigned duration_ms;
    bool playable;
} RecSeedItem;

typedef struct {
    bool loading;
    bool drilled;
    SearchFilter filter;
    char container_title[96];
    char container_id[23];
    unsigned count;
    unsigned revision;
    char error[128];
} RecSeedBrowser;

typedef struct {
    char id[23];
    char title[96];
    char detail[96];
    char artwork[128];
    char release_date[11];
    unsigned duration_ms;
    bool playable;
    bool explicit_content;
    bool liked;
    bool like_unknown;
} RecPreviewTrack;

typedef struct {
    RecEngine active;
    unsigned count;
    unsigned candidates_evaluated;
    unsigned unique_artists;
    unsigned average_popularity;
    bool loading;
    bool ready;
    bool saving_playlist;
    bool playlist_permission_required;
    bool pinned_home;
    char saved_playlist_id[23];
    char saved_playlist_name[64];
    unsigned revision;
    char error[160];
    char save_notice[128];
} RecPreview;

typedef enum {
    JAM_START,
    JAM_REFRESH,
    JAM_EXIT,
    JAM_QUEUE_ONLY,
    JAM_ALLOW_PLAYBACK,
    JAM_ALLOW_VOLUME,
    JAM_BLOCK_VOLUME,
    JAM_REMOVE_GUEST,
    JAM_REMOVE_ALL,
    JAM_POLL
} JamAction;

#define JAM_MEMBER_LIMIT 32

typedef struct {
    char name[96];
    char image[ARTWORK_URL_CAPACITY];
    bool host;
} JamMember;

typedef struct {
    JamMember members[JAM_MEMBER_LIMIT];
    unsigned count;
    // One-based member index for each shown queue row (View.queue.items).
    // Zero means Spotify supplied no attribution that matches the row.
    unsigned char added_by[QUEUE_LIMIT];
} JamPeople;

typedef struct {
    unsigned revision;
    bool active;
    bool has_link;
    bool queue_only;
    bool volume_available;
    bool volume_allowed;
    uint64_t timestamp;
    char error[128];
    bool owner;
    bool busy;
    // Only a guest control is changing; the rest of the Jam stays usable on screen.
    bool updating;
} Jam;

bool jam_can_control(const Jam *jam, Action action);
bool app_jam(JamAction action);
// Removes one guest, by index in JamPeople.members, from the Jam shown at revision.
bool app_jam_remove(unsigned member, unsigned revision);
bool app_jam_invite(unsigned revision, char *out, size_t capacity);

typedef struct {
    Playback playback;
    Lyrics lyrics;
    Friends friends;
    Jam jam;
    TrackCredits credits;
    CollectionInfo details;
    ProfileInfo profile;
    struct {
        char id[128];
        char name[256];
        char artwork[ARTWORK_IMAGE_URL_CAPACITY];
    } viewed_profile;
    ProfileSocialState profile_social;
    ProfilePeopleView profile_people;
    ProfileTopState profile_top;
    ListView list;
    // The open playlist owner's display name, shown as "by whom" in its header.
    char list_owner[64];
    ListView playlists;
    CatalogItem search_artists[5];
    CatalogItem search_albums[5];
    CatalogItem search_playlists[5];
    CatalogItem search_top;
    unsigned search_artist_count;
    unsigned search_album_count;
    unsigned search_playlist_count;
    bool search_top_loaded;
    Devices devices;
    Queue queue;
    char status[256];
    Announcement announcement;
    bool connecting;
    bool loading_intro;
    unsigned session_revision;
    unsigned playback_revision;
    bool changing_track;
    bool playback_preparing;
    bool seeking;
    unsigned devices_revision;
    bool authenticated;
    uint64_t playback_received_ms;
    BrowsePage library[3];
    bool library_loaded[3];
    LibrarySort library_sort;
    bool library_by_you;
    CatalogItem recent[BROWSE_PAGE_SIZE];
    unsigned recent_count;
    bool recent_loaded;
    bool recent_permission_required;
    CatalogItem daily_mixes[BRIDGE_PLAYLIST_LIMIT];
    unsigned daily_mix_count;
    CatalogItem discover_mixes[BRIDGE_PLAYLIST_LIMIT];
    unsigned discover_mix_count;
    CatalogItem suggested_playlists[HOME_SUGGESTION_LIMIT];
    unsigned suggested_playlist_count;
    CatalogItem recommended_tracks[HOME_SUGGESTION_LIMIT];
    unsigned recommended_track_count;
    unsigned home_refresh_mask;
    CatalogItem search_history[SEARCH_HISTORY_LIMIT];
    unsigned search_history_count;
    unsigned artist_liked_count;
    bool artist_likes_ready;
    bool artist_likes_failed;
    bool playback_liked;
    bool playback_like_unknown;
    EngineState engine;
    char engine_message[256];
    char engine_device_id[DEVICE_ID_CAPACITY];
    bool remote_selected;
    unsigned setup_revision;
    AppSettings settings;
    CatalogItem custom_home[HOME_SUGGESTION_LIMIT];
    unsigned custom_home_count;
    RecPreview rec_preview;
    RecSeedBrowser rec_seed_browser;
    PlaylistAddition additions[PLAYLIST_ADD_HISTORY];
    unsigned addition_revision;
} View;

typedef void (*AppWake)(void);

void app_initialize(void);
void app_set_wake(AppWake wake);
void app_shutdown(void);
void app_action(Action action);
bool app_connect(void);
bool app_open_item(const CatalogItem *item);
bool app_play_collection(void);
bool app_play_popular(unsigned index);
bool app_toggle_collection_saved(void);
bool app_toggle_song_like(const CatalogItem *item);
bool app_browse_artist_likes(const CatalogItem *artist);
void app_search_history_add(const CatalogItem *item);
void app_search_history_remove(const char *id);
bool app_play_search_history(const CatalogItem *item);
bool app_play_track(const CatalogItem *item);
bool app_filter_discography(const char *group);
bool app_open_collection_link(void);
bool app_open_item_link(const CatalogItem *item);
bool app_enqueue_item(const CatalogItem *item);
bool app_start_radio(const CatalogItem *item);
bool app_browse_song_radio(const CatalogItem *item);
bool app_play_song_radio(void);
bool app_dequeue(const char *id);
bool app_clear_queue(void);
bool app_play_queued(const char *id);
void app_queue_viewport(unsigned first);
bool app_play_upcoming(const CatalogItem *item);
bool app_play_list(void);
bool app_list_arrangeable(BrowseKind kind);
bool app_list_duration_ready(const ListView *list);
bool app_list_sort(ListSort sort, bool descending);
bool app_list_filter(const char *text);
int app_tick(bool visible);
void app_engine_playback_changed(void);
int app_tick_with_progress(bool visible, bool publish_progress);
bool app_browse(BrowseKind kind, const char *query);
bool app_search(const char *query, SearchFilter filter);
bool app_load_more(void);
void app_viewport(unsigned first);
void app_library_viewport(unsigned first);
void app_library_filter(const char *text);
void app_library_sort(LibrarySort sort);
void app_library_by_you(bool enabled);
void app_queue_visible(bool visible);
void app_devices_visible(bool visible);
bool app_transfer_to(int index);
void app_lyrics_visible(bool visible);
void app_mini_lyrics_visible(bool visible);
void app_friends_visible(bool visible);
void app_friends_login(void);
void app_friends_cancel_login(void);
void app_friends_refresh(void);
void app_friends_logout(void);
bool app_friends_play(unsigned index);
bool app_credits_open(const CatalogItem *track);
void app_credits_retry(void);
void app_credits_login(void);
void app_credits_cancel_login(void);
void app_credits_close(void);
bool app_select(int index);
bool app_activate(void);
bool app_open_link(void);
bool app_select_device(int index);
bool app_transfer(void);
bool app_transfer_here(void);
bool app_seek(unsigned fraction);
bool app_seek_lyric(const char *uri, unsigned position_ms);
bool app_volume(unsigned percent);
bool app_engine_key(const char *text, size_t size);
void app_engine_dashboard(void);
void app_engine_forget(void);
void app_engine_stop(void);
void app_engine_restart(void);
bool app_set_search_radio(bool enabled);
bool app_set_lyrics_hide_player_bar(bool enabled);
bool app_set_rec_provider(int choice);
int app_frame_rate_mode(void);
bool app_set_frame_rate_mode(int mode);
bool app_regenerate_home_suggestions(unsigned mask);
bool app_rec_generate(const RecEngine *engine);
bool app_rec_play_preview(unsigned start_index);
bool app_rec_remove_preview_track(unsigned index);
unsigned app_rec_preview_tracks(RecPreviewTrack *out, unsigned limit);
bool app_rec_pin_home(const char *title);
bool app_open_custom_mix(unsigned index);
bool app_remove_custom_mix(unsigned index);
bool app_remove_custom_mix_by_id(const char *id, const char *title);
bool app_custom_mix_remove_track(const char *mix_id, const char *mix_title, const char *track_id);
bool app_rec_save_playlist(const char *name);
bool app_playlist_create(const char *name, const char *track_id);
bool app_playlist_update(const char *playlist_id, const char *name, int make_public);
bool app_playlist_remove(const char *playlist_id);
bool app_playlist_add_track(const char *playlist_id, const char *track_id);
bool app_playlist_remove_track(const char *playlist_id, const char *track_id);
void app_playlist_invalidate(const char *playlist_id);
bool app_rec_seed_search(const char *query, SearchFilter filter);
bool app_rec_seed_open(const RecSeedItem *container);
unsigned app_rec_seed_items(RecSeedItem *out, unsigned limit);
bool app_set_client_id(const char *client_id);
bool app_access_token(char *out, size_t capacity);
void app_open_developer_dashboard(void);
void app_open_setup_guide(void);
void app_set_layout(float library_width, bool library_collapsed, float panel_width);
int app_zoom_percent(void);
void app_set_zoom_percent(int percent);
void app_dismiss_status(const View *shown);
void app_dismiss_announcement(const char *key);
void app_jam_people(const View *view, JamPeople *out);
void app_snapshot_into(View *out);
View app_snapshot(void);

#endif
