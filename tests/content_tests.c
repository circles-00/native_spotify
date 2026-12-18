#include "app_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks;

#define CHECK(expression)                                                                                    \
    do {                                                                                                     \
        ++checks;                                                                                            \
        if (!(expression)) {                                                                                 \
            fprintf(stderr, "%s:%d: %s failed\n", __FILE__, __LINE__, #expression);                          \
            exit(1);                                                                                         \
        }                                                                                                    \
    } while (0)

static void test_collection_pages(void) {
    const BrowseRequest request = {.kind = BROWSE_SAVED_TRACKS};
    static BrowsePage page = {.count = 1, .limit = 2, .total = 3, .has_next = true};
    page.items[0] = (CatalogItem){.title = "Zulu", .duration_known = true, .duration_ms = 100};

    CHECK(app_collection_store(&request, &page, false));
    CHECK(app_state.view.list.next_offset == 2);
    CHECK(app_state.view.list.more);
    CHECK(app_state.view.list.duration_known);

    page.offset = 1;
    page.has_next = false;
    page.items[0] = (CatalogItem){.title = "Alpha", .disc_number = 2};

    CHECK(!app_collection_store(&request, &page, true));
    CHECK(app_state.collection_count == 1);
    CHECK(app_state.view.list.more);

    page.offset = 2;
    app_state.view.list.sort = LIST_SORT_TITLE;

    CHECK(app_collection_store(&request, &page, true));
    CHECK(!app_state.view.list.more);
    CHECK(!app_state.view.list.duration_known);
    CHECK(app_state.view.list.duration_ms == 100);
    CHECK(app_state.view.list.max_disc == 2);
    CHECK(app_list_item(0) == &app_state.collection[1]);

    snprintf(app_state.view.list.filter, sizeof(app_state.view.list.filter), "zul");
    app_arrange_list_locked();

    CHECK(app_state.view.list.count == 1);
    CHECK(app_list_item(0) == &app_state.collection[0]);
    CHECK(app_list_item(1) == NULL);

    page.count = 0;
    CHECK(app_collection_store(&request, &page, false));
    CHECK(!app_state.collection && !app_state.order);
}

static void test_library_first_page(void) {
    BrowseRequest request = {.kind = BROWSE_SAVED_ALBUMS};
    static BrowsePage page = {.count = 1, .items = {{.title = "First"}}};

    app_store_library(&request, &page);
    CHECK(app_state.view.library_loaded[1]);
    CHECK(!app_state.view.library_loaded[0]);
    CHECK(!app_state.view.library_loaded[2]);

    request.offset = 1;
    page.count = 0;
    app_store_library(&request, &page);

    CHECK(app_state.view.library[1].count == 1);
    CHECK(!strcmp(app_state.view.library[1].items[0].title, "First"));
}

static void test_like_precedence(void) {
    CatalogItem track = {.id = "0123456789abcdefghijkl"};
    app_remember_like_locked(track.id, true);
    CHECK(app_song_liked(track.id));

    app_state.likes_ready = true;
    CHECK(!app_song_liked(track.id));

    app_remember_like_locked(track.id, false);
    app_state.likes = &track;
    app_state.likes_count = 1;
    CHECK(app_song_liked(track.id));

    app_state.likes = NULL;
    app_state.likes_count = 0;
}

int main(void) {
    test_collection_pages();
    test_library_first_page();
    test_like_precedence();

    printf("%u content checks passed\n", checks);
    return 0;
}
