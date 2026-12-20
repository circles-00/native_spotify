#include "liked_set.h"
#include "browse.h"
#include "yyjson.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool liked_isrc_valid(const char *isrc) {
    if (!isrc || strlen(isrc) != LIKED_ISRC_CAPACITY - 1) {
        return false;
    }

    for (const char *c = isrc; *c; ++c) {
        bool digit = *c >= '0' && *c <= '9';
        bool upper = *c >= 'A' && *c <= 'Z';

        if (!digit && !upper) {
            return false;
        }
    }

    return true;
}

// Stores the ISRC in upper case, or an empty string when it is not a valid ISRC.
static void normalize_isrc(char out[LIKED_ISRC_CAPACITY], const char *isrc) {
    out[0] = 0;

    if (!isrc || strlen(isrc) != LIKED_ISRC_CAPACITY - 1) {
        return;
    }

    for (unsigned i = 0; i < LIKED_ISRC_CAPACITY; ++i) {
        char c = isrc[i];
        out[i] = c >= 'a' && c <= 'z' ? (char)(c - 'a' + 'A') : c;
    }

    if (!liked_isrc_valid(out)) {
        out[0] = 0;
    }
}

static int compare_entries(const void *left, const void *right) {
    return strcmp(((const LikedEntry *)left)->id, ((const LikedEntry *)right)->id);
}

static int compare_isrcs(const void *left, const void *right) {
    return strcmp((const char *)left, (const char *)right);
}

// The index of the first entry whose ID is not below id.
static unsigned id_position(const LikedSet *set, const char *id) {
    unsigned low = 0;
    unsigned high = set->count;

    while (low < high) {
        unsigned middle = low + (high - low) / 2;

        if (strcmp(set->entries[middle].id, id) < 0) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }

    return low;
}

// The index of the first ISRC that is not below isrc.
static unsigned isrc_position(const LikedSet *set, const char *isrc) {
    unsigned low = 0;
    unsigned high = set->isrc_count;

    while (low < high) {
        unsigned middle = low + (high - low) / 2;

        if (strcmp(set->isrcs[middle], isrc) < 0) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }

    return low;
}

bool liked_set_has_id(const LikedSet *set, const char *id) {
    if (!set->count || !id || !id[0]) {
        return false;
    }

    unsigned index = id_position(set, id);
    return index < set->count && !strcmp(set->entries[index].id, id);
}

bool liked_set_has_isrc(const LikedSet *set, const char *isrc) {
    char normalized[LIKED_ISRC_CAPACITY];
    normalize_isrc(normalized, isrc);

    if (!set->isrc_count || !normalized[0]) {
        return false;
    }

    unsigned index = isrc_position(set, normalized);
    return index < set->isrc_count && !strcmp(set->isrcs[index], normalized);
}

unsigned liked_set_ids_for_isrc(const LikedSet *set, const char *isrc, char ids[][23], unsigned limit) {
    char normalized[LIKED_ISRC_CAPACITY];
    normalize_isrc(normalized, isrc);

    if (!normalized[0]) {
        return 0;
    }

    unsigned found = 0;

    for (unsigned i = 0; i < set->count && found < limit; ++i) {
        if (!strcmp(set->entries[i].isrc, normalized)) {
            memcpy(ids[found++], set->entries[i].id, sizeof(ids[0]));
        }
    }

    return found;
}

static bool reserve_entries(LikedSet *set, unsigned needed) {
    if (needed > LIKED_SET_LIMIT) {
        return false;
    }

    if (needed <= set->capacity) {
        return true;
    }

    unsigned capacity = set->capacity ? set->capacity * 2 : 256;

    if (capacity < needed) {
        capacity = needed;
    }

    if (capacity > LIKED_SET_LIMIT) {
        capacity = LIKED_SET_LIMIT;
    }

    LikedEntry *grown = realloc(set->entries, capacity * sizeof(*grown));

    if (!grown) {
        return false;
    }

    set->entries = grown;
    set->capacity = capacity;
    return true;
}

static bool reserve_isrcs(LikedSet *set, unsigned needed) {
    if (needed <= set->isrc_capacity) {
        return true;
    }

    unsigned capacity = set->isrc_capacity ? set->isrc_capacity * 2 : 256;

    if (capacity < needed) {
        capacity = needed;
    }

    char (*grown)[LIKED_ISRC_CAPACITY] = realloc(set->isrcs, capacity * sizeof(*grown));

    if (!grown) {
        return false;
    }

    set->isrcs = grown;
    set->isrc_capacity = capacity;
    return true;
}

static bool index_isrc(LikedSet *set, const char *isrc) {
    if (!isrc[0]) {
        return true;
    }

    if (!reserve_isrcs(set, set->isrc_count + 1)) {
        return false;
    }

    unsigned index = isrc_position(set, isrc);
    memmove(set->isrcs + index + 1, set->isrcs + index, (set->isrc_count - index) * sizeof(*set->isrcs));
    memcpy(set->isrcs[index], isrc, LIKED_ISRC_CAPACITY);
    ++set->isrc_count;
    return true;
}

static void unindex_isrc(LikedSet *set, const char *isrc) {
    if (!isrc[0] || !set->isrc_count) {
        return;
    }

    unsigned index = isrc_position(set, isrc);

    if (index >= set->isrc_count || strcmp(set->isrcs[index], isrc)) {
        return;
    }

    --set->isrc_count;
    memmove(set->isrcs + index, set->isrcs + index + 1, (set->isrc_count - index) * sizeof(*set->isrcs));
}

bool liked_set_insert(LikedSet *set, const char *id, const char *isrc) {
    if (!spotify_id_valid(id)) {
        return false;
    }

    char normalized[LIKED_ISRC_CAPACITY];
    normalize_isrc(normalized, isrc);
    unsigned index = id_position(set, id);

    if (index < set->count && !strcmp(set->entries[index].id, id)) {
        LikedEntry *entry = &set->entries[index];

        if (entry->isrc[0] || !normalized[0]) {
            return true;
        }

        if (!index_isrc(set, normalized)) {
            return false;
        }

        memcpy(entry->isrc, normalized, sizeof(entry->isrc));
        return true;
    }

    if (!reserve_entries(set, set->count + 1) || !index_isrc(set, normalized)) {
        return false;
    }

    memmove(set->entries + index + 1, set->entries + index, (set->count - index) * sizeof(*set->entries));

    LikedEntry *entry = &set->entries[index];
    memcpy(entry->id, id, sizeof(entry->id));
    memcpy(entry->isrc, normalized, sizeof(entry->isrc));
    ++set->count;
    return true;
}

void liked_set_remove(LikedSet *set, const char *id) {
    if (!liked_set_has_id(set, id)) {
        return;
    }

    unsigned index = id_position(set, id);
    unindex_isrc(set, set->entries[index].isrc);

    --set->count;
    memmove(set->entries + index, set->entries + index + 1, (set->count - index) * sizeof(*set->entries));
}

bool liked_set_append(LikedSet *set, const char *id, const char *isrc) {
    if (!spotify_id_valid(id) || !reserve_entries(set, set->count + 1)) {
        return false;
    }

    LikedEntry *entry = &set->entries[set->count++];
    memcpy(entry->id, id, sizeof(entry->id));
    normalize_isrc(entry->isrc, isrc);
    return true;
}

void liked_set_finish(LikedSet *set) {
    if (set->count > 1) {
        qsort(set->entries, set->count, sizeof(*set->entries), compare_entries);
    }

    unsigned kept = 0;

    for (unsigned i = 0; i < set->count; ++i) {
        LikedEntry *entry = &set->entries[i];

        if (kept && !strcmp(set->entries[kept - 1].id, entry->id)) {
            LikedEntry *previous = &set->entries[kept - 1];

            if (!previous->isrc[0]) {
                memcpy(previous->isrc, entry->isrc, sizeof(previous->isrc));
            }

            continue;
        }

        set->entries[kept++] = *entry;
    }

    set->count = kept;
    set->isrc_count = 0;

    if (!reserve_isrcs(set, set->count ? set->count : 1)) {
        return;
    }

    for (unsigned i = 0; i < set->count; ++i) {
        if (set->entries[i].isrc[0]) {
            memcpy(set->isrcs[set->isrc_count++], set->entries[i].isrc, LIKED_ISRC_CAPACITY);
        }
    }

    if (set->isrc_count > 1) {
        qsort(set->isrcs, set->isrc_count, sizeof(*set->isrcs), compare_isrcs);
    }
}

void liked_set_move(LikedSet *target, LikedSet *source) {
    liked_set_free(target);
    *target = *source;
    *source = (LikedSet){0};
}

void liked_set_free(LikedSet *set) {
    free(set->entries);
    free(set->isrcs);
    *set = (LikedSet){0};
}

char *liked_set_write(const LikedSet *set) {
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_val *items = yyjson_mut_arr(doc);

    if (!doc || !root || !items) {
        yyjson_mut_doc_free(doc);
        return NULL;
    }

    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_obj_add_uint(doc, root, "version", LIKED_SET_VERSION);
    yyjson_mut_obj_add_strcpy(doc, root, "account", set->account);
    yyjson_mut_obj_add_uint(doc, root, "total", set->total);
    yyjson_mut_obj_add_int(doc, root, "full_at", set->full_at);

    for (unsigned i = 0; i < set->count; ++i) {
        const LikedEntry *entry = &set->entries[i];
        yyjson_mut_val *pair = yyjson_mut_arr(doc);
        yyjson_mut_arr_add_str(doc, pair, entry->id);
        yyjson_mut_arr_add_str(doc, pair, entry->isrc);
        yyjson_mut_arr_append(items, pair);
    }

    yyjson_mut_obj_add_val(doc, root, "items", items);

    char *text = yyjson_mut_write(doc, 0, NULL);
    yyjson_mut_doc_free(doc);
    return text;
}

bool liked_set_read(LikedSet *set, const char *text) {
    liked_set_free(set);

    yyjson_doc *doc = text ? yyjson_read(text, strlen(text), 0) : NULL;
    yyjson_val *root = yyjson_doc_get_root(doc);
    yyjson_val *version = yyjson_obj_get(root, "version");
    yyjson_val *items = yyjson_obj_get(root, "items");
    const char *account = yyjson_get_str(yyjson_obj_get(root, "account"));
    yyjson_val *total = yyjson_obj_get(root, "total");
    yyjson_val *full_at = yyjson_obj_get(root, "full_at");

    bool ok = yyjson_is_uint(version) && yyjson_get_uint(version) == LIKED_SET_VERSION &&
              yyjson_is_arr(items) && account && account[0] && strlen(account) < sizeof(set->account) &&
              yyjson_is_uint(total) && yyjson_get_uint(total) <= LIKED_SET_LIMIT && yyjson_is_int(full_at);

    if (!ok) {
        yyjson_doc_free(doc);
        return false;
    }

    snprintf(set->account, sizeof(set->account), "%s", account);
    set->total = (unsigned)yyjson_get_uint(total);
    set->full_at = yyjson_get_int(full_at);

    size_t index;
    size_t max;
    yyjson_val *pair;

    yyjson_arr_foreach(items, index, max, pair) {
        const char *id = yyjson_get_str(yyjson_arr_get(pair, 0));
        const char *isrc = yyjson_get_str(yyjson_arr_get(pair, 1));

        if (!spotify_id_valid(id)) {
            continue;
        }

        if (!liked_set_append(set, id, isrc)) {
            ok = false;
            break;
        }
    }

    yyjson_doc_free(doc);

    if (!ok) {
        liked_set_free(set);
        return false;
    }

    liked_set_finish(set);
    return true;
}
