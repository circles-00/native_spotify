//! Covers for playlists that have no picture of their own.
//!
//! spclient sends no image for a playlist whose cover Spotify builds from its songs, while the Web
//! API answers with a 2x2 mosaic of its first album covers (or the one cover when there are fewer
//! than four albums). This builds the same image from the playlist's first songs. Results are
//! kept per playlist revision, so a cover is built again only after the playlist changes.

use std::collections::HashMap;
use std::sync::{Mutex, OnceLock};
use std::time::Duration;

use futures_util::{stream, StreamExt};
use librespot_core::Session;

use super::playlists::{playlist_content, window_track_ids};
use super::tracks;

const COVER_IMAGE_PREFIX: &str = "https://i.scdn.co/image/";
const MOSAIC_PREFIX: &str = "https://mosaic.scdn.co/640/";
const MOSAIC_COVERS: usize = 4;
// The first songs are enough to find four albums in almost every playlist.
const SCANNED_SONGS: u32 = 12;
const PLAYLIST_CONCURRENCY: usize = 6;
const SONG_CONCURRENCY: usize = 4;
// A cover is a nicety: the playlist list never waits longer than this for covers.
const BUDGET: Duration = Duration::from_secs(5);
const CACHE_LIMIT: usize = 1024;

// playlist ID -> (revision, cover URL)
static COVERS: OnceLock<Mutex<HashMap<String, (String, String)>>> = OnceLock::new();

fn covers() -> &'static Mutex<HashMap<String, (String, String)>> {
    COVERS.get_or_init(|| Mutex::new(HashMap::new()))
}

pub(crate) fn clear_cache() {
    if let Ok(mut guard) = covers().lock() {
        guard.clear();
    }
}

fn cached(id: &str, revision: &str) -> Option<String> {
    let guard = covers().lock().ok()?;
    let (stored_revision, url) = guard.get(id)?;

    if stored_revision == revision {
        Some(url.clone())
    } else {
        None
    }
}

fn remember(id: &str, revision: &str, url: &str) {
    if let Ok(mut guard) = covers().lock() {
        if guard.len() >= CACHE_LIMIT {
            guard.clear();
        }

        guard.insert(id.to_string(), (revision.to_string(), url.to_string()));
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
    let (ids, _) = window_track_ids(&content, 0, SCANNED_SONGS);

    // NOTE: buffered keeps playlist order, which decides which albums the mosaic shows.
    let album_covers: Vec<String> = stream::iter(ids)
        .map(|track_id| tracks::resolve_one(session.clone(), track_id))
        .buffered(SONG_CONCURRENCY)
        .filter_map(|found| async move {
            found.and_then(|(_, track)| track.get("artwork")?.as_str().map(str::to_string))
        })
        .collect()
        .await;

    let cover = cover_from(&album_covers);

    if cover.is_empty() {
        None
    } else {
        Some(cover)
    }
}

/// Covers for `(playlist ID, revision)` pairs, built within the time budget.
///
/// Playlists whose cover could not be built in time are left out; the caller keeps whatever
/// cover it already had for them.
pub(crate) async fn covers_for(
    session: &Session,
    wanted: Vec<(String, String)>,
) -> HashMap<String, String> {
    let mut found = HashMap::new();
    let mut missing: Vec<(String, String)> = Vec::new();

    for (id, revision) in wanted {
        match cached(&id, &revision) {
            Some(url) => {
                found.insert(id, url);
            }
            None => missing.push((id, revision)),
        }
    }

    // NOTE: Each cover is remembered as soon as it is built, so covers finished before the budget
    // ran out are still used.
    let build = stream::iter(missing.clone())
        .map(|(id, revision)| {
            let session = session.clone();

            async move {
                if let Some(url) = build_cover(session, id.clone()).await {
                    remember(&id, &revision, &url);
                }
            }
        })
        .buffer_unordered(PLAYLIST_CONCURRENCY)
        .collect::<Vec<_>>();

    let _ = tokio::time::timeout(BUDGET, build).await;

    for (id, revision) in missing {
        if let Some(url) = cached(&id, &revision) {
            found.insert(id, url);
        }
    }

    found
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
}
