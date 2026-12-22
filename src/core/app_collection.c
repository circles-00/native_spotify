#include "app_content_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "track_order.h"

bool content_store_collection(const BrowseRequest *request, const BrowsePage *page, const CatalogItem *items,
                              bool append) {
    unsigned start = append ? app_state.collection_count : 0;

    if (append && page->offset != app_state.view.list.next_offset) {
        return false;
    }

    unsigned needed = start + page->count;

    if (needed > LIST_LIMIT) {
        needed = LIST_LIMIT;
    }

    if (!append && needed == 0 && app_state.collection) {
        free(app_state.collection);
        app_state.collection = NULL;
        app_state.collection_capacity = 0;
    } else if (!append && app_state.collection_capacity > needed + 64 &&
               app_state.collection_capacity > 128) {
        unsigned target = needed > 64 ? needed + 32 : 64;
        CatalogItem *shrunk = realloc(app_state.collection, target * sizeof(*shrunk));

        if (shrunk) {
            app_state.collection = shrunk;
            app_state.collection_capacity = target;
        }
    }

    if (needed > app_state.collection_capacity) {
        unsigned step = needed < 256 ? 64 : 128;
        unsigned capacity = needed + step;

        if (capacity > LIST_LIMIT) {
            capacity = LIST_LIMIT;
        }

        CatalogItem *grown = realloc(app_state.collection, capacity * sizeof(*grown));

        if (!grown) {
            return false;
        }

        app_state.collection = grown;
        app_state.collection_capacity = capacity;
    }

    if (needed > start) {
        memcpy(app_state.collection + start, items, (needed - start) * sizeof(*app_state.collection));
    }

    if (!append) {
        app_state.view.list.duration_ms = 0;
        app_state.view.list.duration_known = true;
        app_state.view.list.max_disc = 0;
        app_state.view.list.request = *request;
        app_state.view.list.request.offset = 0;
        app_state.view.list.selected = -1;
        ++app_state.view.list.revision;

        if (request->kind == BROWSE_SEARCH) {
            memcpy(app_state.view.search_artists, page->artists, sizeof(app_state.view.search_artists));
            memcpy(app_state.view.search_albums, page->albums, sizeof(app_state.view.search_albums));
            memcpy(app_state.view.search_playlists, page->playlists, sizeof(app_state.view.search_playlists));
            app_state.view.search_artist_count = page->artist_count;
            app_state.view.search_album_count = page->album_count;
            app_state.view.search_playlist_count = page->playlist_count;
            app_state.view.search_top = page->top;
            app_state.view.search_top_loaded = page->has_top;
        }
    }

    app_state.collection_count = needed;
    app_state.view.list.count = needed;

    if (request->kind == BROWSE_PLAYLISTS && app_state.collection && needed > 0) {
        app_sort_playlists_locked(app_state.collection, needed);
    }

    for (unsigned i = 0; i < needed - start; ++i) {
        app_state.view.list.duration_ms += items[i].duration_ms;
        app_state.view.list.duration_known = app_state.view.list.duration_known && items[i].duration_known;

        if (items[i].disc_number > app_state.view.list.max_disc) {
            app_state.view.list.max_disc = items[i].disc_number;
        }
    }

    app_state.view.list.total = page->total;
    app_state.view.list.next_offset = page->offset + page->limit;
    app_state.view.list.more = page->has_next && needed < LIST_LIMIT;
    snprintf(app_state.view.list.next_after, sizeof(app_state.view.list.next_after), "%s", page->next_after);

    if (request->kind == BROWSE_PROFILE_PLAYLISTS && !app_state.view.list.more) {
        app_state.view.list.total = app_state.view.list.count;
    }

    app_state.view.list.loaded = true;
    app_arrange_list_locked();
    app_follow_play_order_locked(append);
    return true;
}

bool app_list_arrangeable(BrowseKind kind) {
    return kind == BROWSE_PLAYLIST_TRACKS || kind == BROWSE_SAVED_TRACKS || kind == BROWSE_ARTIST_LIKES ||
           kind == BROWSE_SONG_RADIO;
}

// NOTE: Pages arrive one at a time, so a running sum would count up on screen. Show the total
// only once every page is in; a list cut at LIST_LIMIT never reports one. Count scanned items
// (next_offset), not stored rows, since local files are skipped and a filter hides rows.
bool app_list_duration_ready(const ListView *list) {
    if (!list || !list->loaded || list->more) {
        return false;
    }

    return list->next_offset >= list->total && list->duration_known && list->duration_ms > 0;
}

bool content_list_arranged(void) {
    return app_list_arrangeable(app_state.view.list.request.kind) &&
           (app_state.view.list.sort != LIST_SORT_NONE || app_state.view.list.filter[0]);
}

CatalogItem *app_list_item(unsigned index) {
    if (index >= app_state.view.list.count) {
        return NULL;
    }

    return &app_state.collection[content_list_arranged() ? app_state.order[index] : index];
}

static int compare_rows(const void *left, const void *right) {
    unsigned a = *(const unsigned *)left;
    unsigned b = *(const unsigned *)right;
    const CatalogItem *x = &app_state.collection[a];
    const CatalogItem *y = &app_state.collection[b];
    int result = 0;

    if (app_state.view.list.sort == LIST_SORT_TITLE) {
        result = track_compare_text(x->title, y->title);
    }

    if (app_state.view.list.sort == LIST_SORT_ALBUM) {
        result = track_compare_text(x->album_title, y->album_title);
    }

    if (app_state.view.list.sort == LIST_SORT_DURATION) {
        result = (x->duration_ms > y->duration_ms) - (x->duration_ms < y->duration_ms);
    }

    if (app_state.view.list.sort_descending) {
        result = -result;
    }

    return result ? result : (a > b) - (a < b);
}

void app_arrange_list_locked(void) {
    unsigned total = app_state.collection_count;

    if (!content_list_arranged()) {
        if (app_state.order) {
            free(app_state.order);
            app_state.order = NULL;
            app_state.order_capacity = 0;
        }

        app_state.view.list.count = total;
        return;
    }

    if (total == 0 && app_state.order) {
        free(app_state.order);
        app_state.order = NULL;
        app_state.order_capacity = 0;
        app_state.view.list.count = 0;
        return;
    }

    if (app_state.order_capacity > total + 128 && app_state.order_capacity > 256) {
        unsigned *shrunk = realloc(app_state.order, total * sizeof(*shrunk));

        if (shrunk) {
            app_state.order = shrunk;
            app_state.order_capacity = total;
        }
    }

    if (total > app_state.order_capacity) {
        unsigned *grown = realloc(app_state.order, total * sizeof(*grown));

        if (!grown) {
            app_state.view.list.sort = LIST_SORT_NONE;
            app_state.view.list.filter[0] = 0;
            app_state.view.list.count = total;
            return;
        }

        app_state.order = grown;
        app_state.order_capacity = total;
    }

    const char *filter = app_state.view.list.filter;
    unsigned count = 0;

    for (unsigned i = 0; i < total; ++i) {
        const CatalogItem *item = &app_state.collection[i];

        if (track_filter_matches(item->title, item->detail, item->album_title, filter)) {
            app_state.order[count++] = i;
        }
    }

    if (app_state.view.list.sort != LIST_SORT_NONE) {
        qsort(app_state.order, count, sizeof(*app_state.order), compare_rows);
    }

    app_state.view.list.count = count;
}

static bool rearrange(void) {
    app_state.view.list.selected = -1;
    ++app_state.view.list.revision;
    app_arrange_list_locked();
    bool load = content_list_arranged() && app_state.view.list.more;
    platform_unlock();

    if (load) {
        app_load_more();
    }

    app_wake();
    return true;
}

bool app_list_sort(ListSort sort, bool descending) {
    platform_lock();

    if (!app_list_arrangeable(app_state.view.list.request.kind) || !app_state.view.list.loaded) {
        platform_unlock();
        return false;
    }

    app_state.view.list.sort = sort;
    app_state.view.list.sort_descending = sort != LIST_SORT_NONE && descending;
    return rearrange();
}

bool app_list_filter(const char *text) {
    platform_lock();

    if (!app_list_arrangeable(app_state.view.list.request.kind) || !app_state.view.list.loaded) {
        platform_unlock();
        return false;
    }

    copy_utf8(app_state.view.list.filter, sizeof(app_state.view.list.filter), text ? text : "");
    return rearrange();
}

bool app_collection_store(const BrowseRequest *request, const BrowsePage *page, bool append) {
    return content_store_collection(request, page, page->items, append);
}

bool app_collection_store_radio(const BrowseRequest *request, const SongRadio *radio) {
    BrowsePage page = {.count = radio->count, .limit = radio->count, .total = radio->count};
    return content_store_collection(request, &page, radio->tracks, false);
}

void app_store_library(const BrowseRequest *request, const BrowsePage *page) {
    int library = request->kind == BROWSE_SAVED_TRACKS   ? 0
                  : request->kind == BROWSE_SAVED_ALBUMS ? 1
                  : request->kind == BROWSE_PLAYLISTS    ? 2
                                                         : -1;

    if (library >= 0 && request->offset == 0) {
        BrowsePage filtered = *page;

        if (library == 2) {
            app_queue_playlist_hide_page_locked(&filtered, BROWSE_PLAYLISTS);
        }

        app_state.view.library[library] = filtered;
        app_state.view.library_loaded[library] = true;
    }
}

bool app_load_more(void) {
    platform_lock();
    Job job = {.action = ACTION_MORE,
               .browse = app_state.view.list.request,
               .session = app_state.view.session_revision,
               .browse_seq = app_state.browse_seq};
    job.browse.offset = app_state.view.list.next_offset;
    snprintf(job.browse.after, sizeof(job.browse.after), "%s", app_state.view.list.next_after);
    bool ok = app_state.view.authenticated && app_state.view.list.loaded && app_state.view.list.more &&
              !app_state.view.list.loading && app_state.view.list.request.kind != BROWSE_QUEUE;

    if (ok) {
        app_state.view.list.loading = true;
    }

    platform_unlock();

    if (ok && !app_submit(job)) {
        platform_lock();
        if (job.session == app_state.view.session_revision && job.browse_seq == app_state.browse_seq) {
            app_state.view.list.loading = false;
        }
        platform_unlock();
        return false;
    }

    if (ok) {
        app_wake();
    }

    return ok;
}

bool content_store_library_playlists_locked(const BrowsePage *page, unsigned start, bool has_more) {
    BrowsePage filtered = *page;

    app_queue_playlist_hide_page_locked(&filtered, BROWSE_PLAYLISTS);
    page = &filtered;

    unsigned needed = start + page->count;

    if (needed > PLAYLISTS_LIMIT) {
        needed = PLAYLISTS_LIMIT;
    }

    if (needed > app_state.playlist_capacity) {
        unsigned capacity = needed + 32 < PLAYLISTS_LIMIT ? needed + 32 : PLAYLISTS_LIMIT;
        CatalogItem *grown = realloc(app_state.playlists, capacity * sizeof(*app_state.playlists));

        if (!grown) {
            return false;
        }

        app_state.playlists = grown;
        app_state.playlist_capacity = capacity;
    }

    unsigned copy_count = needed > start ? needed - start : 0;

    if (copy_count) {
        memcpy(app_state.playlists + start, page->items, copy_count * sizeof(*app_state.playlists));
    }

    app_sort_playlists_locked(app_state.playlists, needed);
    app_state.view.playlists.count = needed;
    app_state.view.playlists.total = page->total;
    app_state.view.playlists.loaded = true;
    app_state.view.playlists.more = has_more && needed < PLAYLISTS_LIMIT;
    app_state.view.playlists.next_offset = page->offset + page->limit;
    ++app_state.view.playlists.revision;
    return true;
}
