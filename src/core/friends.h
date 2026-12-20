#ifndef NATIVE_FRIENDS_H
#define NATIVE_FRIENDS_H

#include "browse.h"
#include "core.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FRIENDS_LIMIT 64

typedef enum {
    FRIENDS_IDLE,
    FRIENDS_NEEDS_LOGIN,
    FRIENDS_LOADING,
    FRIENDS_READY,
    FRIENDS_ERROR
} FriendsState;

typedef struct {
    uint64_t timestamp_ms;
    bool is_playing;
    char user_name[128];
    char user_uri[128];
    char user_image[ARTWORK_IMAGE_URL_CAPACITY];
    char track_id[23];
    char track_name[256];
    char artist_id[23];
    char artist_name[256];
    char album_id[23];
    char album_name[256];
    ItemKind context_kind;
    char context_id[23];
    char context_name[256];
    char context_uri[128];
    char track_image[ARTWORK_URL_CAPACITY];
} FriendActivity;

typedef struct {
    FriendsState state;
    unsigned count;
    unsigned revision;
    bool connected;
    char error[160];
    FriendActivity items[FRIENDS_LIMIT];
} Friends;

bool friends_available(void);
void friends_init(const char *legacy_dir, const char *profile_cache_dir);
void friends_set_notify(void (*callback)(void));
bool friends_has_update(void);
bool friends_has_session(void);
bool friends_login(char *error, size_t error_capacity, bool *cancelled);
void friends_cancel_login(void);
bool friends_fetch(Friends *out, bool *needs_login);
void friends_unsubscribe(void);
void friends_logout(void);

bool friends_parse(const char *json, size_t size, Friends *out);
void friends_format_age(uint64_t timestamp_ms, uint64_t now_ms, char *out, size_t capacity);

bool friends_track_item(const FriendActivity *entry, CatalogItem *out);
bool friends_artist_item(const FriendActivity *entry, CatalogItem *out);
bool friends_album_item(const FriendActivity *entry, CatalogItem *out);
bool friends_context_item(const FriendActivity *entry, CatalogItem *out);
bool friends_profile_id(const FriendActivity *entry, char *out, size_t capacity);

#endif
