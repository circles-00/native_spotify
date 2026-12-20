#include "api_internal.h"
#include "yyjson.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void api_response_free(HttpResponse *response) {
    if (response->body) {
        platform_wipe(response->body, response->size);
        free(response->body);
    }
}

bool api_request_url(Spotify *spotify, const char *url, HttpResponse *response) {
    return api_request(spotify, "GET", url, NULL, false, response);
}

// All workers, including parallel catalog reads, share this process's Retry-After
// deadlines. Spotify does not publish quota groups, so scope quota errors to
// the affected path and ordinary burst limits to the whole Web API.
typedef struct {
    char client[33];
    char path[256];
    uint64_t until;
    bool quota;
    bool token;
} Cooldown;

static Cooldown pauses[32];

static bool same_scope(const Cooldown *pause, const Spotify *spotify, const char *url, bool token) {
    if (token != pause->token || strcmp(pause->client, spotify->client_id)) {
        return false;
    }

    size_t length = strcspn(url, "?");

    return !pause->path[0] || (strlen(pause->path) == length && !strncmp(pause->path, url, length));
}

bool api_paused(Spotify *spotify, const char *url, bool token, uint64_t now) {
    Cooldown longest = {0};
    platform_lock();

    for (unsigned i = 0; i < sizeof(pauses) / sizeof(pauses[0]); ++i) {
        const Cooldown *pause = &pauses[i];

        if (pause->until > now && pause->until > longest.until && same_scope(pause, spotify, url, token)) {
            longest = *pause;
        }
    }

    platform_unlock();
    spotify->retry_at = longest.until;

    if (!longest.until) {
        return false;
    }

    spotify->last_status = 429;
    snprintf(spotify->message, sizeof(spotify->message), "%s Try again in %llu seconds.",
             longest.quota ? "Spotify quota exhausted." : "Rate limited.",
             (unsigned long long)(longest.until - now));
    return true;
}

void api_record_limit(Spotify *spotify, const char *url, bool token, const HttpResponse *response,
                      uint64_t now) {
    yyjson_doc *doc = response->body ? yyjson_read(response->body, response->size, 0) : NULL;
    yyjson_val *error = yyjson_obj_get(yyjson_doc_get_root(doc), "error");
    bool quota = yyjson_equals_str(yyjson_obj_get(error, "reason"), "QUOTA_EXCEEDED");
    yyjson_doc_free(doc);

    Cooldown incoming = {.until = now + (response->retry_after ? response->retry_after : 60),
                         .quota = quota, .token = token};
    copy_utf8(incoming.client, sizeof(incoming.client), spotify->client_id);
    size_t length = strcspn(url, "?");

    if (quota && length < sizeof(incoming.path)) {
        memcpy(incoming.path, url, length);
    }

    platform_lock();
    Cooldown *slot = &pauses[0];

    for (unsigned i = 0; i < sizeof(pauses) / sizeof(pauses[0]); ++i) {
        Cooldown *pause = &pauses[i];

        if (pause->token == token && !strcmp(pause->client, incoming.client) &&
            !strcmp(pause->path, incoming.path)) {
            slot = pause;
            break;
        }

        if (pause->until < slot->until) {
            slot = pause;
        }
    }

    if (slot->until < incoming.until) {
        *slot = incoming;
    }

    platform_unlock();
    api_paused(spotify, url, token, now);
}

bool api_request(Spotify *spotify, const char *method, const char *url, const char *body, bool form,
                 HttpResponse *response) {
    if (api_paused(spotify, url, form, platform_seconds())) {
        return false;
    }

    spotify->last_status = 0;

    if (!platform_http_timed(method, url, form ? NULL : spotify->tokens.access, body, form,
                             spotify->timeout_ms, response)) {
        snprintf(spotify->message, sizeof(spotify->message), "Network/TLS error. Check your connection.");

        return false;
    }

    if (response->status == 401 && !form) {
        api_response_free(response);
        *response = (HttpResponse){0};
        spotify->tokens.expires_at = 0;

        if (!spotify_ensure_token(spotify) || api_paused(spotify, url, false, platform_seconds())) {
            return false;
        }

        if (!platform_http_timed(method, url, spotify->tokens.access, body, false, spotify->timeout_ms,
                                 response)) {
            snprintf(spotify->message, sizeof(spotify->message),
                     "Network/TLS error after refreshing authorization.");
            return false;
        }
    }

    spotify->last_status = response->status;

    if (response->status >= 200 && response->status < 300) {
        return true;
    }

    switch (response->status) {
    case 429:
        api_record_limit(spotify, url, form, response, platform_seconds());
        break;

    case 400:
        if (form) {
            platform_wipe(&spotify->tokens, sizeof(spotify->tokens));
            snprintf(spotify->message, sizeof(spotify->message),
                     "Spotify could not renew this session. Log in again in your browser.");
            break;
        }

        snprintf(spotify->message, sizeof(spotify->message), "Spotify rejected this playback request.");
        break;

    case 401:
        spotify->tokens.expires_at = 0;
        snprintf(spotify->message, sizeof(spotify->message),
                 "Authorization expired. Retry to refresh, or reconnect.");
        break;

    case 403:
        snprintf(spotify->message, sizeof(spotify->message),
                 "Access denied. Reconnect if scopes changed; check Premium and app allowlist.");
        break;

    case 404:
        snprintf(spotify->message, sizeof(spotify->message), "%s",
                 strstr(url, "/me/player")
                     ? "No active Spotify playback session. Choose a track to start playback."
                     : "Spotify could not find this item, or it is not available to your account.");
        break;

    default:
        snprintf(spotify->message, sizeof(spotify->message), "Spotify request failed (HTTP %d).",
                 response->status);
        break;
    }

    api_response_free(response);
    response->body = NULL;

    return false;
}

static bool exchange(Spotify *spotify, const char *body) {
    HttpResponse response = {0};

    if (!api_request(spotify, "POST", "https://accounts.spotify.com/api/token", body, true, &response)) {
        return false;
    }

    Tokens tokens = spotify->tokens;
    bool ok = tokens_parse(response.body, platform_seconds(), &tokens);
    api_response_free(&response);

    if (!ok) {
        snprintf(spotify->message, sizeof(spotify->message), "Spotify returned an invalid token response.");
    }

    if (ok && !platform_secret_save(spotify->client_id, tokens.refresh)) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "Cannot save refresh token. Check your credential storage, then reconnect.");
        ok = false;
    }

    if (ok) {
        spotify->tokens = tokens;
    }

    platform_wipe(&tokens, sizeof(tokens));

    return ok;
}

bool spotify_ensure_token(Spotify *spotify) {
    if (spotify->tokens.access[0] && spotify->tokens.expires_at > platform_seconds() + 30) {
        return true;
    }

    if (!spotify->tokens.refresh[0]) {
        snprintf(spotify->message, sizeof(spotify->message), "Connect your Spotify account first.");

        return false;
    }

    char encoded[12288];
    char body[12544];

    if (!url_encode(spotify->tokens.refresh, encoded, sizeof(encoded))) {
        return false;
    }

    snprintf(body, sizeof(body), "grant_type=refresh_token&client_id=%s&refresh_token=%s", spotify->client_id,
             encoded);

    bool ok = exchange(spotify, body);

    platform_wipe(encoded, sizeof(encoded));
    platform_wipe(body, sizeof(body));

    return ok;
}

bool spotify_login(Spotify *spotify) {
    if (!client_id_valid(spotify->client_id)) {
        snprintf(spotify->message, sizeof(spotify->message), "Enter a valid Spotify Client ID.");

        return false;
    }

    Pkce pkce = {0};
    char url[2048];
    char code[2048] = {0};
    char encoded[6144] = {0};
    char body[6656] = {0};
    char redirect[128];

    Listener listener = loopback_open();

    if (listener == INVALID_LISTENER) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "Cannot bind 127.0.0.1:43821. Another login may be running.");

        return false;
    }

    bool ok = pkce_create(&pkce) && authorization_url(spotify->client_id, &pkce, url, sizeof(url));

    if (ok && !platform_open_url(url)) {
        loopback_close(listener);
        platform_wipe(&pkce, sizeof(pkce));
        snprintf(spotify->message, sizeof(spotify->message),
                 "Could not open your default browser. Configure a system browser and try Log in again.");
        return false;
    }

    if (ok) {
        if (spotify->notify) {
            spotify->notify(
                "Browser opened. Approve Spotify access, then return here. Waiting up to 120 seconds…");
        }
        ok = loopback_authorize(listener, pkce.state, code, sizeof(code));
    }

    loopback_close(listener);

    if (!ok) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "Login denied, invalid callback, or timed out after 120 seconds.");
    }

    if (ok) {
        if (spotify->notify) {
            spotify->notify("Authorization received. Securing your session and loading Spotify…");
        }
        ok = url_encode(code, encoded, sizeof(encoded)) &&
             url_encode(REDIRECT_URI, redirect, sizeof(redirect));

        if (ok) {
            snprintf(body, sizeof(body),
                     "grant_type=authorization_code&client_id=%s&redirect_uri=%s&code=%s&code_verifier=%s",
                     spotify->client_id, redirect, encoded, pkce.verifier);

            platform_wipe(&spotify->tokens, sizeof(spotify->tokens));
            ok = exchange(spotify, body);
        }
    }

    platform_wipe(&pkce, sizeof(pkce));
    platform_wipe(code, sizeof(code));
    platform_wipe(encoded, sizeof(encoded));
    platform_wipe(body, sizeof(body));

    if (ok) {
        snprintf(spotify->message, sizeof(spotify->message), "Connected. Refresh token saved.");
    }

    return ok;
}

bool spotify_restore(Spotify *spotify) {
    if (!client_id_valid(spotify->client_id)) {
        snprintf(spotify->message, sizeof(spotify->message), "Enter a valid Spotify Client ID.");

        return false;
    }

    if (!platform_secret_load(spotify->client_id, spotify->tokens.refresh, sizeof(spotify->tokens.refresh))) {
        snprintf(spotify->message, sizeof(spotify->message), SIGN_IN_PROMPT);

        return false;
    }

    return spotify_ensure_token(spotify);
}

bool spotify_disconnect(Spotify *spotify) {
    platform_wipe(&spotify->tokens, sizeof(spotify->tokens));

    if (!platform_secret_delete(spotify->client_id)) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "Session cleared, but stored credential could not be deleted. Check your credential storage "
                 "and retry.");

        return false;
    }

    snprintf(spotify->message, sizeof(spotify->message),
             "Disconnected locally. Revoke app access in Spotify account settings if desired.");

    return true;
}

typedef struct {
    ApiCall call;
    Spotify spotify;
} ApiSlot;

static void run_api_slot(void *context) {
    ApiSlot *slot = context;
    slot->call.run(&slot->spotify, slot->call.context);
}

static void merge_api_slot(Spotify *spotify, const Spotify *done, bool *status_taken) {
    bool refreshed = done->tokens.refresh[0] && done->tokens.expires_at > spotify->tokens.expires_at;
    bool revoked = !done->tokens.refresh[0] && spotify->tokens.refresh[0] && done->last_status == 400;

    if (refreshed || revoked) {
        spotify->tokens = done->tokens;
    }

    if (done->retry_at > spotify->retry_at) {
        spotify->retry_at = done->retry_at;
    }

    bool success = done->last_status >= 200 && done->last_status < 300;

    // NOTE: Report a success when any call succeeded, otherwise the first failure.
    if (!*status_taken || (success && !(spotify->last_status >= 200 && spotify->last_status < 300))) {
        spotify->last_status = done->last_status;
        snprintf(spotify->message, sizeof(spotify->message), "%s", done->message);
        *status_taken = true;
    }
}

void api_run_parallel(Spotify *spotify, const ApiCall *calls, unsigned count) {
    if (!count) {
        return;
    }

    // NOTE: Refresh once up front so concurrent copies do not each spend the refresh token.
    if (!spotify_ensure_token(spotify)) {
        return;
    }

    ApiSlot *slots = calloc(count, sizeof(*slots));
    void **arguments = calloc(count, sizeof(*arguments));

    if (!slots || !arguments) {
        free(slots);
        free(arguments);

        for (unsigned i = 0; i < count; ++i) {
            calls[i].run(spotify, calls[i].context);
        }

        return;
    }

    // NOTE: Each call owns a copy so per-call status, message and token refreshes never race.
    for (unsigned i = 0; i < count; ++i) {
        slots[i].call = calls[i];
        slots[i].spotify = *spotify;
        arguments[i] = &slots[i];
    }

    platform_run_parallel(run_api_slot, arguments, count);

    bool status_taken = false;

    for (unsigned i = 0; i < count; ++i) {
        merge_api_slot(spotify, &slots[i].spotify, &status_taken);
        platform_wipe(&slots[i].spotify.tokens, sizeof(slots[i].spotify.tokens));
    }

    free(arguments);
    free(slots);
}

static void run_browse_call(Spotify *spotify, void *context) {
    ApiBrowseCall *call = context;
    call->ok = spotify_browse(spotify, &call->request, &call->page);
}

static void run_tracks_call(Spotify *spotify, void *context) {
    ApiTracksCall *call = context;
    call->ok = spotify_tracks_page(spotify, &call->request, &call->page);
}

void api_browse_parallel(Spotify *spotify, ApiBrowseCall *calls, unsigned count) {
    ApiCall runs[API_PARALLEL_LIMIT];

    if (count > API_PARALLEL_LIMIT) {
        count = API_PARALLEL_LIMIT;
    }

    for (unsigned i = 0; i < count; ++i) {
        runs[i] = (ApiCall){run_browse_call, &calls[i]};
    }

    api_run_parallel(spotify, runs, count);
}

void api_tracks_parallel(Spotify *spotify, ApiTracksCall *calls, unsigned count) {
    ApiCall runs[API_PARALLEL_LIMIT];

    if (count > API_PARALLEL_LIMIT) {
        count = API_PARALLEL_LIMIT;
    }

    for (unsigned i = 0; i < count; ++i) {
        runs[i] = (ApiCall){run_tracks_call, &calls[i]};
    }

    api_run_parallel(spotify, runs, count);
}
