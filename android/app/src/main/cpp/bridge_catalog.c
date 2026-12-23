#include "bridge_internal.h"
#include "app.h"
#include "collection.h"
#include "core.h"
#include "profile_social.h"
#include "profile_top.h"

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_search(JNIEnv *env, jobject self, jstring query,
                                                                    jint filter) {
    (void)self;
    char value[SEARCH_CAPACITY];

    if (filter < SEARCH_ALL || filter > SEARCH_PLAYLISTS || !bridge_text(env, query, value, sizeof(value))) {
        return JNI_FALSE;
    }

    return app_search(value, (SearchFilter)filter) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_browse(JNIEnv *env, jobject self, jint kind) {
    (void)env;
    (void)self;
    bool allowed = kind == BROWSE_SAVED_TRACKS || kind == BROWSE_SAVED_ALBUMS || kind == BROWSE_PLAYLISTS ||
                   kind == BROWSE_FOLLOWED_ARTISTS || kind == BROWSE_PROFILE_PLAYLISTS ||
                   kind == BROWSE_PROFILE_FOLLOWERS || kind == BROWSE_PROFILE_FOLLOWING ||
                   kind == BROWSE_TOP_ARTISTS || kind == BROWSE_TOP_TRACKS;

    return allowed && app_browse((BrowseKind)kind, NULL) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_browseProfile(JNIEnv *env, jobject self,
                                                                           jstring user) {
    (void)self;
    char name[64];

    if (!bridge_text(env, user, name, sizeof(name)) || (name[0] && !browse_user_id_valid(name))) {
        return JNI_FALSE;
    }

    return app_browse(BROWSE_PROFILE_PLAYLISTS, name[0] ? name : NULL) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_profilePeopleFilter(JNIEnv *env, jobject self,
                                                                                 jint filter) {
    (void)env;
    (void)self;

    if (filter < PROFILE_PEOPLE_FILTER_ALL || filter > PROFILE_PEOPLE_FILTER_FRIENDS) {
        return JNI_FALSE;
    }

    return app_profile_people_set_filter((ProfilePeopleFilter)filter) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_browseProfilePeople(JNIEnv *env, jobject self,
                                                                                 jint kind, jstring user) {
    (void)self;
    char name[64];

    if ((kind != BROWSE_PROFILE_FOLLOWERS && kind != BROWSE_PROFILE_FOLLOWING) ||
        !bridge_text(env, user, name, sizeof(name)) || (name[0] && !browse_user_id_valid(name))) {
        return JNI_FALSE;
    }

    return app_browse((BrowseKind)kind, name[0] ? name : NULL) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_profileTopRequest(JNIEnv *env, jobject self) {
    (void)env;
    (void)self;
    app_profile_top_request();
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_profileTopOpen(JNIEnv *env, jobject self,
                                                                              jint kind) {
    (void)env;
    (void)self;

    if (kind != BROWSE_TOP_ARTISTS && kind != BROWSE_TOP_TRACKS) {
        return JNI_FALSE;
    }

    app_profile_top_open((BrowseKind)kind);
    return JNI_TRUE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_profilePreviewsRequest(JNIEnv *env, jobject self,
                                                                                     jstring user) {
    (void)self;
    char name[64];

    if (!bridge_text(env, user, name, sizeof(name)) || !name[0] || !browse_user_id_valid(name)) {
        return JNI_FALSE;
    }

    return app_profile_previews_request(name) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_open(JNIEnv *env, jobject self, jstring json) {
    (void)self;
    CatalogItem item;
    BrowseRequest request;

    if (!bridge_item_from_json(env, json, &item) || !item_browse_request(&item, &request)) {
        return JNI_FALSE;
    }

    return app_open_item(&item) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_toggleLike(JNIEnv *env, jobject self,
                                                                        jstring json) {
    (void)self;
    CatalogItem item;
    return bridge_item_from_json(env, json, &item) && app_toggle_song_like(&item) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_artistLikes(JNIEnv *env, jobject self,
                                                                         jstring json) {
    (void)self;
    CatalogItem item;
    return bridge_item_from_json(env, json, &item) && app_browse_artist_likes(&item) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_songRadio(JNIEnv *env, jobject self,
                                                                       jstring json) {
    (void)self;
    CatalogItem item;
    return bridge_item_from_json(env, json, &item) && app_browse_song_radio(&item) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_historyAdd(JNIEnv *env, jobject self, jstring json) {
    (void)self;
    CatalogItem item;

    if (bridge_item_from_json(env, json, &item)) {
        app_search_history_add(&item);
    }
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_historyRemove(JNIEnv *env, jobject self,
                                                                       jstring id) {
    (void)self;
    char value[23];

    if (bridge_text(env, id, value, sizeof(value)) && spotify_id_valid(value)) {
        app_search_history_remove(value);
    }
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_toggleSaved(JNIEnv *env, jobject self) {
    (void)env;
    (void)self;
    return app_toggle_collection_saved() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_discography(JNIEnv *env, jobject self,
                                                                         jstring group) {
    (void)self;
    char value[16];
    return bridge_text(env, group, value, sizeof(value)) && app_filter_discography(value[0] ? value : NULL)
               ? JNI_TRUE
               : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_sort(JNIEnv *env, jobject self, jint sort,
                                                                  jboolean descending) {
    (void)env;
    (void)self;

    if (sort < LIST_SORT_NONE || sort > LIST_SORT_DURATION) {
        return JNI_FALSE;
    }

    return app_list_sort((ListSort)sort, descending) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_filter(JNIEnv *env, jobject self,
                                                                    jstring query) {
    (void)self;
    char value[SEARCH_CAPACITY];
    return bridge_text(env, query, value, sizeof(value)) && app_list_filter(value) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_loadMore(JNIEnv *env, jobject self) {
    (void)env;
    (void)self;
    return app_load_more() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_viewport(JNIEnv *env, jobject self, jint first) {
    (void)env;
    (void)self;
    app_viewport(first > 0 ? (unsigned)first : 0);
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_libraryViewport(JNIEnv *env, jobject self,
                                                                         jint first) {
    (void)env;
    (void)self;
    app_library_viewport(first > 0 ? (unsigned)first : 0);
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_libraryFilter(JNIEnv *env, jobject self,
                                                                       jstring query) {
    (void)self;
    char value[128];

    if (bridge_text(env, query, value, sizeof(value))) {
        app_library_filter(value);
    }
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_librarySort(JNIEnv *env, jobject self, jint sort) {
    (void)env;
    (void)self;

    if (sort >= LIBRARY_SORT_RECENT && sort <= LIBRARY_SORT_CREATOR) {
        app_library_sort((LibrarySort)sort);
    }
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_libraryByYou(JNIEnv *env, jobject self,
                                                                      jboolean enabled) {
    (void)env;
    (void)self;
    app_library_by_you(enabled == JNI_TRUE);
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_regenerateHome(JNIEnv *env, jobject self,
                                                                            jint mask) {
    (void)env;
    (void)self;
    return app_regenerate_home_suggestions((unsigned)mask) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_playlistCreate(JNIEnv *env, jobject self,
                                                                            jstring name, jstring track_id) {
    (void)self;
    char pname[128];
    char tid[23] = {0};

    if (!bridge_text(env, name, pname, sizeof(pname))) {
        return JNI_FALSE;
    }

    if (track_id) {
        bridge_text(env, track_id, tid, sizeof(tid));
    }

    return app_playlist_create(pname, tid[0] ? tid : NULL) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_playlistUpdate(JNIEnv *env, jobject self,
                                                                            jstring id, jstring name,
                                                                            jint make_public) {
    (void)self;
    char pid[23];
    char pname[128];

    if (!bridge_text(env, id, pid, sizeof(pid)) || !bridge_text(env, name, pname, sizeof(pname))) {
        return JNI_FALSE;
    }

    return app_playlist_update(pid, pname, make_public) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_playlistRemove(JNIEnv *env, jobject self,
                                                                            jstring id) {
    (void)self;
    char pid[23];
    return bridge_text(env, id, pid, sizeof(pid)) && app_playlist_remove(pid) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_playlistAddTrack(JNIEnv *env, jobject self,
                                                                              jstring playlist_id,
                                                                              jstring track_id) {
    (void)self;
    char pid[23];
    char tid[23];

    if (!bridge_text(env, playlist_id, pid, sizeof(pid)) || !bridge_text(env, track_id, tid, sizeof(tid))) {
        return JNI_FALSE;
    }

    return app_playlist_add_track(pid, tid) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_playlistRemoveTrack(JNIEnv *env, jobject self,
                                                                                 jstring playlist_id,
                                                                                 jstring track_id) {
    (void)self;
    char pid[23];
    char tid[23];

    if (!bridge_text(env, playlist_id, pid, sizeof(pid)) || !bridge_text(env, track_id, tid, sizeof(tid))) {
        return JNI_FALSE;
    }

    return app_playlist_remove_track(pid, tid) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_playlistInvalidate(JNIEnv *env, jobject self,
                                                                           jstring playlist_id) {
    (void)self;
    char pid[23];

    if (bridge_text(env, playlist_id, pid, sizeof(pid))) {
        app_playlist_invalidate(pid);
    }
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_setSearchRadio(JNIEnv *env, jobject self,
                                                                            jboolean enabled) {
    (void)env;
    (void)self;
    return app_set_search_radio(enabled) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_setRecProvider(JNIEnv *env, jobject self,
                                                                            jint choice) {
    (void)env;
    (void)self;
    return app_set_rec_provider((int)choice) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_creditsOpen(JNIEnv *env, jobject self,
                                                                         jstring json) {
    (void)self;
    CatalogItem item;
    return bridge_item_from_json(env, json, &item) && app_credits_open(&item) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_creditsRetry(JNIEnv *env, jobject self) {
    (void)env;
    (void)self;
    app_credits_retry();
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_creditsLogin(JNIEnv *env, jobject self) {
    (void)env;
    (void)self;
    app_credits_login();
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_creditsCancelLogin(JNIEnv *env, jobject self) {
    (void)env;
    (void)self;
    app_credits_cancel_login();
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_creditsClose(JNIEnv *env, jobject self) {
    (void)env;
    (void)self;
    app_credits_close();
}
