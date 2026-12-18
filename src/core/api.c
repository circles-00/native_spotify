#include "api_internal.h"
#include "catalog.h"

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

bool api_request(Spotify *spotify, const char *method, const char *url, const char *body, bool form,
                    HttpResponse *response) {
    uint64_t now = platform_seconds();

    if (now < spotify->retry_at) {
        spotify->last_status = 429;
        snprintf(spotify->message, sizeof(spotify->message), "Rate limited. Try again in %llu seconds.",
                 (unsigned long long)(spotify->retry_at - now));

        return false;
    }

    spotify->last_status = 0;

    if (!platform_http(method, url, form ? NULL : spotify->tokens.access, body, form, response)) {
        snprintf(spotify->message, sizeof(spotify->message), "Network/TLS error. Check your connection.");

        return false;
    }

    if (response->status == 401 && !form) {
        api_response_free(response);
        *response = (HttpResponse){0};
        spotify->tokens.expires_at = 0;

        if (!api_ensure_token(spotify)) {
            return false;
        }

        if (!platform_http(method, url, spotify->tokens.access, body, false, response)) {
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
        spotify->retry_at = now + (response->retry_after ? response->retry_after : 60);
        snprintf(spotify->message, sizeof(spotify->message),
                 "Spotify quota/rate limit reached. Requests paused.");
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

bool api_ensure_token(Spotify *spotify) {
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

    return api_ensure_token(spotify);
}

bool spotify_ensure_token(Spotify *spotify) {
    return api_ensure_token(spotify);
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
