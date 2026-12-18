#include "browse_internal.h"
#include "catalog.h"
#include "core.h"

#include <limits.h>
#include <string.h>

static unsigned word_match_score(const char *token, bool is_last, const char *const *words,
                                 unsigned word_count) {
    size_t len = strlen(token);
    unsigned best = 0;

    for (unsigned i = 0; i < word_count; ++i) {
        if (!strcmp(token, words[i])) {
            return 100;
        }

        if ((len >= 2 || is_last) && !strncmp(words[i], token, len)) {
            best = 70;
        }
    }

    return best;
}

static bool phrase_match(const char *haystack, const char *needle) {
    size_t nlen = strlen(needle);

    if (!nlen) {
        return false;
    }

    const char *found = strstr(haystack, needle);

    while (found) {
        bool left_ok = found == haystack || found[-1] == ' ';
        bool right_ok = found[nlen] == 0 || found[nlen] == ' ';

        if (left_ok && right_ok) {
            return true;
        }

        found = strstr(found + 1, needle);
    }

    return false;
}

static unsigned artist_coherence(const CatalogItem *artist, const char *norm_artist,
                                 const CatalogItem *tracks, unsigned track_count, const CatalogItem *albums,
                                 unsigned album_count) {
    unsigned track_hits = 0;
    unsigned album_hits = 0;

    for (unsigned i = 0; i < track_count && i < 5; ++i) {
        if ((artist->id[0] && catalog_track_has_artist(&tracks[i], artist->id))) {
            ++track_hits;
            continue;
        }

        char norm_detail[256];
        browse_normalize_text(tracks[i].detail, norm_detail, sizeof(norm_detail));

        if (norm_artist[0] && !strcmp(norm_detail, norm_artist)) {
            ++track_hits;
        }
    }

    for (unsigned i = 0; i < album_count && i < 5; ++i) {
        if (artist->id[0] && albums[i].artist_id[0] && !strcmp(albums[i].artist_id, artist->id)) {
            ++album_hits;
            continue;
        }

        char norm_detail[256];
        browse_normalize_text(albums[i].detail, norm_detail, sizeof(norm_detail));

        if (norm_artist[0] && !strcmp(norm_detail, norm_artist)) {
            ++album_hits;
        }
    }

    unsigned score = track_hits * 24 + album_hits * 16;
    return score > 120 ? 120 : score;
}

static unsigned album_coherence(const CatalogItem *album, const char *norm_album, const char *norm_detail,
                                const CatalogItem *tracks, unsigned track_count, bool *is_single_wrapper) {
    unsigned matches = 0;
    *is_single_wrapper = false;

    for (unsigned i = 0; i < track_count && i < 5; ++i) {
        if (album->id[0] && tracks[i].album_id[0] && !strcmp(tracks[i].album_id, album->id)) {
            ++matches;
        } else {
            char t_album[256];
            char t_artist[256];
            browse_normalize_text(tracks[i].album_title, t_album, sizeof(t_album));
            browse_normalize_text(tracks[i].detail, t_artist, sizeof(t_artist));

            if (norm_album[0] && !strcmp(t_album, norm_album) &&
                (!norm_detail[0] || !strcmp(t_artist, norm_detail))) {
                ++matches;
            }
        }

        if (i < 3 && !strcmp(album->album_type, "single")) {
            char t_core[256];
            char t_artist[256];
            browse_normalize_core_title(tracks[i].title, t_core, sizeof(t_core));
            browse_normalize_text(tracks[i].detail, t_artist, sizeof(t_artist));

            if (norm_album[0] && !strcmp(t_core, norm_album) &&
                (!norm_detail[0] || !t_artist[0] || !strcmp(t_artist, norm_detail))) {
                *is_single_wrapper = true;
            }
        }
    }

    unsigned score = matches * 35;
    return score > 140 ? 140 : score;
}

static int score_search_candidate(const SearchContext *ctx, const CatalogItem *item, unsigned index,
                                  const CatalogItem *tracks, unsigned track_count, const CatalogItem *artists,
                                  unsigned artist_count, const CatalogItem *albums, unsigned album_count) {
    (void)artists;
    char norm_title[256];
    char core_title[256];
    char norm_detail[256];
    char norm_guests[256];
    char norm_album[256];

    browse_normalize_text(item->title, norm_title, sizeof(norm_title));
    browse_normalize_core_title(item->title, core_title, sizeof(core_title));
    browse_normalize_text(item->detail, norm_detail, sizeof(norm_detail));
    browse_normalize_text(item->guest_artists, norm_guests, sizeof(norm_guests));
    browse_normalize_text(item->album_title, norm_album, sizeof(norm_album));

    char title_buf[256], detail_buf[256], guest_buf[256], album_buf[256];
    copy_utf8(title_buf, sizeof(title_buf), norm_title);
    copy_utf8(detail_buf, sizeof(detail_buf), norm_detail);
    copy_utf8(guest_buf, sizeof(guest_buf), norm_guests);
    copy_utf8(album_buf, sizeof(album_buf), norm_album);

    const char *title_words[SEARCH_WORD_LIMIT];
    const char *detail_words[SEARCH_WORD_LIMIT];
    const char *guest_words[SEARCH_WORD_LIMIT];
    const char *album_words[SEARCH_WORD_LIMIT];
    unsigned n_title = browse_split_words(title_buf, title_words, SEARCH_WORD_LIMIT);
    unsigned n_detail = browse_split_words(detail_buf, detail_words, SEARCH_WORD_LIMIT);
    unsigned n_guest = browse_split_words(guest_buf, guest_words, SEARCH_WORD_LIMIT);
    unsigned n_album = browse_split_words(album_buf, album_words, SEARCH_WORD_LIMIT);

    int score = 0;

    if (ctx->count > 0) {
        size_t clean_len = strlen(ctx->clean);

        if (!strcmp(norm_title, ctx->clean)) {
            score += 340;
        } else if (!strcmp(core_title, ctx->clean)) {
            score += 300;
        } else if (clean_len >= 3 && !strncmp(norm_title, ctx->clean, clean_len)) {
            score += 200;
        } else if (ctx->count >= 2 && phrase_match(norm_title, ctx->clean)) {
            score += 150;
        }

        unsigned title_sum = 0;
        unsigned all_sum = 0;
        unsigned title_hits = 0;
        unsigned detail_hits = 0;

        for (unsigned i = 0; i < ctx->count; ++i) {
            bool is_last = i + 1 == ctx->count;
            unsigned tw = word_match_score(ctx->tokens[i], is_last, title_words, n_title);
            unsigned dw = word_match_score(ctx->tokens[i], is_last, detail_words, n_detail);
            unsigned gw = word_match_score(ctx->tokens[i], is_last, guest_words, n_guest);
            unsigned aw = word_match_score(ctx->tokens[i], is_last, album_words, n_album);

            if (gw > dw) {
                dw = gw;
            }

            unsigned best = tw > dw ? tw : dw;

            if (aw > best) {
                best = aw;
            }

            title_sum += tw;
            all_sum += best;

            if (tw >= 70) {
                ++title_hits;
            }

            if (dw >= 70) {
                ++detail_hits;
            }
        }

        score += (int)((140u * title_sum) / (ctx->count * 100u));

        if (ctx->count >= 2 && all_sum >= ctx->count * 85u && title_hits > 0 && detail_hits > 0) {
            score += 260;
        } else if (title_hits > 0 && all_sum > title_sum) {
            score += (int)((50u * (all_sum - title_sum)) / (ctx->count * 100u));
        } else if (title_hits == 0 && all_sum > 0) {
            score += (int)((20u * all_sum) / (ctx->count * 100u));
        }

        if (n_title > title_hits) {
            unsigned extra = n_title - title_hits;
            score -= (int)(extra > 6 ? 36 : extra * 6);
        }

        if (item->kind == ITEM_ARTIST) {
            unsigned coh = artist_coherence(item, norm_title, tracks, track_count, albums, album_count);

            if (title_hits > 0) {
                score += (int)coh;
            }

            if (coh == 0 && track_count > 0 && !ctx->op_artist) {
                score -= 40;
            }
        } else if (item->kind == ITEM_ALBUM) {
            bool single_wrapper = false;
            unsigned coh =
                album_coherence(item, norm_title, norm_detail, tracks, track_count, &single_wrapper);

            if (single_wrapper) {
                score -= 100;
            } else if (title_hits > 0) {
                score += (int)coh;

                if (!strcmp(item->album_type, "album") && coh > 0) {
                    score += 25;
                }
            }
        } else if (item->kind == ITEM_PLAYLIST) {
            score -= 40;

            if (!strcmp(item->owner_id, "spotify")) {
                score += 65;
            }
        }
    } else if (item->kind == ITEM_ARTIST && !ctx->op_artist && !ctx->op_catalog && track_count > 0) {
        score -= 10;
    }

    if (index < 5) {
        score += (int)((5 - index) * 14);
    }

    score += (int)((item->popularity * 80u) / 100u);

    if (ctx->op_artist && item->kind == ITEM_ARTIST) {
        score += 400;
    }

    if (ctx->op_album && item->kind == ITEM_ALBUM) {
        score += 400;
    }

    if (ctx->op_track && item->kind == ITEM_TRACK) {
        score += 400;
    }

    if (ctx->op_playlist && item->kind == ITEM_PLAYLIST) {
        score += 400;
    }

    if (ctx->op_catalog && (item->kind == ITEM_TRACK || item->kind == ITEM_ALBUM)) {
        score += 220;
    }

    if (ctx->hint_playlist && item->kind == ITEM_PLAYLIST) {
        score += 90;
    }

    if (ctx->hint_album && item->kind == ITEM_ALBUM) {
        score += 70;
    }

    if (ctx->hint_track && item->kind == ITEM_TRACK) {
        score += 70;
    }

    (void)artist_count;
    return score;
}

const CatalogItem *browse_search_top(const char *query, const CatalogItem *tracks, unsigned track_count,
                                     const CatalogItem *artists, unsigned artist_count,
                                     const CatalogItem *albums, unsigned album_count,
                                     const CatalogItem *playlists, unsigned playlist_count) {
    SearchContext ctx;
    browse_parse_query_context(query, &ctx);

    const CatalogItem *best = NULL;
    int best_score = INT_MIN;

    const CatalogItem *const groups[] = {tracks, artists, albums, playlists};
    const unsigned counts[] = {track_count, artist_count, album_count, playlist_count};

    for (unsigned g = 0; g < 4; ++g) {
        unsigned limit = counts[g] < 5 ? counts[g] : 5;

        for (unsigned i = 0; i < limit; ++i) {
            const CatalogItem *item = &groups[g][i];

            if (!item->id[0] && !item->title[0]) {
                continue;
            }

            int score = score_search_candidate(&ctx, item, i, tracks, track_count, artists, artist_count,
                                               albums, album_count);

            if (!best || score > best_score) {
                best = item;
                best_score = score;
            }
        }
    }

    return best;
}
