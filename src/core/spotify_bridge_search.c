#include "catalog.h"
#include "spotify_bridge.h"
#include "yyjson.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef HAVE_SPOTIFY_BRIDGE
extern int spotify_bridge_search(const char *input, char **json_out, char *error_out,
                                 size_t error_capacity);
extern int spotify_bridge_is_connected(void);
extern void spotify_bridge_free_string(char *text);
#endif

bool bridge_search_available(void) {
#ifdef HAVE_SPOTIFY_BRIDGE
    return bridge_built() && spotify_bridge_is_connected() != 0;
#else
    return false;
#endif
}

static ItemKind top_kind(yyjson_val *top) {
    const char *type = yyjson_get_str(yyjson_obj_get(top, "type"));

    if (type && !strcmp(type, "artist")) {
        return ITEM_ARTIST;
    }

    if (type && !strcmp(type, "album")) {
        return ITEM_ALBUM;
    }

    if (type && !strcmp(type, "playlist")) {
        return ITEM_PLAYLIST;
    }

    return ITEM_TRACK;
}

bool bridge_parse_search(const char *json, const BrowseRequest *request, BrowsePage *page) {
    if (!json || !request || !page || request->kind != BROWSE_SEARCH || !browse_parse(json, request, page)) {
        return false;
    }

    yyjson_doc *doc = yyjson_read(json, strlen(json), 0);
    yyjson_val *top = yyjson_obj_get(yyjson_doc_get_root(doc), "top");
    bool parsed = yyjson_is_obj(top) && catalog_item_parse(top, top_kind(top), &page->top);

    if (parsed) {
        page->has_top = true;
    }

    yyjson_doc_free(doc);
    return true;
}

bool bridge_search(const BrowseRequest *request, BrowsePage *page) {
    if (!request || !page || request->kind != BROWSE_SEARCH || !bridge_search_available()) {
        return false;
    }

#ifndef HAVE_SPOTIFY_BRIDGE
    return false;
#else
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = doc ? yyjson_mut_obj(doc) : NULL;

    if (!root) {
        yyjson_mut_doc_free(doc);
        return false;
    }

    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_obj_add_strcpy(doc, root, "query", request->query);
    yyjson_mut_obj_add_int(doc, root, "filter", (int)request->filter);
    yyjson_mut_obj_add_uint(doc, root, "offset", request->offset);
    char *input = yyjson_mut_write(doc, 0, NULL);
    yyjson_mut_doc_free(doc);

    if (!input) {
        return false;
    }

    char *json = NULL;
    char error[160] = {0};
    int rc = spotify_bridge_search(input, &json, error, sizeof(error));
    bool ok = rc == 0 && bridge_parse_search(json, request, page);

    if (json) {
        spotify_bridge_free_string(json);
    }

    free(input);
    return ok;
#endif
}
