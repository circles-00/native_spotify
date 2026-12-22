//! Profile follower and following counts and people lists through spclient.
//!
//! Output is normalized JSON and tokens never leave this module.

use std::collections::HashMap;
use std::os::raw::{c_char, c_int};
use std::panic::{catch_unwind, AssertUnwindSafe};
use std::time::Duration;

use librespot_core::Session;
use serde_json::{json, Value};

use super::playlist_mosaic;
use super::stations::{connected_session, hand_out_json};
use super::{cstr_to_string, format_panic_payload, get_spclient, run_on_worker, write_c_buffer};

const CALL_TIMEOUT: Duration = Duration::from_secs(15);
// spclient returns at most this many profiles for one followers/following request.
const PEOPLE_LIMIT: usize = 1000;
// Profile playlists carry no revision, so their background covers use a key distinct from hex revisions.
const PROFILE_COVER_REVISION: &str = "profile";

fn valid_user(user: &str) -> bool {
    !user.is_empty()
        && user.len() < 64
        && user != "."
        && user != ".."
        && user
            .bytes()
            .all(|b| b.is_ascii_alphanumeric() || b == b'.' || b == b'_' || b == b'-')
}

fn finish_output(
    fetched: Result<String, String>,
    json_out: *mut *mut c_char,
    error_out: *mut c_char,
    error_capacity: usize,
) -> c_int {
    match fetched {
        Ok(text) => hand_out_json(json_out, text, error_out, error_capacity),
        Err(err) => {
            write_c_buffer(error_out, error_capacity, &err);
            -1
        }
    }
}

fn person_kind(uri: &str) -> Option<(&str, u8)> {
    if let Some(id) = uri.strip_prefix("spotify:user:") {
        return Some((id, 0));
    }

    if let Some(id) = uri.strip_prefix("spotify:artist:") {
        return Some((id, 1));
    }

    uri.strip_prefix("spotify:playlist:").map(|id| (id, 2))
}

fn normalize_people(profiles: &[Value], user: &str) -> Value {
    let mut people = Vec::new();

    for profile in profiles {
        if people.len() >= PEOPLE_LIMIT {
            break;
        }

        let Some(uri) = profile.get("uri").and_then(Value::as_str) else {
            continue;
        };
        let Some((id, kind)) = person_kind(uri).filter(|(id, _)| valid_user(id)) else {
            continue;
        };

        let name = profile
            .get("name")
            .and_then(Value::as_str)
            .filter(|name| !name.is_empty())
            .unwrap_or(id);
        let image = profile
            .get("image_url")
            .and_then(Value::as_str)
            .unwrap_or("");

        people.push(json!({"user": id, "name": name, "image": image, "kind": kind}));
    }

    json!({"user": user, "people": people})
}

fn valid_playlist_id(id: &str) -> bool {
    id.len() == 22 && id.bytes().all(|b| b.is_ascii_alphanumeric())
}

fn normalize_social(value: &Value, user: &str) -> Value {
    let followers = value.get("followers_count").and_then(Value::as_u64);
    let following = value.get("following_count").and_then(Value::as_u64);
    let id = value
        .get("uri")
        .and_then(Value::as_str)
        .and_then(|uri| uri.strip_prefix("spotify:user:"))
        .filter(|id| valid_user(id))
        .unwrap_or(user);
    let name = value.get("name").and_then(Value::as_str).unwrap_or("");
    let image = value.get("image_url").and_then(Value::as_str).unwrap_or("");

    json!({
        "user": user,
        "id": id,
        "name": name,
        "image": image,
        "followers": followers,
        "following": following,
    })
}

fn normalize_profile_playlists(value: &Value, user: &str) -> Result<String, String> {
    let list: &[Value] = match value.get("public_playlists") {
        None | Some(Value::Null) => &[],
        Some(Value::Array(items)) => items,
        Some(_) => return Err("Invalid profile playlists response".to_string()),
    };
    let mut playlists = Vec::new();

    for entry in list {
        let Some(uri) = entry.get("uri").and_then(Value::as_str) else {
            continue;
        };
        let Some(id) = uri.strip_prefix("spotify:playlist:") else {
            continue;
        };
        let Some(name) = entry
            .get("name")
            .and_then(Value::as_str)
            .filter(|name| !name.is_empty())
        else {
            continue;
        };

        if !valid_playlist_id(id) {
            continue;
        }

        let owner = entry
            .get("owner_uri")
            .and_then(Value::as_str)
            .and_then(|uri| uri.strip_prefix("spotify:user:"))
            .filter(|id| valid_user(id))
            .unwrap_or(user);
        let owner_name = entry
            .get("owner_name")
            .and_then(Value::as_str)
            .filter(|name| !name.is_empty())
            .unwrap_or(owner);
        let image = entry
            .get("image_url")
            .and_then(Value::as_str)
            .unwrap_or("");

        playlists.push(json!({
            "id": id,
            "name": name,
            "owner_id": owner,
            "owner_name": owner_name,
            "public": true,
            "image": super::playlist_mosaic::image_url(image),
        }));
    }

    let total = value
        .get("total_public_playlists_count")
        .and_then(Value::as_u64)
        .unwrap_or(playlists.len() as u64);

    Ok(json!({
        "user": user,
        "total": total,
        "playlists": playlists,
    })
    .to_string())
}

async fn fetch_social(session: Session, user: String) -> Result<String, String> {
    let path = format!("/user-profile-view/v3/profile/{user}?market=from_token");
    let bytes = get_spclient(&session, &path, "application/json").await?;
    let value: Value = serde_json::from_slice(&bytes)
        .map_err(|err| format!("Invalid profile response: {err}"))?;

    if !value.is_object() {
        return Err("Invalid profile response".to_string());
    }

    Ok(normalize_social(&value, &user).to_string())
}

async fn fetch_people(session: Session, user: String, kind: c_int) -> Result<String, String> {
    let list = if kind == 0 { "followers" } else { "following" };
    let path = format!("/user-profile-view/v3/profile/{user}/{list}?market=from_token");
    let bytes = get_spclient(&session, &path, "application/json").await?;
    let value: Value = serde_json::from_slice(&bytes)
        .map_err(|err| format!("Invalid {list} response: {err}"))?;
    let Some(profiles) = value.get("profiles").and_then(Value::as_array) else {
        return Err(format!("Invalid {list} response"));
    };

    Ok(normalize_people(profiles, &user).to_string())
}

fn missing_cover_ids(out: &Value) -> Vec<String> {
    out.get("playlists")
        .and_then(Value::as_array)
        .into_iter()
        .flatten()
        .filter(|entry| {
            entry
                .get("image")
                .and_then(Value::as_str)
                .unwrap_or("")
                .is_empty()
        })
        .filter_map(|entry| entry.get("id").and_then(Value::as_str).map(str::to_string))
        .collect()
}

fn apply_cached_covers(out: &mut Value, covers: &HashMap<String, String>) {
    let Some(items) = out.get_mut("playlists").and_then(Value::as_array_mut) else {
        return;
    };

    for entry in items {
        if !entry
            .get("image")
            .and_then(Value::as_str)
            .unwrap_or("")
            .is_empty()
        {
            continue;
        }

        let Some(id) = entry.get("id").and_then(Value::as_str) else {
            continue;
        };
        let Some(url) = covers.get(id).filter(|url| !url.is_empty()) else {
            continue;
        };

        entry["image"] = Value::String(url.clone());
    }
}

async fn fetch_profile_playlists(session: Session, user: String) -> Result<String, String> {
    let path = format!("/user-profile-view/v3/profile/{user}/playlists?market=from_token");
    let bytes = get_spclient(&session, &path, "application/json").await?;
    let value: Value = serde_json::from_slice(&bytes)
        .map_err(|err| format!("Invalid profile playlists response: {err}"))?;

    if !value.is_object() {
        return Err("Invalid profile playlists response".to_string());
    }

    let text = normalize_profile_playlists(&value, &user)?;
    let mut out: Value = serde_json::from_str(&text)
        .map_err(|err| format!("Invalid profile playlists response: {err}"))?;
    let missing: Vec<(String, String)> = missing_cover_ids(&out)
        .into_iter()
        .map(|id| (id, PROFILE_COVER_REVISION.to_string()))
        .collect();

    if !missing.is_empty() {
        let covers = playlist_mosaic::covers_for(&session, missing).await;
        apply_cached_covers(&mut out, &covers);
    }

    Ok(out.to_string())
}

/// A profile's public playlists through spclient.
///
/// Output: `{"user","total","playlists":[{"id","name","owner_id","owner_name","public","image"}]}`.
/// Returns 0 on success, -2 when not signed in, -1 on other failures.
#[no_mangle]
pub extern "C" fn spotify_bridge_profile_playlists(
    user: *const c_char,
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

        let Some(user) = cstr_to_string(user).filter(|user| valid_user(user)) else {
            write_c_buffer(error_out, error_capacity, "Invalid profile user");
            return -1;
        };

        let (runtime, session) = match connected_session(error_out, error_capacity) {
            Ok(found) => found,
            Err(code) => return code,
        };

        let fetched = run_on_worker(&runtime, async move {
            match tokio::time::timeout(CALL_TIMEOUT, fetch_profile_playlists(session, user)).await {
                Ok(result) => result,
                Err(_) => Err("Spotify profile playlists timed out".to_string()),
            }
        });

        finish_output(fetched, json_out, error_out, error_capacity)
    }));

    result.unwrap_or_else(|payload| {
        write_c_buffer(error_out, error_capacity, &format_panic_payload(payload));
        -1
    })
}

/// Profile follower and following counts.
///
/// Output: `{"user","followers","following"}`, where either count is null when Spotify
/// did not send it. Returns 0 on success, -2 when not signed in, -1 on other failures.
#[no_mangle]
pub extern "C" fn spotify_bridge_profile_social(
    user: *const c_char,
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

        let Some(user) = cstr_to_string(user).filter(|user| valid_user(user)) else {
            write_c_buffer(error_out, error_capacity, "Invalid profile user");
            return -1;
        };

        let (runtime, session) = match connected_session(error_out, error_capacity) {
            Ok(found) => found,
            Err(code) => return code,
        };

        let fetched = run_on_worker(&runtime, async move {
            match tokio::time::timeout(CALL_TIMEOUT, fetch_social(session, user)).await {
                Ok(result) => result,
                Err(_) => Err("Spotify profile timed out".to_string()),
            }
        });

        finish_output(fetched, json_out, error_out, error_capacity)
    }));

    result.unwrap_or_else(|payload| {
        write_c_buffer(error_out, error_capacity, &format_panic_payload(payload));
        -1
    })
}

/// One profile's followers (kind 0) or following (kind 1) list.
///
/// Output: `{"user","people":[{"user","name","image"}, ...]}`. Returns 0 on success,
/// -2 when not signed in, -1 on other failures.
#[no_mangle]
pub extern "C" fn spotify_bridge_profile_people(
    user: *const c_char,
    kind: c_int,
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

        if kind != 0 && kind != 1 {
            write_c_buffer(error_out, error_capacity, "Invalid profile list");
            return -1;
        }

        let Some(user) = cstr_to_string(user).filter(|user| valid_user(user)) else {
            write_c_buffer(error_out, error_capacity, "Invalid profile user");
            return -1;
        };

        let (runtime, session) = match connected_session(error_out, error_capacity) {
            Ok(found) => found,
            Err(code) => return code,
        };

        let fetched = run_on_worker(&runtime, async move {
            match tokio::time::timeout(CALL_TIMEOUT, fetch_people(session, user, kind)).await {
                Ok(result) => result,
                Err(_) => Err("Spotify profile list timed out".to_string()),
            }
        });

        finish_output(fetched, json_out, error_out, error_capacity)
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
    fn accepts_profile_users_only() {
        assert!(valid_user("listener_1"));
        assert!(valid_user("0000000000000000000001"));
        assert!(!valid_user(""));
        assert!(!valid_user(".."));
        assert!(!valid_user("bad/user"));
        assert!(!valid_user(&"a".repeat(64)));
    }

    #[test]
    fn normalizes_people_and_skips_invalid_entries() {
        let profiles = vec![
            json!({"uri": "spotify:user:alice", "name": "Alice", "image_url": "https://i.scdn.co/a"}),
            json!({"uri": "spotify:artist:1jt0slkwCPorL4PeFoQtWZ", "name": "Artist"}),
            json!({"uri": "spotify:playlist:0123456789abcdefghijkl", "name": "Playlist"}),
            json!({"uri": "spotify:artist:bad/name", "name": "Skipped"}),
            json!({"uri": "spotify:user:bad/name", "name": "Skipped"}),
            json!({"uri": "spotify:user:bob"}),
        ];

        let out = normalize_people(&profiles, "listener");

        assert_eq!(out["user"], "listener");
        assert_eq!(out["people"].as_array().unwrap().len(), 4);
        assert_eq!(out["people"][0]["user"], "alice");
        assert_eq!(out["people"][0]["name"], "Alice");
        assert_eq!(out["people"][0]["image"], "https://i.scdn.co/a");
        assert_eq!(out["people"][0]["kind"], 0);
        assert_eq!(out["people"][1]["user"], "1jt0slkwCPorL4PeFoQtWZ");
        assert_eq!(out["people"][1]["kind"], 1);
        assert_eq!(out["people"][2]["user"], "0123456789abcdefghijkl");
        assert_eq!(out["people"][2]["kind"], 2);
        assert_eq!(out["people"][3]["user"], "bob");
        assert_eq!(out["people"][3]["name"], "bob");
        assert_eq!(out["people"][3]["image"], "");
        assert_eq!(out["people"][3]["kind"], 0);
    }

    #[test]
    fn normalizes_counts_with_missing_values() {
        let out = normalize_social(
            &json!({"uri": "spotify:user:me", "name": "Listener", "image_url": "https://i.scdn.co/p",
                    "followers_count": 24, "following_count": 26}),
            "me",
        );
        assert_eq!(out["id"], "me");
        assert_eq!(out["name"], "Listener");
        assert_eq!(out["image"], "https://i.scdn.co/p");
        assert_eq!(out["followers"], 24);
        assert_eq!(out["following"], 26);

        let out = normalize_social(&json!({"followers_count": 3}), "me");
        assert_eq!(out["followers"], 3);
        assert!(out["following"].is_null());
    }

    #[test]
    fn normalizes_profile_public_playlists() {
        let value = json!({
            "total_public_playlists_count": 2,
            "public_playlists": [
                {"uri": "spotify:playlist:0123456789abcdefghijkl", "name": "Public mix",
                 "owner_uri": "spotify:user:someone", "owner_name": "Someone",
                 "image_url": "https://i.scdn.co/image/a"},
                {"uri": "spotify:artist:bad", "name": "Skipped"},
                {"uri": "spotify:playlist:bad", "name": "Skipped"}
            ]
        });
        let text = normalize_profile_playlists(&value, "someone").unwrap();
        let out: Value = serde_json::from_str(&text).unwrap();
        let list = out["playlists"].as_array().unwrap();
        assert_eq!(out["total"], 2);
        assert_eq!(list.len(), 1);
        assert_eq!(list[0]["id"], "0123456789abcdefghijkl");
        assert_eq!(list[0]["owner_id"], "someone");
        assert_eq!(list[0]["public"], true);

        let empty = normalize_profile_playlists(&json!({}), "someone").unwrap();
        let parsed: Value = serde_json::from_str(&empty).unwrap();
        assert_eq!(parsed["total"], 0);
        assert!(parsed["playlists"].as_array().unwrap().is_empty());

        let empty = normalize_profile_playlists(&json!({"public_playlists": null}), "someone").unwrap();
        let parsed: Value = serde_json::from_str(&empty).unwrap();
        assert!(parsed["playlists"].as_array().unwrap().is_empty());
        assert!(normalize_profile_playlists(&json!({"public_playlists": "bad"}), "someone").is_err());
    }

    #[test]
    fn missing_profile_covers_stay_empty_until_the_background_build_finishes() {
        let value = json!({
            "public_playlists": [
                {"uri": "spotify:playlist:0123456789abcdefghijkl", "name": "No art yet"},
                {"uri": "spotify:playlist:1123456789abcdefghijkl", "name": "Custom art",
                 "image_url": "https://i.scdn.co/image/custom"}
            ]
        });
        let text = normalize_profile_playlists(&value, "someone").unwrap();
        let mut out: Value = serde_json::from_str(&text).unwrap();

        assert_eq!(
            missing_cover_ids(&out),
            vec!["0123456789abcdefghijkl".to_string()]
        );
        apply_cached_covers(&mut out, &HashMap::new());

        let list = out["playlists"].as_array().unwrap();
        assert_eq!(list[0]["image"], "");
        assert_eq!(list[1]["image"], "https://i.scdn.co/image/custom");
    }

    #[test]
    fn applies_cached_covers_without_replacing_existing_artwork() {
        let value = json!({
            "public_playlists": [
                {"uri": "spotify:playlist:0123456789abcdefghijkl", "name": "Has art",
                 "image_url": "https://i.scdn.co/image/existing"},
                {"uri": "spotify:playlist:1123456789abcdefghijkl", "name": "Missing art"},
                {"uri": "spotify:playlist:2123456789abcdefghijkl", "name": "Still missing"}
            ]
        });
        let text = normalize_profile_playlists(&value, "someone").unwrap();
        let mut out: Value = serde_json::from_str(&text).unwrap();

        assert_eq!(
            missing_cover_ids(&out),
            vec![
                "1123456789abcdefghijkl".to_string(),
                "2123456789abcdefghijkl".to_string()
            ]
        );

        let mut covers = HashMap::new();
        covers.insert(
            "0123456789abcdefghijkl".to_string(),
            "https://i.scdn.co/image/wrong".to_string(),
        );
        covers.insert(
            "1123456789abcdefghijkl".to_string(),
            "https://mosaic.scdn.co/640/a1b2c3d4".to_string(),
        );
        covers.insert("2123456789abcdefghijkl".to_string(), String::new());

        apply_cached_covers(&mut out, &covers);

        let list = out["playlists"].as_array().unwrap();
        assert_eq!(list[0]["image"], "https://i.scdn.co/image/existing");
        assert_eq!(list[1]["image"], "https://mosaic.scdn.co/640/a1b2c3d4");
        assert_eq!(list[2]["image"], "");
    }
}
