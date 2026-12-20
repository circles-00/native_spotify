//! Spotify song credits through the shared bridge session.
//!
//! Fetches Spotify's track-credits-view endpoint using the bridge's desktop auth tokens.
//! Output is normalized JSON with roles, credited artists, and source names; tokens never
//! leave this module.

use std::ffi::CString;
use std::os::raw::{c_char, c_int};
use std::panic::{catch_unwind, AssertUnwindSafe};
use std::sync::atomic::Ordering;
use std::sync::Arc;
use std::time::Duration;

use librespot_core::Session;
use serde_json::{json, Value};
use tokio::runtime::Runtime;

use super::{
    cstr_to_string, desktop_auth_tokens, desktop_http_client, format_panic_payload, run_on_worker,
    state, write_c_buffer, CONNECTED,
};

const NOT_CONNECTED: c_int = -2;
const CALL_TIMEOUT: Duration = Duration::from_secs(15);

fn valid_track_id(id: &str) -> bool {
    id.len() == 22 && id.bytes().all(|b| b.is_ascii_alphanumeric())
}

fn connected_session(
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

fn hand_out_json(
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

fn extract_artist_id(entry: &Value) -> String {
    for key in ["uri", "creatorUri"] {
        if let Some(uri) = entry.get(key).and_then(Value::as_str) {
            if let Some(id) = uri.strip_prefix("spotify:artist:") {
                if valid_track_id(id) {
                    return id.to_string();
                }
            }
        }
    }

    if let Some(id) = entry.get("id").and_then(Value::as_str) {
        if valid_track_id(id) {
            return id.to_string();
        }
    }

    String::new()
}

fn normalize_credits(root: &Value, track_id: &str) -> Value {
    let track_title = root
        .get("trackTitle")
        .or_else(|| root.get("trackName"))
        .and_then(Value::as_str)
        .unwrap_or("");

    let mut roles = Vec::new();
    let role_list = root
        .get("roleCredits")
        .or_else(|| root.get("roles"))
        .and_then(Value::as_array);

    if let Some(items) = role_list {
        for role in items {
            let title = role
                .get("roleTitle")
                .or_else(|| role.get("title"))
                .and_then(Value::as_str)
                .unwrap_or("")
                .trim();

            if title.is_empty() {
                continue;
            }

            let mut artists = Vec::new();

            if let Some(artist_list) = role.get("artists").and_then(Value::as_array) {
                for artist in artist_list {
                    let name = artist
                        .get("name")
                        .and_then(Value::as_str)
                        .unwrap_or("")
                        .trim();

                    if name.is_empty() {
                        continue;
                    }

                    let id = extract_artist_id(artist);
                    let mut subroles = Vec::new();

                    if let Some(subs) = artist.get("subroles").and_then(Value::as_array) {
                        for sub in subs {
                            if let Some(text) = sub.as_str() {
                                let clean = text.trim();

                                if !clean.is_empty() {
                                    subroles.push(clean.to_string());
                                }
                            }
                        }
                    }

                    artists.push(json!({
                        "name": name,
                        "id": id,
                        "subroles": subroles,
                    }));
                }
            }

            if !artists.is_empty() {
                roles.push(json!({
                    "roleTitle": title,
                    "artists": artists,
                }));
            }
        }
    }

    let mut sources = Vec::new();

    if let Some(list) = root.get("sourceNames").and_then(Value::as_array) {
        for source in list {
            if let Some(text) = source.as_str() {
                let clean = text.trim();

                if !clean.is_empty() {
                    sources.push(clean.to_string());
                }
            }
        }
    } else if let Some(single) = root.get("source").and_then(Value::as_str) {
        let clean = single.trim();

        if !clean.is_empty() {
            sources.push(clean.to_string());
        }
    }

    json!({
        "trackUri": format!("spotify:track:{track_id}"),
        "trackTitle": track_title,
        "roleCredits": roles,
        "sourceNames": sources,
    })
}

async fn fetch_track_credits(session: &Session, track_id: &str) -> Result<(c_int, String), String> {
    let (access_token, client_token) = desktop_auth_tokens(session).await?;
    let http = desktop_http_client()?;
    let url = format!(
        "https://spclient.wg.spotify.com/track-credits-view/v0/experimental/{track_id}/credits"
    );

    let response = http
        .get(&url)
        .header("Accept", "application/json")
        .header("Authorization", format!("Bearer {access_token}"))
        .header("client-token", &client_token)
        .send()
        .await
        .map_err(|err| format!("Request failed: {err}"))?;

    let status = response.status();

    if status.as_u16() == 401 || status.as_u16() == 403 {
        return Ok((
            NOT_CONNECTED,
            "Spotify sign-in expired. Please sign in again.".to_string(),
        ));
    }

    if status.as_u16() == 404 {
        let empty = json!({
            "trackUri": format!("spotify:track:{track_id}"),
            "trackTitle": "",
            "roleCredits": [],
            "sourceNames": [],
        });
        return Ok((0, empty.to_string()));
    }

    if !status.is_success() {
        return Err(format!("Spotify returned {status}"));
    }

    let root = response
        .json::<Value>()
        .await
        .map_err(|err| format!("Invalid song credits response: {err}"))?;

    Ok((0, normalize_credits(&root, track_id).to_string()))
}

/// Fetches detailed song credits (performers, writers, producers, and sources) for a track.
///
/// Output: `{"trackUri","trackTitle","roleCredits":[{"roleTitle","artists":[{"name","id","subroles"}]}],"sourceNames":[...]}`.
/// Returns 0 on success, -2 when not signed in, -1 on other failures.
#[no_mangle]
pub extern "C" fn spotify_bridge_track_credits(
    track_id: *const c_char,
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

        let Some(id) = cstr_to_string(track_id) else {
            write_c_buffer(error_out, error_capacity, "Invalid track ID");
            return -1;
        };

        if !valid_track_id(&id) {
            write_c_buffer(error_out, error_capacity, "Invalid Spotify track ID");
            return -1;
        }

        let (runtime, session) = match connected_session(error_out, error_capacity) {
            Ok(found) => found,
            Err(code) => return code,
        };

        let fetched = run_on_worker(&runtime, async move {
            match tokio::time::timeout(CALL_TIMEOUT, fetch_track_credits(&session, &id)).await {
                Ok(result) => result,
                Err(_) => Err("Song credits request timed out".to_string()),
            }
        });

        match fetched {
            Ok((0, text)) => hand_out_json(json_out, text, error_out, error_capacity),
            Ok((code, reason)) => {
                write_c_buffer(error_out, error_capacity, &reason);
                code
            }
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

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn valid_track_id_checks_base62_length() {
        assert!(valid_track_id("4cOdK2wGLETKBW3PvgPWqT"));
        assert!(!valid_track_id("short"));
        assert!(!valid_track_id("4cOdK2wGLETKBW3PvgPWq!"));
    }

    #[test]
    fn normalize_credits_handles_spclient_and_alt_shapes() {
        let raw = json!({
            "trackTitle": "Test Song",
            "roleCredits": [
                {
                    "roleTitle": "Performers",
                    "artists": [
                        {
                            "uri": "spotify:artist:0gxyHStUsqpMadRV0Di1Qt",
                            "name": "Rick Astley",
                            "subroles": ["main artist", "vocals"]
                        }
                    ]
                },
                {
                    "roleTitle": "Writers",
                    "artists": [
                        {
                            "creatorUri": "spotify:artist:1111111111111111111111",
                            "name": "Mike Stock",
                            "subroles": ["composer"]
                        },
                        {
                            "name": "  ",
                            "subroles": []
                        }
                    ]
                }
            ],
            "sourceNames": ["BMG", ""]
        });

        let out = normalize_credits(&raw, "4cOdK2wGLETKBW3PvgPWqT");
        assert_eq!(out["trackUri"], "spotify:track:4cOdK2wGLETKBW3PvgPWqT");
        assert_eq!(out["trackTitle"], "Test Song");
        assert_eq!(out["roleCredits"].as_array().unwrap().len(), 2);
        assert_eq!(out["roleCredits"][0]["artists"][0]["id"], "0gxyHStUsqpMadRV0Di1Qt");
        assert_eq!(out["roleCredits"][1]["artists"].as_array().unwrap().len(), 1);
        assert_eq!(out["roleCredits"][1]["artists"][0]["id"], "1111111111111111111111");
        assert_eq!(out["sourceNames"], json!(["BMG"]));
    }
}
