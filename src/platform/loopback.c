#include "platform.h"
#include "core.h"

#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>

typedef SOCKET NativeSocket;
#define SOCKET_CLOSE closesocket
#else
#include <arpa/inet.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

typedef int NativeSocket;
#define INVALID_SOCKET (-1)
#define SOCKET_ERROR (-1)
#define SOCKET_CLOSE close
#define MSG_NOSIGNAL_FLAG MSG_NOSIGNAL
#endif
#ifndef MSG_NOSIGNAL_FLAG
#define MSG_NOSIGNAL_FLAG 0
#endif

Listener loopback_open(void) {
    NativeSocket listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);

    if (listener == INVALID_SOCKET) {
        return INVALID_LISTENER;
    }

#ifdef _WIN32
    int exclusive = 1;

    if (setsockopt(listener, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char *)&exclusive, sizeof(exclusive))) {
        SOCKET_CLOSE(listener);

        return INVALID_LISTENER;
    }
#else
    int reuse = 1;

    if (setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse))) {
        SOCKET_CLOSE(listener);

        return INVALID_LISTENER;
    }
#endif

    struct sockaddr_in address = {0};
    address.sin_family = AF_INET;
    address.sin_port = htons(43821);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    if (bind(listener, (struct sockaddr *)&address, sizeof(address)) == SOCKET_ERROR ||
        listen(listener, 4) == SOCKET_ERROR) {
        SOCKET_CLOSE(listener);

        return INVALID_LISTENER;
    }

    return (Listener)listener;
}

static bool readable(NativeSocket socket, uint64_t deadline) {
    uint64_t now = platform_seconds();

    if (now >= deadline) {
        return false;
    }

    fd_set set;
    FD_ZERO(&set);
    FD_SET(socket, &set);

    struct timeval timeout = {(long)(deadline - now), 0};

    return select((int)socket + 1, &set, NULL, NULL, &timeout) > 0;
}

bool loopback_authorize(Listener listener, const char *state, char *code, size_t capacity) {
    uint64_t deadline = platform_seconds() + 120;

    while (readable((NativeSocket)listener, deadline)) {
        NativeSocket client = accept((NativeSocket)listener, NULL, NULL);

        if (client == INVALID_SOCKET) {
            return false;
        }

        char request[8192] = {0};
        size_t length = 0;
        uint64_t client_deadline = platform_seconds() + 3;

        if (client_deadline > deadline) {
            client_deadline = deadline;
        }

        while (length < sizeof(request) - 1 && !strstr(request, "\r\n\r\n") &&
               readable(client, client_deadline)) {
            int count = (int)recv(client, request + length, (int)(sizeof(request) - length - 1), 0);

            if (count <= 0) {
                break;
            }

            length += (size_t)count;
            request[length] = 0;
        }

        CallbackResult result =
            strstr(request, "\r\n\r\n") ? callback_result(request, state, code, capacity) : CALLBACK_INVALID;
        bool ok = result == CALLBACK_CODE;

#ifdef __ANDROID__
        const char *ok_response =
            "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\n"
            "Connection: close\r\n\r\n"
            "<!doctype html><html><head><meta charset=\"utf-8\">"
            "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
            "<meta http-equiv=\"refresh\" content=\"0;url=nativespotify://auth-complete\">"
            "<title>Native Spotify</title>"
            "<style>body{margin:0;min-height:100vh;display:grid;place-items:center;background:#121118;"
            "color:#e2e1e7;font-family:system-ui,-apple-system,Segoe UI,sans-serif;text-align:center}"
            ".card{padding:32px 28px;border-radius:16px;background:#18161e;border:1px solid #322f3b;"
            "max-width:340px;margin:16px}h1{margin:0 0 8px;font-size:20px;font-weight:700}"
            "p{margin:0 0 20px;color:#9a96a6;font-size:14px}"
            ".dot{width:40px;height:40px;border-radius:50%;background:#ae8cf2;color:#121118;"
            "display:inline-grid;place-items:center;font-weight:700;font-size:20px;margin-bottom:16px}"
            ".btn{display:inline-block;padding:12px 24px;border-radius:999px;background:#ae8cf2;"
            "color:#121118;font-weight:700;font-size:14px;text-decoration:none}"
            "</style></head><body><div class=\"card\"><div class=\"dot\">&#10003;</div>"
            "<h1>You're signed in</h1>"
            "<p>Returning to Native Spotify...</p>"
            "<a class=\"btn\" href=\"nativespotify://auth-complete\">Open Native Spotify</a></div>"
            "<script>window.location.replace(\"nativespotify://auth-complete\");</script></body></html>\n";
#else
        const char *ok_response =
            "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\n"
            "Connection: close\r\n\r\n"
            "<!doctype html><html><head><meta charset=\"utf-8\"><title>Native Spotify</title>"
            "<style>body{margin:0;min-height:100vh;display:grid;place-items:center;background:#121118;"
            "color:#e2e1e7;font-family:system-ui,-apple-system,Segoe UI,sans-serif;text-align:center}"
            ".card{padding:32px 40px;border-radius:16px;background:#18161e;border:1px solid #322f3b;"
            "max-width:420px}h1{margin:0 0 8px;font-size:20px;font-weight:700}"
            "p{margin:0;color:#9a96a6;font-size:14px}"
            ".dot{width:40px;height:40px;border-radius:50%;background:#ae8cf2;color:#121118;"
            "display:inline-grid;place-items:center;font-weight:700;font-size:20px;margin-bottom:16px}"
            "</style></head><body><div class=\"card\"><div class=\"dot\">&#10003;</div>"
            "<h1>You're signed in</h1>"
            "<p>You can close this tab and return to Native Spotify.</p></div></body></html>\n";
#endif

        const char *response =
            ok ? ok_response
               : "HTTP/1.1 400 Bad Request\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: "
                 "no-store\r\nConnection: close\r\n\r\n"
                 "<!doctype html><html><head><meta charset=\"utf-8\"><title>Native Spotify</title>"
                 "<style>body{margin:0;min-height:100vh;display:grid;place-items:center;background:#121118;"
                 "color:#e2e1e7;font-family:system-ui,-apple-system,Segoe UI,sans-serif;text-align:center}"
                 ".card{padding:32px 40px;border-radius:16px;background:#18161e;border:1px solid #322f3b;"
                 "max-width:420px}h1{margin:0 0 8px;font-size:20px;font-weight:700}"
                 "p{margin:0;color:#9a96a6;font-size:14px}"
                 "</style></head><body><div class=\"card\"><h1>Sign-in not completed</h1>"
                 "<p>Authorization was cancelled or invalid. You can close this tab and return to Native "
                 "Spotify.</p></div></body></html>\n";

        send(client, response, (int)strlen(response), MSG_NOSIGNAL_FLAG);
        SOCKET_CLOSE(client);
        platform_wipe(request, sizeof(request));

        if (result == CALLBACK_DENIED) {
            platform_wipe(code, capacity);
            return false;
        }

        if (ok) {
            return true;
        }
    }

    return false;
}

void loopback_close(Listener listener) {
    if (listener != INVALID_LISTENER) {
        SOCKET_CLOSE((NativeSocket)listener);
    }
}
