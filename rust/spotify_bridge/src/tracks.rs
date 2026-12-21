//! Parallel track metadata resolution through the Spotify bridge session.
//!
//! Fetches track metadata protobufs from spclient (`/metadata/4/track/<hex_gid>`) over pooled
//! keep-alive connections and caches recent lookups in memory. This avoids relying on the
//! public Web API batch tracks endpoint (`/v1/tracks?ids=...`), which Spotify restricted for
//! Development Mode apps.

use std::collections::HashMap;
use std::ffi::CString;
use std::os::raw::{c_char, c_int};
use std::panic::{catch_unwind, AssertUnwindSafe};
use std::sync::atomic::Ordering;
use std::sync::{Arc, Mutex, OnceLock};
use std::time::Duration;

use futures_util::{stream, StreamExt};
use librespot_core::{Session, SpotifyId};
use librespot_protocol::metadata::image::Size as ImageSize;
use librespot_protocol::metadata::Track;
use protobuf::Message;
use serde_json::{json, Value};
use tokio::runtime::Runtime;

use super::{
    bytes_to_hex, cstr_to_string, format_panic_payload, get_spclient, gid_to_base62,
    run_on_worker, state, write_c_buffer, CONNECTED,
};

const NOT_CONNECTED: c_int = -2;
const BATCH_LIMIT: usize = 50;
const RESOLVE_CONCURRENCY: usize = 12;
const CACHE_LIMIT: usize = 512;
const CALL_TIMEOUT: Duration = Duration::from_secs(20);

static TRACK_META_CACHE: OnceLock<Mutex<HashMap<String, Value>>> = OnceLock::new();

fn cache() -> &'static Mutex<HashMap<String, Value>> {
    TRACK_META_CACHE.get_or_init(|| Mutex::new(HashMap::new()))
}

pub(crate) fn clear_cache() {
    if let Ok(mut guard) = cache().lock() {
        guard.clear();
    }
}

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

fn pick_cover_url(track: &Track) -> String {
    let Some(album) = track.album.as_ref() else {
        return String::new();
    };

    let Some(cover) = album.cover_group.as_ref() else {
        return String::new();
    };

    // NOTE: Prefer 300px DEFAULT or 640px LARGE over 64px SMALL thumbnails.
    let chosen = cover
        .image
        .iter()
        .find(|img| img.size() == ImageSize::DEFAULT && !img.file_id().is_empty())
        .or_else(|| {
            cover
                .image
                .iter()
                .find(|img| img.size() == ImageSize::LARGE && !img.file_id().is_empty())
        })
        .or_else(|| cover.image.iter().find(|img| !img.file_id().is_empty()));

    match chosen {
        Some(img) => format!("https://i.scdn.co/image/{}", bytes_to_hex(img.file_id())),
        None => String::new(),
    }
}

fn format_release_date(track: &Track) -> String {
    let Some(album) = track.album.as_ref() else {
        return String::new();
    };

    let Some(date) = album.date.as_ref() else {
        return String::new();
    };

    let year = date.year();

    if year <= 0 {
        return String::new();
    }

    let month = date.month();
    let day = date.day();

    if month > 0 && day > 0 {
        format!("{year:04}-{month:02}-{day:02}")
    } else if month > 0 {
        format!("{year:04}-{month:02}")
    } else {
        format!("{year:04}")
    }
}

fn track_to_json(id: &str, track: &Track) -> Value {
    let title = track.name().to_string();
    let mut artist = String::new();
    let mut artist_id = String::new();
    let mut guests = Vec::new();

    for (index, entry) in track.artist.iter().enumerate() {
        let name = entry.name().trim();

        if name.is_empty() {
            continue;
        }

        if index == 0 {
            artist = name.to_string();
            artist_id = gid_to_base62(entry.gid());
        } else {
            guests.push(name.to_string());
        }
    }

    let album = track
        .album
        .as_ref()
        .map(|a| a.name().to_string())
        .unwrap_or_default();
    let album_id = track
        .album
        .as_ref()
        .map(|a| gid_to_base62(a.gid()))
        .unwrap_or_default();

    // NOTE: The ISRC lets a liked heart match another release of the same recording.
    let isrc = track
        .external_id
        .iter()
        .find(|external| external.type_().eq_ignore_ascii_case("isrc"))
        .map(|external| external.id().to_string())
        .unwrap_or_default();

    json!({
        "id": id,
        "isrc": isrc,
        "title": title,
        "artist": artist,
        "artist_id": artist_id,
        "guests": guests.join(", "),
        "album": album,
        "album_id": album_id,
        "artwork": pick_cover_url(track),
        "release_date": format_release_date(track),
        "duration_ms": track.duration().max(0) as u32,
        "explicit": track.explicit(),
        "track_number": track.number().max(0) as u32,
        "disc_number": track.disc_number().max(0) as u32,
        "popularity": track.popularity().clamp(0, 100) as u32,
    })
}

pub(super) async fn resolve_one(session: Session, id: String) -> Option<(String, Value)> {
    if let Ok(guard) = cache().lock() {
        if let Some(cached) = guard.get(&id) {
            return Some((id, cached.clone()));
        }
    }

    let tid = SpotifyId::from_base62(&id).ok()?;
    let ep = format!("/metadata/4/track/{}", bytes_to_hex(&tid.to_raw()));
    let bytes = get_spclient(&session, &ep, "application/x-protobuf")
        .await
        .ok()?;
    let track = Track::parse_from_bytes(&bytes).ok()?;

    if track.name().is_empty() {
        return None;
    }

    let item = track_to_json(&id, &track);

    if let Ok(mut guard) = cache().lock() {
        if guard.len() >= CACHE_LIMIT {
            guard.clear();
        }

        guard.insert(id.clone(), item.clone());
    }

    Some((id, item))
}

/// Resolves full track metadata for up to 50 newline-separated base62 track IDs concurrently.
///
/// Output: `{"tracks":[{"id","title","artist","artist_id","guests","album","album_id",
/// "artwork","release_date","duration_ms","explicit","track_number","disc_number","popularity"}, ...]}`
/// in input order (skipping tracks that could not be resolved).
/// Returns 0 on success, -2 when not signed in, -1 on other failures.
#[no_mangle]
pub extern "C" fn spotify_bridge_tracks(
    ids: *const c_char,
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

        let Some(raw) = cstr_to_string(ids) else {
            write_c_buffer(error_out, error_capacity, "Invalid track ID list");
            return -1;
        };

        let wanted: Vec<String> = raw
            .lines()
            .map(str::trim)
            .filter(|id| valid_track_id(id))
            .take(BATCH_LIMIT)
            .map(str::to_string)
            .collect();

        if wanted.is_empty() {
            write_c_buffer(error_out, error_capacity, "No valid track IDs requested");
            return -1;
        }

        let (runtime, session) = match connected_session(error_out, error_capacity) {
            Ok(found) => found,
            Err(code) => return code,
        };

        let fetched = run_on_worker(&runtime, async move {
            let order = wanted.clone();
            let fut = stream::iter(wanted)
                .map(|id| resolve_one(session.clone(), id))
                .buffer_unordered(RESOLVE_CONCURRENCY)
                .collect::<Vec<_>>();

            let Ok(results) = tokio::time::timeout(CALL_TIMEOUT, fut).await else {
                return Err("Track metadata request timed out".to_string());
            };

            let mut by_id: HashMap<String, Value> = results.into_iter().flatten().collect();
            let mut ordered = Vec::with_capacity(order.len());

            for id in order {
                if let Some(entry) = by_id.remove(&id) {
                    ordered.push(entry);
                }
            }

            Ok(json!({ "tracks": ordered }).to_string())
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
