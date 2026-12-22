//! Spotify radio stations and "Made for you" playlists through the bridge session.
//!
//! Isolated from Listening Activity: it only borrows the shared session and runtime. Output is
//! JSON with track IDs and playlist names; tokens never leave this module.

use std::collections::HashSet;
use std::ffi::CString;
use std::os::raw::{c_char, c_int, c_uint};
use std::panic::{catch_unwind, AssertUnwindSafe};
use std::sync::atomic::Ordering;
use std::sync::Arc;
use std::time::Duration;

use futures_util::future::join_all;
use librespot_core::{Session, SpotifyId};
use librespot_protocol::playlist4_external::SelectedListContent;
use protobuf::Message;
use serde_json::{json, Value};
use tokio::runtime::Runtime;

use super::{
    cstr_to_string, desktop_auth_tokens, desktop_http_client, format_panic_payload, get_spclient,
    run_on_worker, state, write_c_buffer, CONNECTED,
};

const CONTEXT_LIMIT: usize = 16;
const TRACK_LIMIT: usize = 100;
const PATHFINDER_URL: &str = "https://api-partner.spotify.com/pathfinder/v2/query";
const MADE_FOR_YOU_SECTION: &str = "spotify:section:0JQ5DAUnp4wcj0bCb3wh3S";
const TOP_MIXES_SECTION: &str = "spotify:section:0JQ5DAnM3wGh0gz1MXnu89";
const HOME_SECTION_HASH: &str = "eb3fba2d388cf4fc4d696b1757a58584e9538a3b515ea742e9cc9465807340be";

const NOT_CONNECTED: c_int = -2;
const CALL_TIMEOUT: Duration = Duration::from_secs(15);

pub(super) fn connected_session(
    error_out: *mut c_char,
    error_capacity: usize,
) -> Result<(Arc<Runtime>, Session), c_int> {
    let mutex = match state() {
        Ok(found) => found,
        Err(err) => {
            write_c_buffer(error_out, error_capacity, &err);
            return Err(-1);
        }
    };

    let guard = match mutex.lock() {
        Ok(found) => found,
        Err(_) => {
            write_c_buffer(error_out, error_capacity, "Spotify bridge lock poisoned");
            return Err(-1);
        }
    };

    let Some(session) = guard.session.clone() else {
        CONNECTED.store(false, Ordering::Release);
        write_c_buffer(
            error_out,
            error_capacity,
            "Not signed in to the Spotify bridge",
        );
        return Err(NOT_CONNECTED);
    };

    // NOTE: The lock is released before any network call so Listening Activity is never blocked.
    Ok((guard.runtime.clone(), session))
}

pub(super) fn hand_out_json(
    json_out: *mut *mut c_char,
    text: String,
    error_out: *mut c_char,
    error_capacity: usize,
) -> c_int {
    match CString::new(text) {
        Ok(owned) => {
            unsafe {
                *json_out = owned.into_raw();
            }

            0
        }
        Err(_) => {
            write_c_buffer(error_out, error_capacity, "Response contained NUL byte");
            -1
        }
    }
}

fn track_id_from(uri: Option<&str>, gid: Option<&[u8]>) -> Option<String> {
    if let Some(id) = uri.and_then(|value| value.strip_prefix("spotify:track:")) {
        if id.len() == 22 {
            return Some(id.to_string());
        }
    }

    let raw = gid?;

    if raw.len() != 16 {
        return None;
    }

    SpotifyId::from_raw(raw).ok()?.to_base62().ok()
}

async fn playlist_v2_track_ids(session: &Session, playlist_id: &str, limit: usize) -> Vec<String> {
    let ep = format!("/playlist/v2/playlist/{playlist_id}");
    let Ok(bytes) = get_spclient(session, &ep, "application/x-protobuf").await else {
        return Vec::new();
    };

    let Ok(content) = SelectedListContent::parse_from_bytes(&bytes) else {
        return Vec::new();
    };

    let Some(list) = content.contents.as_ref() else {
        return Vec::new();
    };

    let mut seen = HashSet::new();
    let mut tracks = Vec::new();

    for item in &list.items {
        if tracks.len() >= limit {
            break;
        }

        let Some(id) = track_id_from(Some(item.uri()), None) else {
            continue;
        };

        if seen.insert(id.clone()) {
            tracks.push(id);
        }
    }

    tracks
}

async fn context_track_ids(session: Session, uri: String, limit: usize) -> Value {
    let mut seen = HashSet::new();
    let mut tracks = Vec::new();
    let mut context_err = None;

    match session.spclient().get_context(&uri).await {
        Ok(context) => {
            for page in &context.pages {
                for track in &page.tracks {
                    if tracks.len() >= limit {
                        break;
                    }

                    let Some(id) = track_id_from(track.uri.as_deref(), track.gid.as_deref()) else {
                        continue;
                    };

                    if seen.insert(id.clone()) {
                        tracks.push(id);
                    }
                }
            }
        }
        Err(err) => {
            context_err = Some(format!("{err}"));
        }
    }

    // NOTE: Some Spotify-owned playlists (Daily Mix, Discover Weekly) fail get_context or return
    // empty pages while playlist/v2 returns their full track list.
    if tracks.is_empty() {
        if let Some(playlist_id) = uri.strip_prefix("spotify:playlist:") {
            let fallback = playlist_v2_track_ids(&session, playlist_id, limit).await;

            if !fallback.is_empty() {
                return json!({ "uri": uri, "tracks": fallback });
            }
        }
    }

    if tracks.is_empty() {
        if let Some(err) = context_err {
            return json!({ "uri": uri, "tracks": [], "error": err });
        }
    }

    json!({ "uri": uri, "tracks": tracks })
}

/// Resolves several station or playlist contexts concurrently.
///
/// `uris` is newline separated (`spotify:station:track:<id>`, `spotify:playlist:<id>`, ...).
/// Output: `{"contexts":[{"uri":..., "tracks":["<base62>", ...], "error":"..."?}, ...]}`, in
/// input order. Returns 0 on success, -2 when not signed in, -1 on other failures.
#[no_mangle]
pub extern "C" fn spotify_bridge_contexts(
    uris: *const c_char,
    per_context: c_uint,
    json_out: *mut *mut c_char,
    error_out: *mut c_char,
    error_capacity: usize,
) -> c_int {
    let result = catch_unwind(AssertUnwindSafe(|| {
        if json_out.is_null() {
            write_c_buffer(error_out, error_capacity, "Invalid output pointer");
            return -1;
        }

        unsafe {
            *json_out = std::ptr::null_mut();
        }

        let Some(list) = cstr_to_string(uris) else {
            write_c_buffer(error_out, error_capacity, "Invalid context list");
            return -1;
        };

        let wanted: Vec<String> = list
            .lines()
            .map(str::trim)
            .filter(|uri| uri.starts_with("spotify:"))
            .take(CONTEXT_LIMIT)
            .map(str::to_string)
            .collect();

        if wanted.is_empty() {
            write_c_buffer(error_out, error_capacity, "No Spotify contexts requested");
            return -1;
        }

        let (runtime, session) = match connected_session(error_out, error_capacity) {
            Ok(found) => found,
            Err(code) => return code,
        };

        let limit = (per_context as usize).clamp(1, TRACK_LIMIT);

        let fetched = run_on_worker(&runtime, async move {
            let calls = wanted
                .into_iter()
                .map(|uri| context_track_ids(session.clone(), uri, limit));

            match tokio::time::timeout(CALL_TIMEOUT, join_all(calls)).await {
                Ok(contexts) => Ok(json!({ "contexts": contexts }).to_string()),
                Err(_) => Err("Spotify radio timed out".to_string()),
            }
        });

        match fetched {
            Ok(text) => hand_out_json(json_out, text, error_out, error_capacity),
            Err(err) => {
                write_c_buffer(error_out, error_capacity, &err);
                -1
            }
        }
    }));

    result.unwrap_or_else(|payload| {
        write_c_buffer(error_out, error_capacity, &format_panic_payload(payload));
        -1
    })
}

fn first_image_url(value: &Value) -> Option<String> {
    match value {
        Value::Object(map) => {
            if let Some(url) = map.get("url").and_then(Value::as_str) {
                if url.starts_with("https://") {
                    return Some(url.to_string());
                }
            }

            map.values().find_map(first_image_url)
        }
        Value::Array(items) => items.iter().find_map(first_image_url),
        _ => None,
    }
}

// NOTE: The Pathfinder response shape is private and changes; walk it for playlist-shaped objects
// instead of binding to exact paths.
fn collect_playlists(value: &Value, seen: &mut HashSet<String>, out: &mut Vec<Value>) {
    match value {
        Value::Object(map) => {
            let uri = map.get("uri").and_then(Value::as_str).unwrap_or("");
            let name = map.get("name").and_then(Value::as_str).unwrap_or("");

            if uri.starts_with("spotify:playlist:")
                && !name.is_empty()
                && seen.insert(uri.to_string())
            {
                let description =
                    plain_text(map.get("description").and_then(Value::as_str).unwrap_or(""));
                let image = map
                    .get("images")
                    .and_then(first_image_url)
                    .unwrap_or_default();

                out.push(json!({
                    "id": uri.trim_start_matches("spotify:playlist:"),
                    "name": name,
                    "description": description,
                    "image": image,
                }));
                return;
            }

            for child in map.values() {
                collect_playlists(child, seen, out);
            }
        }
        Value::Array(items) => {
            for child in items {
                collect_playlists(child, seen, out);
            }
        }
        _ => {}
    }
}

async fn home_section(session: &Session, section: &str) -> Result<Value, String> {
    // NOTE: sp_t is a device identifier; Spotify rejects the query without one, any stable hex works.
    let device_id = session.device_id().to_string();

    let body = json!({
        "operationName": "homeSection",
        "variables": {
            "uri": section,
            "timeZone": "UTC",
            "country": session.country(),
            "sp_t": device_id,
            "sectionItemsOffset": 0,
            "sectionItemsLimit": 20,
        },
        "extensions": {
            "persistedQuery": { "version": 1, "sha256Hash": HOME_SECTION_HASH },
        },
    });

    pathfinder(session, body).await
}

pub(super) async fn pathfinder(session: &Session, body: Value) -> Result<Value, String> {
    let (access_token, client_token) = desktop_auth_tokens(session).await?;
    let http = desktop_http_client()?;

    let response = http
        .post(PATHFINDER_URL)
        .header("Authorization", format!("Bearer {access_token}"))
        .header("client-token", &client_token)
        .header("Accept", "application/json")
        .json(&body)
        .send()
        .await
        .map_err(|err| format!("Request failed: {err}"))?;

    if !response.status().is_success() {
        return Err(format!("Spotify returned {}", response.status()));
    }

    let root = response
        .json::<Value>()
        .await
        .map_err(|err| format!("Invalid Pathfinder response: {err}"))?;

    // NOTE: GraphQL reports failures (for example an expired persisted query) inside a 200 response.
    if let Some(message) = root
        .get("errors")
        .and_then(|errors| errors.get(0))
        .and_then(|error| error.get("message"))
        .and_then(Value::as_str)
    {
        return Err(format!("Spotify query failed: {message}"));
    }

    Ok(root)
}

// NOTE: Descriptions embed links like <a href=...>Artist</a>; keep only the visible text.
fn plain_text(html: &str) -> String {
    let mut out = String::with_capacity(html.len());
    let mut in_tag = false;

    for ch in html.chars() {
        match ch {
            '<' => in_tag = true,
            '>' => in_tag = false,
            _ if !in_tag => out.push(ch),
            _ => {}
        }
    }

    out.replace("&amp;", "&")
        .replace("&#x27;", "'")
        .replace("&quot;", "\"")
}

/// Lists the user's "Made for you" and top mix playlists (Daily Mix, Discover Weekly, ...).
///
/// Output: `{"playlists":[{"id","name","description","image"}, ...]}`. Best effort: Spotify's
/// private query can change, so callers must fall back when this fails or returns nothing.
#[no_mangle]
pub extern "C" fn spotify_bridge_made_for_you(
    json_out: *mut *mut c_char,
    error_out: *mut c_char,
    error_capacity: usize,
) -> c_int {
    let result = catch_unwind(AssertUnwindSafe(|| {
        if json_out.is_null() {
            write_c_buffer(error_out, error_capacity, "Invalid output pointer");
            return -1;
        }

        unsafe {
            *json_out = std::ptr::null_mut();
        }

        let (runtime, session) = match connected_session(error_out, error_capacity) {
            Ok(found) => found,
            Err(code) => return code,
        };

        let fetched = run_on_worker(&runtime, async move {
            let mut seen = HashSet::new();
            let mut playlists = Vec::new();
            let mut last_error = String::new();

            // NOTE: Both sections load together; top mixes first so their order wins on duplicates.
            let sections = join_all(
                [TOP_MIXES_SECTION, MADE_FOR_YOU_SECTION]
                    .into_iter()
                    .map(|section| home_section(&session, section)),
            );

            let Ok(results) = tokio::time::timeout(CALL_TIMEOUT, sections).await else {
                return Err("Made for you timed out".to_string());
            };

            for result in results {
                match result {
                    Ok(root) => collect_playlists(&root, &mut seen, &mut playlists),
                    Err(err) => last_error = err,
                }
            }

            if playlists.is_empty() && !last_error.is_empty() {
                return Err(last_error);
            }

            Ok(json!({ "playlists": playlists }).to_string())
        });

        match fetched {
            Ok(text) => hand_out_json(json_out, text, error_out, error_capacity),
            Err(err) => {
                write_c_buffer(error_out, error_capacity, &err);
                -1
            }
        }
    }));

    result.unwrap_or_else(|payload| {
        write_c_buffer(error_out, error_capacity, &format_panic_payload(payload));
        -1
    })
}
