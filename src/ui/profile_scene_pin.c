#include "profile_scene.h"

#include "artwork_cache.h"
#include "profile_playlist_scene.h"

#define PROFILE_PREVIEW 6

void profile_scene_pin(const Scene *scene, const View *view) {
    if (scene->profile_playlists_full) {
        profile_public_playlists_pin(scene, view);
        return;
    }

    bool other = view->list.request.kind == BROWSE_PROFILE_PLAYLISTS && view->list.request.query[0];
    const char *target = other ? view->list.request.query : view->profile.id;
    const char *avatar = other ? (!strcmp(view->viewed_profile.id, target) ? view->viewed_profile.artwork : "")
                               : view->profile.artwork;
    artwork_pin(avatar);

    if (!other && view->profile_top.loaded) {
        unsigned artists = view->profile_top.artist_count < PROFILE_PREVIEW ? view->profile_top.artist_count
                                                                            : PROFILE_PREVIEW;
        unsigned tracks = view->profile_top.track_count < PROFILE_PREVIEW ? view->profile_top.track_count
                                                                          : PROFILE_PREVIEW;

        for (unsigned i = 0; i < artists; ++i) {
            const CatalogItem *item = app_profile_top_artist(i);

            if (item) {
                artwork_pin(item->artwork);
            }
        }

        for (unsigned i = 0; i < tracks; ++i) {
            const CatalogItem *item = app_profile_top_track(i);

            if (item) {
                artwork_pin(item->artwork);
            }
        }
    }

    unsigned playlists = view->list.count < PROFILE_PREVIEW ? view->list.count : PROFILE_PREVIEW;

    for (unsigned i = 0; i < playlists; ++i) {
        const CatalogItem *item = list_row(&view->list, i);

        if (item) {
            artwork_pin(item->artwork);
        }
    }

    ProfilePerson people[PROFILE_PREVIEW];

    for (unsigned kind = 0; target[0] && kind < 2; ++kind) {
        ProfilePeopleKind people_kind =
            kind ? PROFILE_PEOPLE_FOLLOWING : PROFILE_PEOPLE_FOLLOWERS;
        unsigned count = app_profile_previews_people(people_kind, target, people, PROFILE_PREVIEW);

        for (unsigned i = 0; i < count; ++i) {
            artwork_pin(people[i].image);
        }
    }
}
