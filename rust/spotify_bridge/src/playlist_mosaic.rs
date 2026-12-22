//! Covers for playlists that have no picture of their own.
//!
//! spclient sends no image for a playlist whose cover Spotify builds from its songs, while the Web
//! API answers with a 2x2 mosaic of its first album covers (or the one cover when there are fewer
//! than four albums). This builds the same image from the playlist's first songs. Results are
//! kept per playlist revision, so a cover is built again only after the playlist changes.

use std::collections::{HashMap, HashSet};
use std::os::raw::{c_char, c_int, c_uint};
use std::panic::{catch_unwind, AssertUnwindSafe};
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicU32, AtomicUsize, Ordering};
use std::sync::{Mutex, OnceLock};
use std::time::Duration;

use futures_util::{stream, StreamExt};
use librespot_core::Session;
use serde_json::{json, Value};

use super::playlists::{playlist_content, window_track_ids};
use super::tracks;
use super::{cstr_to_string, write_c_buffer};

const COVER_IMAGE_PREFIX: &str = "https://i.scdn.co/image/";
const MOSAIC_PREFIX: &str = "https://mosaic.scdn.co/640/";
pub(super) fn image_url(value: &str) -> String {
    if value.starts_with("https://") {
        return value.to_owned();
    }

    let valid = |id: &str| id.len() == 40 && id.bytes().all(|b| b.is_ascii_hexdigit());

    if let Some(id) = value.strip_prefix("spotify:image:").filter(|id| valid(id)) {
        return format!("{COVER_IMAGE_PREFIX}{id}");
    }

    if let Some(parts) = value.strip_prefix("spotify:mosaic:") {
        let ids: Vec<_> = parts.split(':').collect();

        if ids.len() == MOSAIC_COVERS && ids.iter().all(|id| valid(id)) {
            return format!("{MOSAIC_PREFIX}{}", ids.concat());
        }
    }

    String::new()
}

#[test]
fn spotify_picture_uris() {
    let id = "ab".repeat(20);
    let mosaic = format!("spotify:mosaic:{id}:{id}:{id}:{id}");

    assert_eq!(
        image_url(&mosaic),
        format!("{MOSAIC_PREFIX}{}", id.repeat(4))
    );
    assert_eq!(
        image_url(&format!("spotify:image:{id}")),
        format!("{COVER_IMAGE_PREFIX}{id}")
    );
    assert!(image_url("spotify:mosaic:bad").is_empty());
}

const MOSAIC_COVERS: usize = 4;
// The first songs are enough to find four albums in almost every playlist.
const SCANNED_SONGS: u32 = 12;
// Background covers must never crowd out playlist, profile or people requests.
const COVER_BATCH_LIMIT: usize = 6;
const PLAYLIST_CONCURRENCY: usize = 3;
const SONG_CONCURRENCY: usize = 3;
const REQUEST_PAUSE: Duration = Duration::from_millis(100);
const CACHE_LIMIT: usize = 1024;
const COVER_CACHE_FILE: &str = "playlist_covers.json";
const COVER_CACHE_VERSION: u64 = 1;

// playlist ID -> (revision, cover URL)
static COVERS: OnceLock<Mutex<HashMap<String, (String, String)>>> = OnceLock::new();
// (playlist ID, revision) pairs currently being built in the background.
static BUILDING: OnceLock<Mutex<HashSet<(String, String)>>> = OnceLock::new();
// The app data directory the cover cache is saved in, set once at startup.
static COVER_DIR: Mutex<Option<PathBuf>> = Mutex::new(None);
static COVER_SAVE: Mutex<()> = Mutex::new(());
static COVER_GENERATION: AtomicU32 = AtomicU32::new(0);
static PENDING_COVERS: AtomicUsize = AtomicUsize::new(0);

fn covers() -> &'static Mutex<HashMap<String, (String, String)>> {
    COVERS.get_or_init(|| Mutex::new(HashMap::new()))
}

fn building() -> &'static Mutex<HashSet<(String, String)>> {
    BUILDING.get_or_init(|| Mutex::new(HashSet::new()))
}

fn cover_dir() -> Option<PathBuf> {
    COVER_DIR.lock().ok().and_then(|guard| guard.clone())
}

fn cover_cache_path(dir: &Path) -> PathBuf {
    dir.join(COVER_CACHE_FILE)
}

pub(crate) fn set_cache_dir(dir: Option<PathBuf>) {
    let Some(dir) = dir else {
        return;
    };

    match COVER_DIR.lock() {
        Ok(mut guard) => {
            if guard.as_ref() == Some(&dir) {
                return;
            }

            *guard = Some(dir.clone());
        }
        Err(_) => return,
    }

    load_saved_covers(&dir);
}

fn parse_saved_covers(text: &str) -> Vec<(String, (String, String))> {
    let Ok(root) = serde_json::from_str::<Value>(text) else {
        return Vec::new();
    };

    if root.get("version").and_then(Value::as_u64) != Some(COVER_CACHE_VERSION) {
        return Vec::new();
    }

    root.get("covers")
        .and_then(Value::as_object)
        .map(|entries| {
            entries
                .iter()
                .filter_map(|(id, entry)| {
                    let url = entry.get("url").and_then(Value::as_str).unwrap_or("");
                    let revision = entry.get("revision").and_then(Value::as_str).unwrap_or("");

                    (!url.is_empty()).then(|| (id.clone(), (revision.to_string(), url.to_string())))
                })
                .collect()
        })
        .unwrap_or_default()
}

fn load_saved_covers(dir: &Path) {
    let Ok(text) = std::fs::read_to_string(cover_cache_path(dir)) else {
        return;
    };
    let Ok(mut guard) = covers().lock() else {
        return;
    };
    let mut loaded = false;

    for (id, cover) in parse_saved_covers(&text) {
        if guard.contains_key(&id) {
            continue;
        }

        guard.insert(id, cover);
        loaded = true;
    }

    drop(guard);

    if loaded {
        COVER_GENERATION.fetch_add(1, Ordering::AcqRel);
    }
}

fn serialize_covers(covers: &HashMap<String, (String, String)>) -> String {
    let entries: serde_json::Map<String, Value> = covers
        .iter()
        .filter(|(_, (_, url))| !url.is_empty())
        .map(|(id, (revision, url))| (id.clone(), json!({"revision": revision, "url": url})))
        .collect();

    json!({"version": COVER_CACHE_VERSION, "covers": entries}).to_string()
}

/// Writes the covers atomically: a temp file next to it, then a rename over the original.
fn save_covers() {
    let Some(dir) = cover_dir() else {
        return;
    };
    let Ok(_serialized) = COVER_SAVE.lock() else {
        return;
    };
    let snapshot = match covers().lock() {
        Ok(guard) => guard.clone(),
        Err(_) => return,
    };
    let text = serialize_covers(&snapshot);
    let path = cover_cache_path(&dir);
    let temp = dir.join(format!("{COVER_CACHE_FILE}.tmp"));

    if std::fs::write(&temp, text).is_err() {
        let _ = std::fs::remove_file(&temp);
        return;
    }

    if std::fs::rename(&temp, &path).is_err() {
        let _ = std::fs::remove_file(&temp);
    }
}

fn is_building(id: &str, revision: &str) -> bool {
    building()
        .lock()
        .map(|guard| guard.contains(&(id.to_string(), revision.to_string())))
        .unwrap_or(false)
}

fn claim(id: &str, revision: &str) -> bool {
    let claimed = building()
        .lock()
        .map(|mut guard| {
            if guard.len() >= COVER_BATCH_LIMIT {
                return false;
            }

            guard.insert((id.to_string(), revision.to_string()))
        })
        .unwrap_or(false);

    if claimed {
        PENDING_COVERS.fetch_add(1, Ordering::AcqRel);
    }

    claimed
}

fn release(id: &str, revision: &str) {
    let removed = building()
        .lock()
        .map(|mut guard| guard.remove(&(id.to_string(), revision.to_string())))
        .unwrap_or(false);

    if removed {
        let mut pending = PENDING_COVERS.load(Ordering::Acquire);

        while pending > 0 {
            match PENDING_COVERS.compare_exchange(
                pending,
                pending - 1,
                Ordering::AcqRel,
                Ordering::Acquire,
            ) {
                Ok(_) => break,
                Err(next) => pending = next,
            }
        }
    }
}

pub(crate) fn generation() -> u32 {
    COVER_GENERATION.load(Ordering::Acquire)
}

pub(crate) fn pending() -> bool {
    PENDING_COVERS.load(Ordering::Acquire) > 0
}

pub(crate) fn clear_cache() {
    if let Ok(mut guard) = covers().lock() {
        guard.clear();
    }

    if let Ok(mut guard) = building().lock() {
        guard.clear();
    }

    if let Some(dir) = cover_dir() {
        let _ = std::fs::remove_file(cover_cache_path(&dir));
    }

    PENDING_COVERS.store(0, Ordering::Release);
    COVER_GENERATION.fetch_add(1, Ordering::AcqRel);
}

pub(crate) fn cached(id: &str, revision: &str) -> Option<String> {
    let guard = covers().lock().ok()?;
    let (stored_revision, url) = guard.get(id)?;

    if stored_revision == revision {
        Some(url.clone())
    } else {
        None
    }
}

fn latest_cached(id: &str) -> Option<String> {
    let guard = covers().lock().ok()?;
    let (_, url) = guard.get(id)?;

    if url.is_empty() {
        return None;
    }

    Some(url.clone())
}

fn remember(id: &str, revision: &str, url: &str) {
    let Ok(mut guard) = covers().lock() else {
        return;
    };

    if guard.len() >= CACHE_LIMIT {
        guard.clear();
    }

    guard.insert(id.to_string(), (revision.to_string(), url.to_string()));
    drop(guard);

    if !url.is_empty() {
        COVER_GENERATION.fetch_add(1, Ordering::AcqRel);
        save_covers();
    }
}

/// The cover for these album covers, in playlist order: a mosaic of the first four different
/// ones, the first one when there are fewer, or nothing without any.
pub(crate) fn cover_from(album_covers: &[String]) -> String {
    let mut distinct: Vec<&str> = Vec::new();

    for cover in album_covers {
        let Some(image) = cover.strip_prefix(COVER_IMAGE_PREFIX) else {
            continue;
        };

        if image.is_empty() || distinct.contains(&image) {
            continue;
        }

        distinct.push(image);

        if distinct.len() == MOSAIC_COVERS {
            return format!("{MOSAIC_PREFIX}{}", distinct.concat());
        }
    }

    match distinct.first() {
        Some(image) => format!("{COVER_IMAGE_PREFIX}{image}"),
        None => String::new(),
    }
}

async fn build_cover(session: Session, id: String) -> Option<String> {
    let content = playlist_content(&session, &id, 0, SCANNED_SONGS)
        .await
        .ok()?;
    if let Some(attributes) = content.attributes.as_ref() {
        let image = super::playlists::picture_url(attributes);

        if !image.is_empty() {
            return Some(image);
        }
    }

    let (ids, _) = window_track_ids(&content, 0, SCANNED_SONGS);
    let mut album_covers = Vec::new();
    let mut cursor = 0;

    tokio::time::sleep(REQUEST_PAUSE).await;

    // NOTE: Fetch a small ordered batch at a time and stop once four albums are found, so most
    // playlists need only four metadata lookups instead of all twelve.
    while cursor < ids.len() {
        let end = (cursor + SONG_CONCURRENCY).min(ids.len());
        let batch = ids[cursor..end].to_vec();
        let covers: Vec<String> = stream::iter(batch)
            .map(|track_id| tracks::resolve_one(session.clone(), track_id))
            .buffered(SONG_CONCURRENCY)
            .filter_map(|found| async move {
                found.and_then(|(_, track)| track.get("artwork")?.as_str().map(str::to_string))
            })
            .collect()
            .await;

        album_covers.extend(covers);

        if cover_from(&album_covers).starts_with(MOSAIC_PREFIX) {
            break;
        }

        cursor = end;
        tokio::time::sleep(REQUEST_PAUSE).await;
    }

    let cover = cover_from(&album_covers);

    if cover.is_empty() {
        None
    } else {
        Some(cover)
    }
}

async fn build_and_remember(session: Session, id: String, revision: String) {
    if let Some(url) = build_cover(session, id.clone()).await {
        remember(&id, &revision, &url);
    }
}

/// Covers already cached for `(playlist ID, revision)` pairs. Missing covers are built in the
/// background and the core is woken once they are ready, so listing playlists never waits on
/// cover art.
pub(crate) async fn covers_for(
    session: &Session,
    wanted: Vec<(String, String)>,
) -> HashMap<String, String> {
    let mut found = HashMap::new();
    let mut pending: Vec<(String, String)> = Vec::new();
    let mut queued: HashSet<(String, String)> = HashSet::new();

    for (id, revision) in wanted {
        match cached(&id, &revision) {
            Some(url) => {
                found.insert(id, url);
            }
            None if !is_building(&id, &revision)
                && queued.insert((id.clone(), revision.clone())) =>
            {
                pending.push((id, revision));
            }
            None => {}
        }
    }

    if !pending.is_empty() {
        let session = session.clone();

        tokio::spawn(async move {
            stream::iter(pending)
                .map(|(id, revision)| {
                    let session = session.clone();

                    async move {
                        loop {
                            if cached(&id, &revision).is_some() {
                                break;
                            }

                            if claim(&id, &revision) {
                                build_and_remember(session, id.clone(), revision.clone()).await;
                                release(&id, &revision);
                                crate::notify_core();
                                break;
                            }

                            tokio::time::sleep(Duration::from_millis(50)).await;
                        }
                    }
                })
                .buffer_unordered(PLAYLIST_CONCURRENCY)
                .collect::<Vec<_>>()
                .await;
        });
    }

    found
}

#[no_mangle]
pub extern "C" fn spotify_bridge_playlist_covers_generation() -> c_uint {
    generation()
}

#[no_mangle]
pub extern "C" fn spotify_bridge_playlist_covers_pending() -> c_int {
    pending() as c_int
}

#[no_mangle]
pub extern "C" fn spotify_bridge_playlist_cached_cover(
    playlist_id: *const c_char,
    out: *mut c_char,
    capacity: usize,
) -> c_int {
    catch_unwind(AssertUnwindSafe(|| {
        if out.is_null() || capacity == 0 {
            return 0;
        }

        unsafe {
            *out = 0;
        }

        let Some(id) = cstr_to_string(playlist_id) else {
            return 0;
        };
        let Some(url) = latest_cached(&id) else {
            return 0;
        };

        if write_c_buffer(out, capacity, &url) > 0 {
            1
        } else {
            0
        }
    }))
    .unwrap_or(0)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn cover(image: &str) -> String {
        format!("{COVER_IMAGE_PREFIX}{image}")
    }

    #[test]
    fn four_different_albums_make_a_mosaic() {
        let covers = vec![
            cover("a1"),
            cover("a1"),
            cover("b2"),
            cover("c3"),
            cover("d4"),
            cover("e5"),
        ];

        assert_eq!(cover_from(&covers), "https://mosaic.scdn.co/640/a1b2c3d4");
    }

    #[test]
    fn fewer_albums_use_the_first_cover() {
        let covers = vec![cover("a1"), cover("b2"), cover("a1")];

        assert_eq!(cover_from(&covers), "https://i.scdn.co/image/a1");
    }

    #[test]
    fn no_usable_cover_gives_nothing() {
        let covers = vec![String::new(), "https://example.invalid/x".to_string()];

        assert_eq!(cover_from(&covers), "");
    }

    #[test]
    fn a_changed_playlist_is_not_served_its_old_cover() {
        remember(
            "0000000000000000000009",
            "rev1",
            "https://i.scdn.co/image/old",
        );

        assert_eq!(
            cached("0000000000000000000009", "rev1").as_deref(),
            Some("https://i.scdn.co/image/old")
        );
        assert_eq!(cached("0000000000000000000009", "rev2"), None);
    }

    #[test]
    fn background_cover_claims_are_bounded() {
        clear_cache();
        let mut claimed = Vec::new();

        for index in 0..(COVER_BATCH_LIMIT + 4) {
            let id = format!("{index:022}");
            if claim(&id, "rev") {
                claimed.push(id);
            }
        }

        assert_eq!(claimed.len(), COVER_BATCH_LIMIT);
        assert!(pending());
        assert!(!claim(&claimed[0], "rev"));

        remember(
            "0000000000000000000077",
            "profile",
            "https://mosaic.scdn.co/640/a1b2c3d4",
        );
        assert_eq!(
            latest_cached("0000000000000000000077").as_deref(),
            Some("https://mosaic.scdn.co/640/a1b2c3d4")
        );

        assert_eq!(cached("0000000000000000000077", "next"), None);
        assert_eq!(
            latest_cached("0000000000000000000077").as_deref(),
            Some("https://mosaic.scdn.co/640/a1b2c3d4")
        );

        for id in &claimed {
            release(id, "rev");
        }

        assert!(!pending());
        clear_cache();
    }

    #[test]
    fn saved_covers_round_trip_without_empty_entries() {
        let mut stored = HashMap::new();
        stored.insert(
            "0000000000000000000031".to_string(),
            (
                "rev1".to_string(),
                "https://mosaic.scdn.co/640/abc".to_string(),
            ),
        );
        stored.insert(
            "0000000000000000000032".to_string(),
            ("rev2".to_string(), String::new()),
        );

        let parsed = parse_saved_covers(&serialize_covers(&stored));

        assert_eq!(parsed.len(), 1);
        assert_eq!(parsed[0].0, "0000000000000000000031");
        assert_eq!(parsed[0].1 .0, "rev1");
        assert_eq!(parsed[0].1 .1, "https://mosaic.scdn.co/640/abc");
        assert!(parse_saved_covers("{}").is_empty());
        assert!(parse_saved_covers("not json").is_empty());
    }
}
