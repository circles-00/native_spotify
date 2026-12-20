#include "browse.h"
#include "core.h"
#include "liked_set.h"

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

#define SINGLE "0000000000000000single"
#define ALBUM "0000000000000000albumA"
#define OTHER "0000000000000000otherB"

static void test_lookup_by_id_and_isrc(void) {
    LikedSet set = {0};

    CHECK(liked_set_insert(&set, SINGLE, "usabc2400001"));
    CHECK(liked_set_insert(&set, OTHER, ""));
    CHECK(!liked_set_insert(&set, "not-an-id", "USABC2400002"));

    CHECK(liked_set_has_id(&set, SINGLE));
    CHECK(liked_set_has_id(&set, OTHER));
    CHECK(!liked_set_has_id(&set, ALBUM));

    // Another release of the same recording matches by ISRC, in any letter case.
    CHECK(liked_set_has_isrc(&set, "USABC2400001"));
    CHECK(liked_set_has_isrc(&set, "usabc2400001"));
    CHECK(!liked_set_has_isrc(&set, "USABC2400009"));
    CHECK(!liked_set_has_isrc(&set, ""));
    CHECK(!liked_set_has_isrc(&set, NULL));

    char ids[4][23];
    CHECK(liked_set_ids_for_isrc(&set, "USABC2400001", ids, 4) == 1);
    CHECK(!strcmp(ids[0], SINGLE));

    liked_set_remove(&set, SINGLE);
    CHECK(!liked_set_has_id(&set, SINGLE));
    CHECK(!liked_set_has_isrc(&set, "USABC2400001"));
    CHECK(set.count == 1);

    liked_set_free(&set);
}

static void test_shared_isrc_stays_until_last_release_is_removed(void) {
    LikedSet set = {0};

    CHECK(liked_set_insert(&set, SINGLE, "USABC2400001"));
    CHECK(liked_set_insert(&set, ALBUM, "USABC2400001"));

    liked_set_remove(&set, SINGLE);
    CHECK(liked_set_has_isrc(&set, "USABC2400001"));

    liked_set_remove(&set, ALBUM);
    CHECK(!liked_set_has_isrc(&set, "USABC2400001"));
    CHECK(set.isrc_count == 0);

    liked_set_free(&set);
}

static void test_build_sorts_and_drops_duplicates(void) {
    LikedSet set = {0};

    CHECK(liked_set_append(&set, OTHER, ""));
    CHECK(liked_set_append(&set, SINGLE, ""));
    CHECK(liked_set_append(&set, OTHER, "USABC2400003"));
    liked_set_finish(&set);

    CHECK(set.count == 2);
    CHECK(strcmp(set.entries[0].id, set.entries[1].id) < 0);
    CHECK(liked_set_has_id(&set, OTHER));

    // A duplicate keeps the ISRC that one of its copies had.
    CHECK(liked_set_has_isrc(&set, "USABC2400003"));

    liked_set_free(&set);
}

static void test_round_trip_and_rejected_files(void) {
    LikedSet set = {0};
    snprintf(set.account, sizeof(set.account), "listener");
    set.total = 3;
    set.full_at = 1766000000;

    CHECK(liked_set_insert(&set, SINGLE, "USABC2400001"));
    CHECK(liked_set_insert(&set, OTHER, ""));

    char *text = liked_set_write(&set);
    CHECK(text != NULL);

    LikedSet read = {0};
    CHECK(liked_set_read(&read, text));
    CHECK(!strcmp(read.account, "listener"));
    CHECK(read.total == 3);
    CHECK(read.full_at == 1766000000);
    CHECK(read.count == 2);
    CHECK(liked_set_has_id(&read, OTHER));
    CHECK(liked_set_has_isrc(&read, "USABC2400001"));

    free(text);

    CHECK(!liked_set_read(&read, "{\"version\":2,\"account\":\"a\",\"total\":0,\"full_at\":1,\"items\":[]}"));
    CHECK(read.count == 0);
    CHECK(!liked_set_read(&read, "{\"version\":1,\"account\":\"\",\"total\":0,\"full_at\":1,\"items\":[]}"));
    CHECK(!liked_set_read(&read, "not json"));
    CHECK(!liked_set_read(&read, NULL));

    // An entry that is not a track ID is skipped rather than failing the whole file.
    CHECK(liked_set_read(&read, "{\"version\":1,\"account\":\"a\",\"total\":1,\"full_at\":1,"
                                "\"items\":[[\"bad\",\"\"],[\"" SINGLE "\",\"\"]]}"));
    CHECK(read.count == 1);

    liked_set_free(&read);
    liked_set_free(&set);
}

static void test_track_and_playback_isrc_parse(void) {
    static const char tracks[] =
        "{\"items\":[{\"added_at\":\"2026-01-01T00:00:00Z\",\"track\":{"
        "\"id\":\"" ALBUM "\",\"name\":\"Song\",\"type\":\"track\","
        "\"external_ids\":{\"isrc\":\"USABC2400001\"},"
        "\"artists\":[{\"id\":\"0000000000000000artist\",\"name\":\"A\"}],"
        "\"album\":{\"id\":\"0000000000000000album1\",\"name\":\"Al\",\"images\":[]}}}],"
        "\"total\":1,\"next\":null,\"offset\":0,\"limit\":50}";
    BrowseRequest request = {.kind = BROWSE_SAVED_TRACKS};
    static TrackPage page;

    CHECK(browse_parse_tracks(tracks, &request, &page));
    CHECK(page.count == 1);
    CHECK(!strcmp(page.items[0].isrc, "USABC2400001"));

    static const char playing[] = "{\"is_playing\":true,\"item\":{\"uri\":\"spotify:track:" ALBUM "\","
                                  "\"type\":\"track\",\"name\":\"Song\","
                                  "\"external_ids\":{\"isrc\":\"USABC2400001\"}}}";
    static Playback playback;

    CHECK(playback_parse(playing, &playback));
    CHECK(!strcmp(playback.isrc, "USABC2400001"));
}

int main(void) {
    test_lookup_by_id_and_isrc();
    test_shared_isrc_stays_until_last_release_is_removed();
    test_build_sorts_and_drops_duplicates();
    test_round_trip_and_rejected_files();
    test_track_and_playback_isrc_parse();

    printf("%u liked set checks passed\n", checks);
    return 0;
}
