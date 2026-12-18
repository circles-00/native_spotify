#ifndef NATIVE_API_INTERNAL_H
#define NATIVE_API_INTERNAL_H

#include "api.h"
#include "platform.h"

void api_response_free(HttpResponse *response);
bool api_request_url(Spotify *spotify, const char *url, HttpResponse *response);
bool api_request(Spotify *spotify, const char *method, const char *url, const char *body, bool form,
                 HttpResponse *response);
bool api_ensure_token(Spotify *spotify);

void api_rec_fetch_cooccurring_playlists(Spotify *spotify, const char *artist_name, const char *track_title,
                                         unsigned max_playlists, RecCandidate *pool, unsigned *pool_count,
                                         unsigned source_flags, unsigned seed_bit);

#endif
