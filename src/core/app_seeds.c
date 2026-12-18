#include "app_content_internal.h"
#include "catalog.h"
#include "yyjson.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "track_order.h"

unsigned app_rec_seed_items(RecSeedItem *out, unsigned limit) {
    if (!out || !limit) {
        return 0;
    }

    platform_lock();
    unsigned count = app_state.rec_seed_items ? app_state.view.rec_seed_browser.count : 0;

    if (count > limit) {
        count = limit;
    }

    if (count > 0) {
        memcpy(out, app_state.rec_seed_items, count * sizeof(*out));
    }

    platform_unlock();
    return count;
}

static bool submit_seed_request(Job job) {
    if (app_submit(job)) {
        return true;
    }

    platform_lock();

    if (job.session == app_state.view.session_revision && job.value == app_state.rec_seed_seq) {
        RecSeedBrowser *browser = &app_state.view.rec_seed_browser;
        browser->loading = false;
        browser->count = 0;
        ++browser->revision;
        copy_utf8(browser->error, sizeof(browser->error), "Couldn’t load songs. Try again.");
    }

    platform_unlock();
    app_wake();
    return false;
}

bool app_rec_seed_search(const char *query, SearchFilter filter) {
    Job job = {.action = ACTION_REC_SEED_SEARCH, .browse = {.kind = BROWSE_SEARCH, .filter = filter}};

    if (!query || !query[0]) {
        platform_lock();
        ++app_state.rec_seed_seq;
        app_state.view.rec_seed_browser.loading = false;
        app_state.view.rec_seed_browser.drilled = false;
        app_state.view.rec_seed_browser.filter = filter;
        app_state.view.rec_seed_browser.count = 0;
        app_state.view.rec_seed_browser.container_title[0] = 0;
        app_state.view.rec_seed_browser.container_id[0] = 0;
        app_state.view.rec_seed_browser.error[0] = 0;
        ++app_state.view.rec_seed_browser.revision;
        platform_unlock();
        app_wake();
        return true;
    }

    copy_utf8(job.browse.query, sizeof(job.browse.query), query);

    platform_lock();

    if (!app_state.view.authenticated) {
        platform_unlock();
        return false;
    }

    job.session = app_state.view.session_revision;
    job.value = ++app_state.rec_seed_seq;
    app_state.view.rec_seed_browser.loading = true;
    app_state.view.rec_seed_browser.drilled = false;
    app_state.view.rec_seed_browser.filter = filter;
    app_state.view.rec_seed_browser.error[0] = 0;
    platform_unlock();
    app_wake();
    return submit_seed_request(job);
}

bool app_rec_seed_open(const RecSeedItem *container) {
    if (!container || !spotify_id_valid(container->id) ||
        (container->kind != ITEM_PLAYLIST && container->kind != ITEM_ALBUM)) {
        return false;
    }

    Job job = {.action = ACTION_REC_SEED_OPEN};
    job.browse.kind = container->kind == ITEM_PLAYLIST ? BROWSE_PLAYLIST_TRACKS : BROWSE_ALBUM_TRACKS;
    copy_utf8(job.browse.id, sizeof(job.browse.id), container->id);
    copy_utf8(job.browse.title, sizeof(job.browse.title), container->title);
    copy_utf8(job.browse.artwork, sizeof(job.browse.artwork), container->artwork);

    platform_lock();

    if (!app_state.view.authenticated) {
        platform_unlock();
        return false;
    }

    job.session = app_state.view.session_revision;
    job.value = ++app_state.rec_seed_seq;
    app_state.view.rec_seed_browser.loading = true;
    app_state.view.rec_seed_browser.drilled = true;
    copy_utf8(app_state.view.rec_seed_browser.container_title,
              sizeof(app_state.view.rec_seed_browser.container_title), container->title);
    copy_utf8(app_state.view.rec_seed_browser.container_id,
              sizeof(app_state.view.rec_seed_browser.container_id), container->id);
    app_state.view.rec_seed_browser.error[0] = 0;
    platform_unlock();
    app_wake();
    return submit_seed_request(job);
}

static void store_rec_seed_item(RecSeedItem *dst, const CatalogItem *src, const char *fallback_art) {
    memset(dst, 0, sizeof(*dst));
    dst->kind = src->kind;
    copy_utf8(dst->id, sizeof(dst->id), src->id);
    copy_utf8(dst->title, sizeof(dst->title), src->title);
    copy_utf8(dst->detail, sizeof(dst->detail), src->detail);
    copy_utf8(dst->artwork, sizeof(dst->artwork), src->artwork[0] ? src->artwork : fallback_art);
    copy_utf8(dst->release_date, sizeof(dst->release_date), src->release_date);
    dst->duration_ms = src->duration_ms;
    dst->playable = src->playable;
}

void handle_rec_seed_search(Spotify *spotify, const Job *job) {
    BrowsePage page;
    bool ok = spotify_browse(spotify, &job->browse, &page);

    platform_lock();

    if (job->session == app_state.view.session_revision && job->value == app_state.rec_seed_seq) {
        RecSeedBrowser *browser = &app_state.view.rec_seed_browser;
        browser->loading = false;
        browser->drilled = false;
        ++browser->revision;

        if (ok) {
            if (!app_state.rec_seed_items) {
                app_state.rec_seed_items = calloc(REC_SEED_RESULTS_LIMIT, sizeof(*app_state.rec_seed_items));
            }

            unsigned count = 0;

            if (app_state.rec_seed_items) {
                for (unsigned i = 0; i < page.count && count < REC_SEED_RESULTS_LIMIT; ++i) {
                    if (spotify_id_valid(page.items[i].id)) {
                        store_rec_seed_item(&app_state.rec_seed_items[count++], &page.items[i], "");
                    }
                }
            }

            browser->count = count;
            browser->error[0] = 0;
        } else {
            browser->count = 0;
            copy_utf8(browser->error, sizeof(browser->error),
                      spotify->message[0] ? spotify->message : "Search failed.");
        }
    }

    platform_unlock();
    app_wake();
}

void handle_rec_seed_open(Spotify *spotify, const Job *job) {
    CatalogItem *items = calloc(REC_SEED_RESULTS_LIMIT, sizeof(*items));
    unsigned fetched = 0;
    bool ok = false;

    if (items) {
        if (job->browse.kind == BROWSE_PLAYLIST_TRACKS) {
            TrackPage *tpage = calloc(1, sizeof(*tpage));

            if (tpage && spotify_tracks_page(spotify, &job->browse, tpage)) {
                ok = true;

                for (unsigned i = 0; i < tpage->count && fetched < REC_SEED_RESULTS_LIMIT; ++i) {
                    if (spotify_id_valid(tpage->items[i].id)) {
                        items[fetched++] = tpage->items[i];
                    }
                }
            }

            free(tpage);
        } else {
            BrowseRequest req = job->browse;

            for (unsigned p = 0; p < 3 && fetched < REC_SEED_RESULTS_LIMIT; ++p) {
                BrowsePage page;

                if (!spotify_browse(spotify, &req, &page)) {
                    break;
                }

                ok = true;

                for (unsigned i = 0; i < page.count && fetched < REC_SEED_RESULTS_LIMIT; ++i) {
                    if (spotify_id_valid(page.items[i].id)) {
                        items[fetched++] = page.items[i];
                    }
                }

                if (!page.has_next || !page.limit) {
                    break;
                }

                req.offset = page.offset + page.limit;
            }
        }
    }

    platform_lock();

    if (job->session == app_state.view.session_revision && job->value == app_state.rec_seed_seq) {
        RecSeedBrowser *browser = &app_state.view.rec_seed_browser;
        browser->loading = false;
        browser->drilled = true;
        ++browser->revision;

        if (ok) {
            if (!app_state.rec_seed_items) {
                app_state.rec_seed_items = calloc(REC_SEED_RESULTS_LIMIT, sizeof(*app_state.rec_seed_items));
            }

            unsigned count = 0;

            if (app_state.rec_seed_items) {
                for (unsigned i = 0; i < fetched && count < REC_SEED_RESULTS_LIMIT; ++i) {
                    store_rec_seed_item(&app_state.rec_seed_items[count++], &items[i], job->browse.artwork);
                }
            }

            browser->count = count;
            browser->error[0] = 0;
        } else {
            browser->count = 0;
            copy_utf8(browser->error, sizeof(browser->error),
                      spotify->message[0] ? spotify->message : "Could not load tracks.");
        }
    }

    platform_unlock();
    free(items);
    app_wake();
}
