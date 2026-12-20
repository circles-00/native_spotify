#include "core.h"
#include "credits.h"
#include "platform.h"
#include "qr.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#define CLOSE_SOCKET closesocket
typedef SOCKET TestSocket;
#else
#include <arpa/inet.h>
#include <dirent.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#define CLOSE_SOCKET close
typedef int TestSocket;
#endif

static unsigned checks;

#define CHECK(expression)                                                                                    \
    do {                                                                                                     \
        ++checks;                                                                                            \
        if (!(expression)) {                                                                                 \
            fprintf(stderr, "%s:%d: %s failed\n", __FILE__, __LINE__, #expression);                          \
            exit(1);                                                                                         \
        }                                                                                                    \
    } while (0)

static void test_encoding(void) {
    char result[128];

    CHECK(base64url((const unsigned char *)"", 0, result, sizeof(result)));
    CHECK(!strcmp(result, ""));
    CHECK(base64url((const unsigned char *)"f", 1, result, sizeof(result)));
    CHECK(!strcmp(result, "Zg"));
    CHECK(base64url((const unsigned char *)"fo", 2, result, sizeof(result)));
    CHECK(!strcmp(result, "Zm8"));
    CHECK(base64url((const unsigned char *)"foo", 3, result, sizeof(result)));
    CHECK(!strcmp(result, "Zm9v"));
    CHECK(!base64url((const unsigned char *)"foo", 3, result, 4));
    CHECK(!base64url((const unsigned char *)"", SIZE_MAX, result, sizeof(result)));

    CHECK(url_encode("hello /+&=é", result, sizeof(result)));
    CHECK(!strcmp(result, "hello%20%2F%2B%26%3D%C3%A9"));
    CHECK(!url_encode("/", result, 3));
    CHECK(!url_encode("", result, 0));
    CHECK(url_encode("-._~AZaz09", result, sizeof(result)));
    CHECK(!strcmp(result, "-._~AZaz09"));
}

static void test_pkce(void) {
    unsigned char digest[32];
    char challenge[44];

    CHECK(platform_sha256("dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk", digest));
    CHECK(base64url(digest, sizeof(digest), challenge, sizeof(challenge)));
    CHECK(!strcmp(challenge, "E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM"));

    Pkce first;
    Pkce second;

    CHECK(pkce_create(&first));
    CHECK(pkce_create(&second));
    CHECK(strlen(first.verifier) == 43);
    CHECK(strlen(first.state) == 43);
    CHECK(strcmp(first.verifier, second.verifier));
    CHECK(strcmp(first.state, second.state));
    CHECK(platform_sha256(first.verifier, digest));
    CHECK(base64url(digest, sizeof(digest), challenge, sizeof(challenge)));
    CHECK(!strcmp(challenge, first.challenge));

    char url[2048];

    CHECK(authorization_url("0123456789abcdef0123456789abcdef", &first, url, sizeof(url)));
    CHECK(strstr(url, "code_challenge_method=S256") != NULL);
    CHECK(strstr(url, "redirect_uri=http%3A%2F%2F127.0.0.1%3A43821%2Fcallback") != NULL);
    CHECK(strstr(url, "client_secret") == NULL);
    CHECK(strstr(url, "user-library-read") != NULL);
    CHECK(strstr(url, "playlist-read-private") != NULL);
    CHECK(strstr(url, "user-read-currently-playing") != NULL);
    CHECK(!authorization_url("bad", &first, url, sizeof(url)));
    CHECK(!authorization_url("0123456789abcdef0123456789abcdef", &first, url, 16));
    CHECK(!client_id_valid(NULL));
    CHECK(!client_id_valid("../../../../../../../../../../../"));
}

static void test_client_id_hint(void) {
    char hint[128];

    CHECK(!client_id_hint("", hint, sizeof(hint)));
    CHECK(hint[0] == 0);
    CHECK(!client_id_hint("   ", hint, sizeof(hint)));
    CHECK(!client_id_hint(NULL, hint, sizeof(hint)));
    CHECK(!client_id_hint("0123456789abcdef0123456789ABCDEF", hint, sizeof(hint)));
    CHECK(!client_id_hint("  0123456789abcdef0123456789abcdef\n", hint, sizeof(hint)));

    CHECK(client_id_hint("0123abcd", hint, sizeof(hint)));
    CHECK(!strcmp(hint, "8 of 32 characters"));

    CHECK(client_id_hint("0123456789abcdef0123456789abcdef0", hint, sizeof(hint)));
    CHECK(strstr(hint, "Too long") != NULL);

    CHECK(client_id_hint("https://developer.spotify.com/dashboard", hint, sizeof(hint)));
    CHECK(strstr(hint, "letters a to f") != NULL);

    CHECK(client_id_hint("0123456789abcdef 0123456789abcdef", hint, sizeof(hint)));
    CHECK(strstr(hint, "letters a to f") != NULL);
}

static void test_callbacks(void) {
    char code[128];

    CHECK(callback_parse("GET /callback?state=expected&code=a%2Bb%2Fc HTTP/1.1\r\n\r\n", "expected", code,
                         sizeof(code)));
    CHECK(!strcmp(code, "a+b/c"));
    CHECK(callback_parse("GET /callback?code=ok&state=expected HTTP/1.1\r\n\r\n", "expected", code,
                         sizeof(code)));

    const char *invalid[] = {"GET /callback?state=wrong&code=secret HTTP/1.1\r\n\r\n",
                             "GET /callback?code=secret HTTP/1.1\r\n\r\n",
                             "GET /callback?state=expected HTTP/1.1\r\n\r\n",
                             "GET /callback?state=expected&code= HTTP/1.1\r\n\r\n",
                             "GET /callback?state=expected&state=wrong&code=secret HTTP/1.1\r\n\r\n",
                             "GET /callback?state=expected&code=secret&code=other HTTP/1.1\r\n\r\n",
                             "GET /callback?state=expected&code=secret&error=access_denied HTTP/1.1\r\n\r\n",
                             "GET /callback?state=expected&code=%00 HTTP/1.1\r\n\r\n",
                             "GET /callback?state=expected&code=%0d%0a HTTP/1.1\r\n\r\n",
                             "GET /callback?state=expected&code=%zz HTTP/1.1\r\n\r\n",
                             "GET /callback?state=expected&code=% HTTP/1.1\r\n\r\n",
                             "GET /other?state=expected&code=secret HTTP/1.1\r\n\r\n",
                             "POST /callback?state=expected&code=secret HTTP/1.1\r\n\r\n",
                             "GET /callback?state=expected&code=secret"};

    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        CHECK(!callback_parse(invalid[i], "expected", code, sizeof(code)));
    }

    CHECK(!callback_parse("GET /callback?state=expected&code=long HTTP/1.1\r\n\r\n", "expected", code, 2));
    CHECK(callback_result("GET /callback?state=expected&error=access_denied HTTP/1.1\r\n\r\n", "expected",
                          code, sizeof(code)) == CALLBACK_DENIED);
    CHECK(callback_result("GET /callback?state=wrong&error=access_denied HTTP/1.1\r\n\r\n", "expected", code,
                          sizeof(code)) == CALLBACK_INVALID);
    CHECK(callback_result("GET /callback?state=expected&error=access_denied&code=secret HTTP/1.1\r\n\r\n",
                          "expected", code, sizeof(code)) == CALLBACK_INVALID);
    CHECK(callback_result("GET /callback?state=expected&error= HTTP/1.1\r\n\r\n", "expected", code,
                          sizeof(code)) == CALLBACK_INVALID);
}

static void test_tokens(void) {
    Tokens tokens = {0};

    CHECK(tokens_parse("{\"access_token\":\"access\",\"refresh_token\":\"refresh\",\"token_type\":\"Bearer\","
                       "\"expires_in\":3600}",
                       100, &tokens));
    CHECK(!strcmp(tokens.access, "access"));
    CHECK(!strcmp(tokens.refresh, "refresh"));
    CHECK(tokens.expires_at == 3700);

    CHECK(tokens_parse("{\"access_token\":\"new\",\"token_type\":\"Bearer\",\"expires_in\":3600}", 200,
                       &tokens));
    CHECK(!strcmp(tokens.refresh, "refresh"));
    CHECK(tokens.expires_at == 3800);

    CHECK(tokens_parse("{\"access_token\":\"new\",\"refresh_token\":\"rotated\",\"token_type\":\"Bearer\","
                       "\"expires_in\":3600}",
                       300, &tokens));
    CHECK(!strcmp(tokens.refresh, "rotated"));

    Tokens before = tokens;
    const char *invalid[] = {
        "not json",
        "{}",
        "{\"access_token\":\"bad\",\"token_type\":\"Other\",\"expires_in\":3600}",
        "{\"access_token\":\"bad\",\"token_type\":\"Bearer\",\"expires_in\":-1}",
        "{\"access_token\":\"bad\",\"token_type\":\"Bearer\",\"expires_in\":0}",
        "{\"access_token\":\"bad\",\"token_type\":\"Bearer\",\"expires_in\":99999999}",
        "{\"access_token\":\"bad\\r\\nInjected: header\",\"token_type\":\"Bearer\",\"expires_in\":3600}",
        "{\"access_token\":\"bad\\u0000extra\",\"token_type\":\"Bearer\",\"expires_in\":3600}",
        "{\"access_token\":\"bad\",\"refresh_token\":null,\"token_type\":\"Bearer\",\"expires_in\":3600}"};

    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        CHECK(!tokens_parse(invalid[i], 100, &tokens));
        CHECK(!memcmp(&tokens, &before, sizeof(tokens)));
    }

    CHECK(!tokens_parse("{\"access_token\":\"bad\",\"token_type\":\"Bearer\",\"expires_in\":3600}",
                        UINT64_MAX, &tokens));

    memset(&tokens, 0, sizeof(tokens));
    CHECK(!tokens_parse("{\"access_token\":\"bad\",\"token_type\":\"Bearer\",\"expires_in\":3600}", 0,
                        &tokens));
}

static void test_playback(void) {
    Playback playback;

    CHECK(playback_parse("{\"is_playing\":true,\"item\":{\"name\":\"Björk – "
                         "Jóga\",\"artists\":[{\"name\":\"Björk\"}]},\"device\":{\"name\":\"Desktop\"}}",
                         &playback));
    CHECK(playback.playing);
    CHECK(!strcmp(playback.title, "Björk – Jóga"));
    CHECK(!strcmp(playback.artist, "Björk"));
    CHECK(!strcmp(playback.device, "Desktop"));

    CHECK(playback_parse("{\"is_playing\":false,\"item\":null}", &playback));
    CHECK(!playback.playing);
    CHECK(!strcmp(playback.title, "Nothing playing"));
    CHECK(!playback_parse("{}", &playback));
    CHECK(!playback_parse("null", &playback));

    char long_title[800];

    for (size_t i = 0; i < 600; i += 3) {
        memcpy(long_title + i, "♫", 3);
    }

    long_title[600] = 0;

    char json[1024];
    snprintf(json, sizeof(json), "{\"is_playing\":true,\"item\":{\"name\":\"%s\"}}", long_title);

    CHECK(playback_parse(json, &playback));
    CHECK(strlen(playback.title) == 510);
    CHECK((unsigned char)playback.title[509] == 0xab);
}

static void callback_client(void *argument) {
    const char *requests[] = {
        "GET /callback?state=wrong&code=bad HTTP/1.1\r\nHost: 127.0.0.1:43821\r\n\r\n",
        argument
            ? (const char *)argument
            : "GET /callback?state=integration&code=actual-code HTTP/1.1\r\nHost: 127.0.0.1:43821\r\n\r\n"};

    for (size_t i = 0; i < 2; ++i) {
        TestSocket client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        struct sockaddr_in address = {0};
        address.sin_family = AF_INET;
        address.sin_port = htons(43821);
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

        if (connect(client, (struct sockaddr *)&address, sizeof(address))) {
            fprintf(stderr, "Loopback test connection failed\n");
            exit(1);
        }

        send(client, requests[i], (int)strlen(requests[i]), 0);

        char response[512];
        recv(client, response, sizeof(response), 0);
        CLOSE_SOCKET(client);
    }
}

static void test_loopback(void) {
    Listener listener = loopback_open();
    CHECK(listener != INVALID_LISTENER);
    CHECK(loopback_open() == INVALID_LISTENER);
    CHECK(platform_start_thread(callback_client, NULL));

    char code[128];
    CHECK(loopback_authorize(listener, "integration", code, sizeof(code)));
    CHECK(!strcmp(code, "actual-code"));

    CHECK(platform_start_thread(callback_client,
                                (void *)"GET /callback?state=integration&error=access_denied "
                                        "HTTP/1.1\r\nHost: 127.0.0.1:43821\r\n\r\n"));
    uint64_t started = platform_milliseconds();
    CHECK(!loopback_authorize(listener, "integration", code, sizeof(code)));
    CHECK(!code[0] && platform_milliseconds() - started < 5000);

    loopback_close(listener);
}

#include "track_order.h"
#include "recommend.h"
#include "friends.h"
#include "catalog.h"
#include "rec_provider.h"
#include "spotify_bridge.h"

static void test_track_order(void) {
    CHECK(track_compare_text("beta", "Alpha") > 0);
    CHECK(track_compare_text("alpha", "ALPHA") == 0);
    CHECK(track_filter_matches("Alpha", "Example Artist", "Second Album", "EXAMPLE album"));
    CHECK(!track_filter_matches("Alpha", "Example Artist", "Second Album", "example missing"));
    CHECK(track_filter_matches("A", "B", "C", " \t"));
}

static CatalogItem make_rec_track(const char *id, const char *title, const char *artist,
                                  unsigned char popularity, bool explicit_content, bool liked) {
    CatalogItem item = {0};
    item.kind = ITEM_TRACK;
    snprintf(item.id, sizeof(item.id), "%s", id);
    snprintf(item.title, sizeof(item.title), "%s", title);
    snprintf(item.detail, sizeof(item.detail), "%s", artist);
    item.playable = true;
    item.popularity = popularity;
    item.explicit_content = explicit_content;
    item.liked = liked;
    return item;
}

static void test_recommendation_engine(void) {
    RecEngine invalid = {.discovery = 110, .seed_count = REC_SEED_LIMIT + 1};
    rec_engine_normalize(&invalid);

    CHECK(invalid.sources == REC_SOURCE_RECENT);
    CHECK(invalid.discovery == 100);
    CHECK(invalid.track_limit == 10);
    CHECK(invalid.seed_count == REC_SEED_LIMIT);
    CHECK(!strcmp(invalid.name, "My Custom Mix"));

    const char *partial = "{\"engines\":[null,{\"discovery\":\"80\",\"allow_explicit\":false,"
                          "\"skip_recent\":1,\"track_limit\":5}]}";
    unsigned loaded = 0;

    CHECK(rec_engines_parse(partial, &invalid, &loaded, 1));
    CHECK(loaded == 1);
    CHECK(!strcmp(invalid.id, "engine-1"));
    CHECK(invalid.discovery == 55);
    CHECK(!invalid.allow_explicit);
    CHECK(!invalid.skip_recent);
    CHECK(invalid.track_limit == 10);

    RecEngine engine;
    rec_engine_default(&engine);
    CHECK(engine.sources == (REC_SOURCE_RECENT | REC_SOURCE_LIKED));
    CHECK(engine.track_limit == 25);

    RecCandidate pool[16];
    unsigned pool_count = 0;

    CatalogItem t1 = make_rec_track("rec0000000000000000001", "Midnight Echo", "Artist A", 80, false, true);
    CatalogItem t1_remaster = make_rec_track("rec0000000000000000002", "Midnight Echo (2024 Remaster)",
                                             "Artist A", 75, false, false);
    CatalogItem t2 = make_rec_track("rec0000000000000000003", "Velvet Sky", "Artist A", 70, false, false);
    CatalogItem t3 = make_rec_track("rec0000000000000000004", "Neon Drift", "Artist B", 30, false, false);
    CatalogItem t4 = make_rec_track("rec0000000000000000005", "Loud Night", "Artist C", 85, true, false);
    CatalogItem t5 = make_rec_track("rec0000000000000000006", "Quiet Morning", "Artist D", 25, false, false);

    rec_candidate_pool_add(pool, &pool_count, 16, &t1, REC_CAND_LIKED);
    rec_candidate_pool_add(pool, &pool_count, 16, &t1_remaster, REC_CAND_SEARCH);
    rec_candidate_pool_add(pool, &pool_count, 16, &t2, REC_CAND_SEARCH);
    rec_candidate_pool_add(pool, &pool_count, 16, &t3, REC_CAND_API);
    rec_candidate_pool_add(pool, &pool_count, 16, &t4, REC_CAND_API);
    rec_candidate_pool_add(pool, &pool_count, 16, &t5, REC_CAND_API);

    CHECK(pool_count == 5);
    CHECK(pool[0].occurrences == 2);

    engine.diversity = 90;
    engine.allow_explicit = false;
    engine.skip_recent = true;
    engine.prefer_unheard = false;
    engine.discovery = 80;
    engine.popularity = 30;
    engine.track_limit = 10;

    CatalogItem recent[1] = {t2};
    RecContext ctx = {.recent = recent, .recent_count = 1, .engine = &engine, .random_seed = 42};
    RecResult res;
    rec_rank_candidates(pool, pool_count, &ctx, &res);

    CHECK(res.count == 3);
    CHECK(res.unique_artists == 3);

    for (unsigned i = 0; i < res.count; ++i) {
        CHECK(!res.tracks[i].explicit_content);
        CHECK(strcmp(res.tracks[i].id, t2.id) != 0);
    }

    engine.prefer_unheard = true;
    rec_rank_candidates(pool, pool_count, &ctx, &res);
    CHECK(res.count == 2);

    for (unsigned i = 0; i < res.count; ++i) {
        CHECK(strcmp(res.tracks[i].id, t1.id) != 0);
    }

    RecEngine saved[2];
    rec_engine_preset(&saved[0], 1);
    snprintf(saved[0].id, sizeof(saved[0].id), "mix-test-1");
    CHECK(rec_engine_toggle_seed(&saved[0], &t3));
    CHECK(rec_engine_has_seed(&saved[0], t3.id));
    CHECK(saved[0].seed_count == 1);

    rec_engine_preset(&saved[1], 3);
    snprintf(saved[1].id, sizeof(saved[1].id), "mix-test-2");

    char *json = rec_engines_serialize(saved, 2);
    CHECK(json != NULL);

    RecEngine parsed[REC_ENGINE_LIMIT];
    unsigned parsed_count = 0;
    CHECK(rec_engines_parse(json, parsed, &parsed_count, REC_ENGINE_LIMIT));
    CHECK(parsed_count == 2);
    CHECK(!strcmp(parsed[0].id, "mix-test-1"));
    CHECK(!strcmp(parsed[0].name, "Fresh Discovery"));
    CHECK(parsed[0].discovery == 85);
    CHECK(parsed[0].seed_count == 1);
    CHECK(!strcmp(parsed[0].seeds[0].id, t3.id));
    CHECK(!strcmp(parsed[1].id, "mix-test-2"));
    CHECK(parsed[1].popularity == 20);
    free(json);

    CHECK(rec_parse_year("1995-03-13") == 1995);
    CHECK(rec_parse_year("invalid") == 0);

    RecEngine adv;
    rec_engine_default(&adv);
    adv.era_weight = 90;
    adv.discovery = 50;
    adv.popularity = 50;
    adv.skip_recent = false;
    adv.track_limit = 10;

    CatalogItem s1 = make_rec_track("seed000000000000000001", "Seed 90s", "Seed Artist", 60, false, false);
    snprintf(s1.release_date, sizeof(s1.release_date), "1995-05-01");
    rec_engine_toggle_seed(&adv, &s1);
    CHECK(adv.seeds[0].year == 1995);

    CatalogItem bridge_90s =
        make_rec_track("cand000000000000000001", "90s Bridge", "Artist X", 50, false, false);
    snprintf(bridge_90s.release_date, sizeof(bridge_90s.release_date), "1996-02-01");
    CatalogItem distant_2025 =
        make_rec_track("cand000000000000000002", "2025 Track", "Artist Y", 50, false, false);
    snprintf(distant_2025.release_date, sizeof(distant_2025.release_date), "2025-01-01");

    RecCandidate sig_pool[4];
    unsigned sig_count = 0;
    rec_candidate_pool_add_signal(sig_pool, &sig_count, 4, &bridge_90s, REC_CAND_PLAYLIST, 1u, true);
    rec_candidate_pool_add_signal(sig_pool, &sig_count, 4, &bridge_90s, REC_CAND_PLAYLIST, 2u, false);
    rec_candidate_pool_add_signal(sig_pool, &sig_count, 4, &distant_2025, REC_CAND_PLAYLIST, 1u, false);

    RecContext sig_ctx = {.engine = &adv, .random_seed = 7};
    RecResult sig_res;
    rec_rank_candidates(sig_pool, sig_count, &sig_ctx, &sig_res);
    CHECK(sig_res.count == 2);
    CHECK(!strcmp(sig_res.tracks[0].id, bridge_90s.id));
}

static void test_recommendation_song_limits(void) {
    RecEngine engine;
    rec_engine_default(&engine);
    engine.diversity = 0;
    engine.track_limit = 20;
    engine.skip_recent = false;

    CatalogItem seed =
        make_rec_track("seed000000000000000009", "Clair De Lune", "Claude Debussy", 60, false, false);
    CHECK(rec_engine_toggle_seed(&engine, &seed));

    CatalogItem tracks[] = {
        make_rec_track("lune000000000000000001", "Clair de lune - Remastered", "Claude Debussy", 70, false,
                       false),
        make_rec_track("lune000000000000000002", "Claire De Lune", "Pianist One", 60, false, false),
        make_rec_track("lune000000000000000003", "Claire de Lune", "Pianist Two", 60, false, false),
        make_rec_track("lune000000000000000004", "Clair de Lune (From Twilight)", "Pianist Three", 60, false,
                       false),
        make_rec_track("rose000000000000000001", "Roses", "Singer One", 60, false, false),
        make_rec_track("rose000000000000000002", "Roses", "Singer Two", 60, false, false),
        make_rec_track("rose000000000000000003", "Roses", "Singer Three", 60, false, false),
        make_rec_track("arab000000000000000001", "Arabesque No. 1", "Claude Debussy", 60, false, false),
        make_rec_track("gymn000000000000000001", "Gymnopédie No. 1", "Erik Satie", 60, false, false),
    };
    unsigned track_count = sizeof(tracks) / sizeof(tracks[0]);

    RecCandidate pool[16];
    unsigned pool_count = 0;

    for (unsigned i = 0; i < track_count; ++i) {
        rec_candidate_pool_add(pool, &pool_count, 16, &tracks[i], REC_CAND_PLAYLIST);
    }

    RecContext ctx = {.recent = &seed, .recent_count = 1, .engine = &engine, .random_seed = 3};
    RecResult res;
    rec_rank_candidates(pool, pool_count, &ctx, &res);

    unsigned covers = 0;
    unsigned roses = 0;
    bool satie = false;
    bool arabesque = false;

    for (unsigned i = 0; i < res.count; ++i) {
        CHECK(strcmp(res.tracks[i].id, "lune000000000000000001") != 0);

        covers += !strncmp(res.tracks[i].id, "lune", 4);
        roses += !strncmp(res.tracks[i].id, "rose", 4);
        satie = satie || !strncmp(res.tracks[i].id, "gymn", 4);
        arabesque = arabesque || !strncmp(res.tracks[i].id, "arab", 4);
    }

    CHECK(covers == 1);
    CHECK(roses == 2);
    CHECK(satie && arabesque);
    CHECK(res.count == 5);
}

static void test_recommendation_providers(void) {
    CHECK(rec_provider_choice_parse("builtin") == REC_PROVIDER_BUILTIN);
    CHECK(rec_provider_choice_parse("spotify") == REC_PROVIDER_SPOTIFY);
    CHECK(rec_provider_choice_parse("unknown") == REC_PROVIDER_AUTO);
    CHECK(rec_provider_choice_parse(NULL) == REC_PROVIDER_AUTO);
    CHECK(!strcmp(rec_provider_choice_name(REC_PROVIDER_SPOTIFY), "spotify"));
    CHECK(!strcmp(rec_provider_choice_name((RecProviderChoice)9), "auto"));
    CHECK(rec_provider_allows_bridge(REC_PROVIDER_AUTO));
    CHECK(!rec_provider_allows_bridge(REC_PROVIDER_BUILTIN));
    CHECK(rec_provider_allows_bridge(REC_PROVIDER_SPOTIFY));

    CatalogItem spotify_mix = {
        .kind = ITEM_PLAYLIST,
        .id = "37i9dQZF1E38NrvjC0wEqj",
        .title = "Daily Mix 2",
        .owner_id = "spotify",
    };
    BrowseRequest mix_req = {0};
    CHECK(item_browse_request(&spotify_mix, &mix_req));
    CHECK(mix_req.kind == BROWSE_PLAYLIST_TRACKS && !strcmp(mix_req.owner_id, "spotify"));

    RecRequest request = {.seed_bit_base = 2};
    CHECK(rec_seed_bit(&request, 0) == (1u << 2) && rec_seed_bit(&request, 40) == (1u << 15));

    const char *uris[2] = {"spotify:station:track:0123456789abcdefghijkl",
                           "spotify:playlist:37i9dQZF1E38NrvjC0wEqj"};
    const char *json =
        "{\"contexts\":[{\"uri\":\"spotify:playlist:37i9dQZF1E38NrvjC0wEqj\",\"tracks\":"
        "[\"1111111111111111111111\",\"bad\",\"2222222222222222222222\"]},"
        "{\"uri\":\"spotify:station:track:0123456789abcdefghijkl\",\"tracks\":[],\"error\":\"x\"}]}";
    BridgeContext contexts[2];
    CHECK(bridge_parse_contexts(json, uris, 2, contexts));
    CHECK(!contexts[0].ok && contexts[0].count == 0);
    CHECK(contexts[1].ok && contexts[1].count == 2 && !strcmp(contexts[1].ids[1], "2222222222222222222222"));
    CHECK(!bridge_parse_contexts("{}", uris, 2, contexts));
    CHECK(!bridge_parse_contexts(NULL, uris, 2, contexts));

    const char *made =
        "{\"playlists\":[{\"id\":\"37i9dQZF1E38NrvjC0wEqj\",\"name\":\"Daily Mix 2\","
        "\"description\":\"Artist and more\",\"image\":\"https://i.scdn.co/image/x\"},"
        "{\"id\":\"short\",\"name\":\"Broken\"},"
        "{\"id\":\"37i9dQZEVXcNnt6Vav5sr5\",\"name\":\"Discover Weekly\",\"image\":\"http://x\"}]}";
    BridgePlaylist playlists[4];
    CHECK(bridge_parse_made_for_you(made, playlists, 4) == 2);
    CHECK(!strcmp(playlists[0].name, "Daily Mix 2") &&
          !strcmp(playlists[0].image, "https://i.scdn.co/image/x"));
    CHECK(!strcmp(playlists[1].id, "37i9dQZEVXcNnt6Vav5sr5") && !playlists[1].image[0]);
    CHECK(bridge_parse_made_for_you(made, playlists, 1) == 1);

    const char *batch =
        "{\"tracks\":[{\"id\":\"1111111111111111111111\",\"name\":\"One\",\"type\":\"track\","
        "\"artists\":[{\"id\":\"3333333333333333333333\",\"name\":\"Band\"}],\"popularity\":61},"
        "null,{\"id\":\"2222222222222222222222\",\"name\":\"Two\",\"type\":\"track\"}]}";
    CatalogItem tracks[3];
    CHECK(catalog_parse_tracks_batch(batch, tracks, 3) == 2);
    CHECK(!strcmp(tracks[0].detail, "Band") && tracks[0].popularity == 61);
    CHECK(!strcmp(tracks[0].artist_id, "3333333333333333333333") && !strcmp(tracks[1].title, "Two"));

    RecEngine engine;
    rec_engine_default(&engine);
    engine.track_limit = 10;
    engine.skip_recent = false;

    RecCandidate pool[8];
    unsigned pool_count = 0;
    CatalogItem ordered[4] = {
        make_rec_track("ordr000000000000000001", "First", "Artist A", 5, false, false),
        make_rec_track("ordr000000000000000002", "Second", "Artist B", 90, false, false),
        make_rec_track("ordr000000000000000003", "Third", "Artist C", 50, false, false),
        make_rec_track("ordr000000000000000004", "Fourth", "Artist D", 70, false, false),
    };

    for (unsigned i = 0; i < 4; ++i) {
        rec_candidate_pool_add(pool, &pool_count, 8, &ordered[i], REC_CAND_API | REC_CAND_STATION);
    }

    RecContext ctx = {.engine = &engine, .random_seed = 11, .keep_order = true};
    RecResult res;
    rec_rank_candidates(pool, pool_count, &ctx, &res);
    CHECK(res.count == 4);

    for (unsigned i = 0; i < 4; ++i) {
        CHECK(!strcmp(res.tracks[i].id, ordered[i].id));
    }
}

static void test_friends_activity(void) {
    const char *sample =
        "{"
        "\"friends\":["
        "{"
        "\"timestamp\":1700000000000,"
        "\"user\":{\"uri\":\"spotify:user:bob\",\"name\":\"Bob\",\"imageUrl\":\"https://img/bob\"},"
        "\"track\":{"
        "\"uri\":\"spotify:track:1111111111111111111111\","
        "\"name\":\"Older Track\","
        "\"imageUrl\":\"https://img/t1\","
        "\"artist\":{\"name\":\"Artist One\"},"
        "\"album\":{\"name\":\"Album One\"},"
        "\"context\":{\"name\":\"Chill Mix\",\"uri\":\"spotify:playlist:abc\"}"
        "}"
        "},"
        "{"
        "\"timestamp\":1700000300000,"
        "\"user\":{\"uri\":\"spotify:user:alice\",\"name\":\"Alice\",\"imageUrl\":\"https://img/alice\"},"
        "\"track\":{"
        "\"uri\":\"spotify:track:2222222222222222222222\","
        "\"name\":\"Newer Track\","
        "\"imageUrl\":\"https://img/t2\","
        "\"artist\":{\"name\":\"Artist Two\"},"
        "\"album\":{\"name\":\"Album Two\"},"
        "\"context\":{\"name\":\"Focus Flow\",\"uri\":\"spotify:playlist:def\"}"
        "}"
        "}"
        "]"
        "}";

    Friends friends = {0};
    CHECK(friends_parse(sample, strlen(sample), &friends));
    CHECK(friends.state == FRIENDS_READY);
    CHECK(friends.connected);
    CHECK(friends.count == 2);
    CHECK(!strcmp(friends.items[0].user_name, "Alice"));
    CHECK(!strcmp(friends.items[0].track_id, "2222222222222222222222"));
    CHECK(!strcmp(friends.items[0].track_name, "Newer Track"));
    CHECK(!strcmp(friends.items[0].artist_name, "Artist Two"));
    CHECK(!strcmp(friends.items[0].context_name, "Focus Flow"));
    CHECK(!strcmp(friends.items[1].user_name, "Bob"));
    CHECK(!strcmp(friends.items[1].track_id, "1111111111111111111111"));

    // A signed Facebook avatar link is far longer than catalog artwork and must not be cut.
    char avatar[600];
    snprintf(avatar, sizeof(avatar), "https://scontent.xx.fbcdn.net/v/a.jpg?q=");
    size_t used = strlen(avatar);
    memset(avatar + used, 'b', 500);
    avatar[used + 500] = 0;

    char long_sample[1024];
    snprintf(long_sample, sizeof(long_sample),
             "{\"friends\":[{\"timestamp\":1,\"user\":{\"uri\":\"spotify:user:fb\",\"name\":\"Fb\","
             "\"imageUrl\":\"%s\"},\"track\":{\"uri\":\"spotify:track:3333333333333333333333\","
             "\"name\":\"T\"}}]}",
             avatar);

    Friends long_friends = {0};
    CHECK(friends_parse(long_sample, strlen(long_sample), &long_friends));
    CHECK(long_friends.count == 1);
    CHECK(!strcmp(long_friends.items[0].user_image, avatar));
    CHECK(artwork_image_url_valid(long_friends.items[0].user_image));

    char age[16] = {0};
    friends_format_age(1700000000000ULL, 1700000030000ULL, age, sizeof(age));
    CHECK(!strcmp(age, "Now"));
    friends_format_age(1700000000000ULL, 1700000600000ULL, age, sizeof(age));
    CHECK(!strcmp(age, "10 min"));
    friends_format_age(1700000000000ULL, 1700007200000ULL, age, sizeof(age));
    CHECK(!strcmp(age, "2 hr"));
    friends_format_age(1700000000000ULL, 1700259200000ULL, age, sizeof(age));
    CHECK(!strcmp(age, "3 d"));
}

static void test_song_credits(void) {
    const char *sample = "{"
                         "\"trackUri\":\"spotify:track:1111111111111111111111\","
                         "\"trackTitle\":\"Midnight Signal\","
                         "\"roleCredits\":["
                         "{"
                         "\"roleTitle\":\"Performers\","
                         "\"artists\":["
                         "{\"uri\":\"spotify:artist:aaaaaaaaaaaaaaaaaaaaaa\",\"name\":\"Daft Band\","
                         "\"subroles\":[\"main artist\",\"vocals\"]},"
                         "{\"uri\":\"spotify:artist:aaaaaaaaaaaaaaaaaaaaaa\",\"name\":\"Daft Band\","
                         "\"subroles\":[\"synthesizer\"]}"
                         "]"
                         "},"
                         "{"
                         "\"roleTitle\":\"Writers\","
                         "\"artists\":["
                         "{\"creatorUri\":\"spotify:artist:bbbbbbbbbbbbbbbbbbbbbb\",\"name\":\"Alex Writer\","
                         "\"subroles\":[\"composer\",\"lyricist\",\"writer\"]},"
                         "{\"name\":\"Unlinked Co-Writer\",\"subroles\":[\"lyricist\"]}"
                         "]"
                         "},"
                         "{"
                         "\"roleTitle\":\"Producers\","
                         "\"artists\":[{\"id\":\"cccccccccccccccccccccc\",\"name\":\"Sam "
                         "Producer\",\"subroles\":[\"producer\"]}]"
                         "},"
                         "{"
                         "\"roleTitle\":\"Mixing\","
                         "\"artists\":[{\"name\":\"Pat Mixer\",\"subroles\":[]}]"
                         "}"
                         "],"
                         "\"sourceNames\":[\"Orbit Records\",\"Orbit Records\",\"Universal Music\"]"
                         "}";

    TrackCredits credits = {.available = true};
    copy_utf8(credits.track_id, sizeof(credits.track_id), "1111111111111111111111");
    CHECK(credits_parse(sample, strlen(sample), &credits));
    CHECK(credits.state == CREDITS_READY);
    CHECK(credits.available);
    CHECK(credits.revision == 1);
    CHECK(!strcmp(credits.track_title, "Midnight Signal"));
    CHECK(credits.role_count == 4);

    CHECK(!strcmp(credits.roles[0].title, "Performed by"));
    CHECK(credits.roles[0].artist_count == 1);
    CHECK(!strcmp(credits.roles[0].artists[0].name, "Daft Band"));
    CHECK(!strcmp(credits.roles[0].artists[0].artist_id, "aaaaaaaaaaaaaaaaaaaaaa"));
    CHECK(!strcmp(credits.roles[0].artists[0].subroles, "Vocals, Synthesizer"));

    CHECK(!strcmp(credits.roles[1].title, "Written by"));
    CHECK(credits.roles[1].artist_count == 2);
    CHECK(!strcmp(credits.roles[1].artists[0].artist_id, "bbbbbbbbbbbbbbbbbbbbbb"));
    CHECK(!strcmp(credits.roles[1].artists[0].subroles, "Composer, Lyricist"));
    CHECK(!strcmp(credits.roles[1].artists[1].name, "Unlinked Co-Writer"));
    CHECK(credits.roles[1].artists[1].artist_id[0] == '\0');

    CHECK(!strcmp(credits.roles[2].title, "Produced by"));
    CHECK(credits.roles[2].artist_count == 1);
    CHECK(!strcmp(credits.roles[2].artists[0].artist_id, "cccccccccccccccccccccc"));
    CHECK(credits.roles[2].artists[0].subroles[0] == '\0');

    CHECK(!strcmp(credits.roles[3].title, "Mixing"));
    CHECK(credits.source_count == 2);
    CHECK(!strcmp(credits.sources[0], "Orbit Records"));
    CHECK(!strcmp(credits.sources[1], "Universal Music"));

    CatalogItem linked = {0};
    CHECK(credits_artist_item(&credits.roles[0].artists[0], &linked));
    CHECK(linked.kind == ITEM_ARTIST);
    CHECK(!strcmp(linked.id, "aaaaaaaaaaaaaaaaaaaaaa"));
    CHECK(!strcmp(linked.title, "Daft Band"));
    CHECK(!credits_artist_item(&credits.roles[1].artists[1], &linked));

    const char *alt = "{\"trackName\":\"Fallback Song\",\"roles\":[{\"title\":\"Written by\","
                      "\"artists\":[{\"name\":\"Solo Writer\"}]}],\"source\":\"Indie Label\"}";
    TrackCredits alt_credits = {0};
    CHECK(credits_parse(alt, strlen(alt), &alt_credits));
    CHECK(!strcmp(alt_credits.track_title, "Fallback Song"));
    CHECK(alt_credits.role_count == 1);
    CHECK(!strcmp(alt_credits.roles[0].artists[0].name, "Solo Writer"));
    CHECK(alt_credits.source_count == 1);
    CHECK(!strcmp(alt_credits.sources[0], "Indie Label"));

    CHECK(!credits_parse("not-json", 8, &alt_credits));
    CHECK(!credits_parse("[]", 2, &alt_credits));

    const char *bridge_tracks_json =
        "{\"tracks\":["
        "{\"id\":\"4cOdK2wGLETKBW3PvgPWqT\",\"title\":\"Never Gonna Give You Up\","
        "\"artist\":\"Rick Astley\",\"artist_id\":\"0gxyHStUsqpMadRV0Di1Qt\","
        "\"guests\":\"Guest One\",\"album\":\"Whenever You Need Somebody\","
        "\"album_id\":\"5Z9iiGl2FcIfa3BMiv6OIw\","
        "\"artwork\":\"https://i.scdn.co/image/ab67616d0000b2735755e164993798e0c9ef7d7a\","
        "\"release_date\":\"1987-11-12\",\"duration_ms\":213573,\"explicit\":false,"
        "\"track_number\":1,\"disc_number\":1,\"popularity\":78},"
        "{\"id\":\"bad\",\"title\":\"Skip\"}"
        "]}";
    CatalogItem parsed_tracks[4] = {0};
    unsigned parsed_count = bridge_parse_tracks(bridge_tracks_json, parsed_tracks, 4);
    CHECK(parsed_count == 1);
    CHECK(parsed_tracks[0].kind == ITEM_TRACK && parsed_tracks[0].playable);
    CHECK(!strcmp(parsed_tracks[0].id, "4cOdK2wGLETKBW3PvgPWqT"));
    CHECK(!strcmp(parsed_tracks[0].title, "Never Gonna Give You Up"));
    CHECK(!strcmp(parsed_tracks[0].detail, "Rick Astley"));
    CHECK(!strcmp(parsed_tracks[0].guest_artists, "Guest One"));
    CHECK(!strcmp(parsed_tracks[0].artist_id, "0gxyHStUsqpMadRV0Di1Qt"));
    CHECK(!strcmp(parsed_tracks[0].album_id, "5Z9iiGl2FcIfa3BMiv6OIw"));
    CHECK(parsed_tracks[0].duration_known && parsed_tracks[0].duration_ms == 213573);
    CHECK(parsed_tracks[0].popularity == 78);
}

#ifndef _WIN32
static unsigned directory_entries(const char *path) {
    DIR *directory = opendir(path);
    unsigned count = 0;

    if (!directory) {
        return 0;
    }

    for (struct dirent *entry = readdir(directory); entry; entry = readdir(directory)) {
        if (strcmp(entry->d_name, ".") && strcmp(entry->d_name, "..")) {
            ++count;
        }
    }

    closedir(directory);
    return count;
}

static void test_atomic_write(void) {
    char directory[] = "/tmp/native-spotify-write-XXXXXX";
    CHECK(mkdtemp(directory) != NULL);

    char path[PLATFORM_PATH_CAPACITY];
    char text[64];
    snprintf(path, sizeof(path), "%s/settings.json", directory);

    // A shorter rewrite replaces the whole file and leaves no temporary behind.
    CHECK(platform_write_file(path, "{\"zoom_percent\":125,\"search_radio\":true}"));
    CHECK(platform_write_file(path, "{}"));
    CHECK(platform_read_file(path, text, sizeof(text)) && !strcmp(text, "{}"));
    CHECK(directory_entries(directory) == 1);

    struct stat info;
    CHECK(stat(path, &info) == 0 && (info.st_mode & 0777) == 0600);

    // A failed write keeps the original file intact.
    CHECK(chmod(directory, 0500) == 0);
    bool denied = !platform_write_file(path, "{\"zoom_percent\":200}");
    CHECK(chmod(directory, 0700) == 0);

    // Root ignores directory permissions, so only check the failure path when it applies.
    if (geteuid() != 0) {
        CHECK(denied);
    }

    if (denied) {
        CHECK(platform_read_file(path, text, sizeof(text)) && !strcmp(text, "{}"));
    }

    CHECK(directory_entries(directory) == 1);

    char missing[PLATFORM_PATH_CAPACITY];
    snprintf(missing, sizeof(missing), "%s/absent/settings.json", directory);
    CHECK(!platform_write_file(missing, "{}"));

    unlink(path);
    rmdir(directory);
}
#endif

static void test_qr_invite_code(void) {
    static QrCode code;

    CHECK(qr_encode("https://spotify.link/AbCdEfGhIjK", &code));
    CHECK(code.size >= 21 && code.size <= QR_SIZE_MAX && (code.size - 17) % 4 == 0);

    // Finder patterns: dark outer ring, light gap, dark centre in three corners.
    unsigned corners[3][2] = {{0, 0}, {code.size - 7, 0}, {0, code.size - 7}};

    for (unsigned i = 0; i < 3; ++i) {
        unsigned x = corners[i][0];
        unsigned y = corners[i][1];
        CHECK(qr_dark(&code, x, y) && qr_dark(&code, x + 6, y + 6));
        CHECK(!qr_dark(&code, x + 1, y + 1) && qr_dark(&code, x + 3, y + 3));
    }

    CHECK(!qr_dark(&code, code.size, 0));

    char long_text[400];
    memset(long_text, 'a', sizeof(long_text) - 1);
    long_text[sizeof(long_text) - 1] = 0;
    CHECK(!qr_encode(long_text, &code) && code.size == 0);
    CHECK(!qr_encode("", &code) && code.size == 0);
}

int main(void) {
    test_qr_invite_code();
    test_track_order();
    test_recommendation_engine();
    test_recommendation_song_limits();
    test_recommendation_providers();
    test_friends_activity();
    test_song_credits();
    CHECK(platform_init());

    test_encoding();
    test_client_id_hint();
    test_pkce();
    test_callbacks();
    test_tokens();
    test_playback();
    test_loopback();

#ifndef _WIN32
    test_atomic_write();
#endif

    printf("PASS: %u checks (encoding, RFC 7636, crypto, callbacks, tokens, playback, real loopback)\n",
           checks);

    return 0;
}
