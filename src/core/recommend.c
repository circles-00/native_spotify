#include "recommend_internal.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "yyjson.h"

void copy_text(char *out, size_t capacity, const char *value) {
    if (!capacity) {
        return;
    }

    if (!value) {
        out[0] = 0;
        return;
    }

    size_t length = strlen(value);

    if (length >= capacity) {
        length = capacity - 1;
    }

    memcpy(out, value, length);
    out[length] = 0;
}

static unsigned clamp_u(unsigned value, unsigned minimum, unsigned maximum) {
    if (value < minimum) {
        return minimum;
    }

    if (value > maximum) {
        return maximum;
    }

    return value;
}

const char *rec_preset_name(unsigned preset_index) {
    static const char *names[REC_PRESET_COUNT] = {"Balanced Mix", "Fresh Discovery", "Comfort Rotation",
                                                  "Deep Cuts"};

    return preset_index < REC_PRESET_COUNT ? names[preset_index] : names[0];
}

unsigned rec_parse_year(const char *release_date) {
    if (!release_date || !isdigit((unsigned char)release_date[0]) ||
        !isdigit((unsigned char)release_date[1]) || !isdigit((unsigned char)release_date[2]) ||
        !isdigit((unsigned char)release_date[3])) {
        return 0;
    }

    unsigned year = (unsigned)(release_date[0] - '0') * 1000u + (unsigned)(release_date[1] - '0') * 100u +
                    (unsigned)(release_date[2] - '0') * 10u + (unsigned)(release_date[3] - '0');
    return year >= 1900 && year <= 2100 ? year : 0;
}

void rec_engine_default(RecEngine *engine) {
    memset(engine, 0, sizeof(*engine));
    copy_text(engine->name, sizeof(engine->name), "My Custom Mix");
    engine->sources = REC_SOURCE_RECENT | REC_SOURCE_LIKED;
    engine->discovery = 55;
    engine->diversity = 65;
    engine->popularity = 50;
    engine->era_weight = 40;
    engine->track_limit = 25;
    engine->allow_explicit = true;
    engine->skip_recent = false;
    engine->prefer_unheard = false;
}

void rec_engine_preset(RecEngine *engine, unsigned preset_index) {
    rec_engine_default(engine);
    copy_text(engine->name, sizeof(engine->name), rec_preset_name(preset_index));

    switch (preset_index) {
    case 0:
        engine->sources = REC_SOURCE_RECENT | REC_SOURCE_LIKED;
        engine->discovery = 50;
        engine->diversity = 65;
        engine->popularity = 50;
        engine->track_limit = 25;
        engine->skip_recent = true;
        engine->prefer_unheard = false;
        break;

    case 1:
        engine->sources = REC_SOURCE_RECENT | REC_SOURCE_SEEDS;
        engine->discovery = 85;
        engine->diversity = 80;
        engine->popularity = 35;
        engine->track_limit = 25;
        engine->skip_recent = true;
        engine->prefer_unheard = true;
        break;

    case 2:
        engine->sources = REC_SOURCE_LIKED | REC_SOURCE_RECENT | REC_SOURCE_PLAYLISTS;
        engine->discovery = 20;
        engine->diversity = 50;
        engine->popularity = 65;
        engine->track_limit = 25;
        engine->skip_recent = false;
        engine->prefer_unheard = false;
        break;

    case 3:
        engine->sources = REC_SOURCE_LIKED | REC_SOURCE_ALBUMS;
        engine->discovery = 70;
        engine->diversity = 75;
        engine->popularity = 20;
        engine->track_limit = 25;
        engine->skip_recent = true;
        engine->prefer_unheard = false;
        break;

    default:
        break;
    }
}

void rec_engine_normalize(RecEngine *engine) {
    if (!engine->name[0]) {
        copy_text(engine->name, sizeof(engine->name), "My Custom Mix");
    }

    engine->sources &= REC_SOURCE_ALL;

    if (!engine->sources) {
        engine->sources = REC_SOURCE_RECENT;
    }

    if (engine->seed_count > REC_SEED_LIMIT) {
        engine->seed_count = REC_SEED_LIMIT;
    }

    engine->discovery = clamp_u(engine->discovery, 0, 100);
    engine->diversity = clamp_u(engine->diversity, 0, 100);
    engine->popularity = clamp_u(engine->popularity, 0, 100);
    engine->era_weight = clamp_u(engine->era_weight, 0, 100);
    engine->track_limit = clamp_u(engine->track_limit, 10, REC_RESULT_LIMIT);
}

bool rec_engine_has_seed(const RecEngine *engine, const char *id) {
    if (!engine || !id || !id[0]) {
        return false;
    }

    for (unsigned i = 0; i < engine->seed_count && i < REC_SEED_LIMIT; ++i) {
        if (!strcmp(engine->seeds[i].id, id)) {
            return true;
        }
    }

    return false;
}

bool rec_engine_toggle_seed(RecEngine *engine, const CatalogItem *item) {
    if (!engine || !item || !spotify_id_valid(item->id)) {
        return false;
    }

    for (unsigned i = 0; i < engine->seed_count && i < REC_SEED_LIMIT; ++i) {
        if (!strcmp(engine->seeds[i].id, item->id)) {
            for (unsigned j = i + 1; j < engine->seed_count; ++j) {
                engine->seeds[j - 1] = engine->seeds[j];
            }

            --engine->seed_count;
            return true;
        }
    }

    if (engine->seed_count >= REC_SEED_LIMIT) {
        return false;
    }

    RecSeed *slot = &engine->seeds[engine->seed_count++];
    memset(slot, 0, sizeof(*slot));
    slot->kind = item->kind;
    copy_text(slot->id, sizeof(slot->id), item->id);
    copy_text(slot->title, sizeof(slot->title), item->title);
    copy_text(slot->detail, sizeof(slot->detail), item->detail);
    slot->year = rec_parse_year(item->release_date);
    engine->sources |= REC_SOURCE_SEEDS;
    return true;
}

unsigned rec_max_per_artist(unsigned diversity) {
    if (diversity >= 80) {
        return 1;
    }

    if (diversity >= 55) {
        return 2;
    }

    if (diversity >= 30) {
        return 3;
    }

    return 4;
}

static ItemKind parse_seed_kind(const char *value) {
    if (!value) {
        return ITEM_ARTIST;
    }

    if (!strcmp(value, "track")) {
        return ITEM_TRACK;
    }

    if (!strcmp(value, "playlist")) {
        return ITEM_PLAYLIST;
    }

    if (!strcmp(value, "album")) {
        return ITEM_ALBUM;
    }

    return ITEM_ARTIST;
}

static const char *seed_kind_name(ItemKind kind) {
    switch (kind) {
    case ITEM_TRACK:
        return "track";

    case ITEM_PLAYLIST:
        return "playlist";

    case ITEM_ALBUM:
        return "album";

    case ITEM_ARTIST:
    default:
        return "artist";
    }
}

bool rec_engines_parse(const char *json, RecEngine *engines, unsigned *count, unsigned limit) {
    if (!count) {
        return false;
    }

    *count = 0;

    if (!json || !engines || !limit) {
        return false;
    }

    yyjson_doc *doc = yyjson_read(json, strlen(json), 0);

    if (!doc) {
        return false;
    }

    yyjson_val *root = yyjson_doc_get_root(doc);
    yyjson_val *arr = yyjson_obj_get(root, "engines");

    if (!yyjson_is_arr(arr)) {
        yyjson_doc_free(doc);
        return false;
    }

    for (size_t i = 0; i < yyjson_arr_size(arr) && *count < limit; ++i) {
        yyjson_val *entry = yyjson_arr_get(arr, i);

        if (!yyjson_is_obj(entry)) {
            continue;
        }

        RecEngine engine;
        rec_engine_default(&engine);

        yyjson_val *v = NULL;

        if ((v = yyjson_obj_get(entry, "id")) && yyjson_is_str(v)) {
            copy_text(engine.id, sizeof(engine.id), yyjson_get_str(v));
        }

        if ((v = yyjson_obj_get(entry, "name")) && yyjson_is_str(v)) {
            copy_text(engine.name, sizeof(engine.name), yyjson_get_str(v));
        }

        if ((v = yyjson_obj_get(entry, "sources")) && yyjson_is_uint(v)) {
            engine.sources = (unsigned)yyjson_get_uint(v);
        }

        if ((v = yyjson_obj_get(entry, "discovery")) && yyjson_is_uint(v)) {
            engine.discovery = (unsigned)yyjson_get_uint(v);
        }

        if ((v = yyjson_obj_get(entry, "diversity")) && yyjson_is_uint(v)) {
            engine.diversity = (unsigned)yyjson_get_uint(v);
        }

        if ((v = yyjson_obj_get(entry, "popularity")) && yyjson_is_uint(v)) {
            engine.popularity = (unsigned)yyjson_get_uint(v);
        }

        if ((v = yyjson_obj_get(entry, "track_limit")) && yyjson_is_uint(v)) {
            engine.track_limit = (unsigned)yyjson_get_uint(v);
        }

        if ((v = yyjson_obj_get(entry, "allow_explicit")) && yyjson_is_bool(v)) {
            engine.allow_explicit = yyjson_get_bool(v);
        }

        if ((v = yyjson_obj_get(entry, "skip_recent")) && yyjson_is_bool(v)) {
            engine.skip_recent = yyjson_get_bool(v);
        }

        if ((v = yyjson_obj_get(entry, "prefer_unheard")) && yyjson_is_bool(v)) {
            engine.prefer_unheard = yyjson_get_bool(v);
        }

        yyjson_val *seeds = yyjson_obj_get(entry, "seeds");

        if (yyjson_is_arr(seeds)) {
            for (size_t s = 0; s < yyjson_arr_size(seeds) && engine.seed_count < REC_SEED_LIMIT; ++s) {
                yyjson_val *seed = yyjson_arr_get(seeds, s);
                yyjson_val *sid = yyjson_obj_get(seed, "id");

                if (!yyjson_is_str(sid) || !spotify_id_valid(yyjson_get_str(sid))) {
                    continue;
                }

                RecSeed *dst = &engine.seeds[engine.seed_count++];
                memset(dst, 0, sizeof(*dst));
                dst->kind = parse_seed_kind(yyjson_get_str(yyjson_obj_get(seed, "kind")));
                copy_text(dst->id, sizeof(dst->id), yyjson_get_str(sid));
                copy_text(dst->title, sizeof(dst->title), yyjson_get_str(yyjson_obj_get(seed, "title")));
                copy_text(dst->detail, sizeof(dst->detail), yyjson_get_str(yyjson_obj_get(seed, "detail")));
            }
        }

        if (!engine.id[0]) {
            snprintf(engine.id, sizeof(engine.id), "engine-%u", *count + 1);
        }

        rec_engine_normalize(&engine);
        engines[(*count)++] = engine;
    }

    yyjson_doc_free(doc);
    return true;
}

char *rec_engines_serialize(const RecEngine *engines, unsigned count) {
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);

    if (!doc) {
        return NULL;
    }

    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_val *arr = yyjson_mut_arr(doc);

    for (unsigned i = 0; i < count && i < REC_ENGINE_LIMIT; ++i) {
        const RecEngine *e = &engines[i];
        yyjson_mut_val *obj = yyjson_mut_obj(doc);

        if (!obj) {
            continue;
        }

        yyjson_mut_obj_add_strcpy(doc, obj, "id", e->id);
        yyjson_mut_obj_add_strcpy(doc, obj, "name", e->name);
        yyjson_mut_obj_add_uint(doc, obj, "sources", e->sources);
        yyjson_mut_obj_add_uint(doc, obj, "discovery", e->discovery);
        yyjson_mut_obj_add_uint(doc, obj, "diversity", e->diversity);
        yyjson_mut_obj_add_uint(doc, obj, "popularity", e->popularity);
        yyjson_mut_obj_add_uint(doc, obj, "track_limit", e->track_limit);
        yyjson_mut_obj_add_bool(doc, obj, "allow_explicit", e->allow_explicit);
        yyjson_mut_obj_add_bool(doc, obj, "skip_recent", e->skip_recent);
        yyjson_mut_obj_add_bool(doc, obj, "prefer_unheard", e->prefer_unheard);

        yyjson_mut_val *seeds = yyjson_mut_arr(doc);

        for (unsigned s = 0; s < e->seed_count && s < REC_SEED_LIMIT; ++s) {
            yyjson_mut_val *seed = yyjson_mut_obj(doc);

            if (!seed) {
                continue;
            }

            yyjson_mut_obj_add_strcpy(doc, seed, "kind", seed_kind_name(e->seeds[s].kind));
            yyjson_mut_obj_add_strcpy(doc, seed, "id", e->seeds[s].id);
            yyjson_mut_obj_add_strcpy(doc, seed, "title", e->seeds[s].title);
            yyjson_mut_obj_add_strcpy(doc, seed, "detail", e->seeds[s].detail);
            yyjson_mut_arr_append(seeds, seed);
        }

        yyjson_mut_obj_add_val(doc, obj, "seeds", seeds);
        yyjson_mut_arr_append(arr, obj);
    }

    yyjson_mut_obj_add_val(doc, root, "engines", arr);
    char *text = yyjson_mut_write(doc, 0, NULL);
    yyjson_mut_doc_free(doc);
    return text;
}
