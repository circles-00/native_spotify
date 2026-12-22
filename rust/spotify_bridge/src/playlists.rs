//! The user's playlists (rootlist) and one playlist's songs through spclient.
//!
//! The app uses these instead of the public Web API while the bridge is signed in, so listing and
//! opening playlists does not spend the Web API rate limit. Output is JSON; tokens never leave
//! this module.

use std::collections::{HashMap, HashSet};
use std::os::raw::{c_char, c_int, c_uint};
use std::panic::{catch_unwind, AssertUnwindSafe};
use std::time::Duration;

use futures_util::{stream, StreamExt};
use librespot_core::Session;
use librespot_protocol::playlist4_external::{ListAttributes, MetaItem, SelectedListContent};
use protobuf::Message;
use serde_json::{json, Value};

use super::playlist_mosaic;
use super::stations::{connected_session, hand_out_json};
use super::{
    bytes_to_hex, cstr_to_string, format_panic_payload, get_spclient, resolve_profile,
    run_on_worker, state, tracks, write_c_buffer,
};

// NOTE: The rootlist window also counts folder markers, so it is larger than the app's 250 playlists.
const ROOTLIST_WINDOW: u32 = 500;
const PLAYLIST_WINDOW_LIMIT: u32 = 100;
const RESOLVE_CONCURRENCY: usize = 12;
const ATTRIBUTE_CONCURRENCY: usize = 6;
const DEFAULT_TIMEOUT: Duration = Duration::from_secs(20);

fn valid_playlist_id(id: &str) -> bool {
    id.len() == 22 && id.bytes().all(|b| b.is_ascii_alphanumeric())
}

fn call_timeout(timeout_ms: c_uint) -> Duration {
    if timeout_ms == 0 {
        return DEFAULT_TIMEOUT;
    }

    Duration::from_millis(u64::from(timeout_ms)).min(DEFAULT_TIMEOUT)
}

/// The cover of a playlist: a sized picture when Spotify lists one, otherwise its image ID.
pub(super) fn picture_url(attributes: &ListAttributes) -> String {
    for wanted in [Some("default"), Some("large"), None] {
        for size in &attributes.picture_size {
            if wanted.is_some_and(|name| name != size.target_name()) {
                continue;
            }

            let url = playlist_mosaic::image_url(size.url());

            if !url.is_empty() {
                return url;
            }
        }
    }

    if attributes.picture().len() == 80 {
        let ids: Vec<_> = attributes
            .picture()
            .chunks_exact(20)
            .map(bytes_to_hex)
            .collect();
        return playlist_mosaic::image_url(&format!("spotify:mosaic:{}", ids.join(":")));
    }

    if attributes.picture().is_empty() {
        return String::new();
    }

    format!(
        "https://i.scdn.co/image/{}",
        bytes_to_hex(attributes.picture())
    )
}

fn revision_hex(content: &SelectedListContent) -> String {
    bytes_to_hex(content.revision())
}

fn playlist_id_from(uri: &str) -> Option<&str> {
    let id = uri.strip_prefix("spotify:playlist:")?;

    if valid_playlist_id(id) {
        Some(id)
    } else {
        None
    }
}

/// Pairs each playlist in a rootlist with its metadata.
///
/// Spotify sends `meta_items` either one per item (folder markers included) or one per playlist;
/// any other shape leaves the metadata out and the caller fetches it per playlist.
fn rootlist_entries(content: &SelectedListContent) -> Vec<(usize, String, Option<MetaItem>)> {
    let Some(list) = content.contents.as_ref() else {
        return Vec::new();
    };

    let playlist_count = list
        .items
        .iter()
        .filter(|item| playlist_id_from(item.uri()).is_some())
        .count();
    let per_item = list.meta_items.len() == list.items.len();
    let per_playlist = !per_item && list.meta_items.len() == playlist_count;

    let mut seen = HashSet::new();
    let mut entries = Vec::new();
    let mut playlist_index = 0;

    for (index, item) in list.items.iter().enumerate() {
        let Some(id) = playlist_id_from(item.uri()) else {
            continue;
        };

        let meta = if per_item {
            list.meta_items.get(index).cloned()
        } else if per_playlist {
            list.meta_items.get(playlist_index).cloned()
        } else {
            None
        };

        playlist_index += 1;

        if seen.insert(id.to_string()) {
            entries.push((index, id.to_string(), meta));
        }
    }

    entries
}

fn rootlist_public(content: &SelectedListContent, index: usize) -> bool {
    content
        .contents
        .as_ref()
        .and_then(|list| list.items.get(index))
        .and_then(|item| item.attributes.as_ref())
        .map(|attributes| attributes.public())
        .unwrap_or(false)
}

fn playlist_json(
    id: &str,
    attributes: &ListAttributes,
    owner_id: &str,
    tracks: i32,
    public: bool,
) -> Value {
    json!({
        "id": id,
        "name": attributes.name(),
        "description": attributes.description(),
        "image": picture_url(attributes),
        "owner_id": owner_id,
        "public": public,
        "collaborative": attributes.collaborative(),
        "tracks": tracks.max(0),
    })
}

/// A playlist's header and a window of its item URIs, from `/playlist/v2/playlist/<id>`.
pub(super) async fn playlist_content(
    session: &Session,
    id: &str,
    from: u32,
    length: u32,
) -> Result<SelectedListContent, String> {
    let path = format!("/playlist/v2/playlist/{id}?from={from}&length={length}");
    let bytes = get_spclient(session, &path, "application/x-protobuf").await?;

    SelectedListContent::parse_from_bytes(&bytes)
        .map_err(|err| format!("Invalid playlist response: {err}"))
}

async fn owner_names(session: &Session, owners: Vec<String>) -> HashMap<String, String> {
    let Ok(meta) = state().and_then(|mutex| {
        mutex
            .lock()
            .map(|guard| guard.meta.clone())
            .map_err(|_| "Spotify bridge lock poisoned".to_string())
    }) else {
        return HashMap::new();
    };

    stream::iter(owners)
        .map(|owner| {
            let meta = meta.clone();

            async move {
                let profile =
                    resolve_profile(session, &meta, &format!("spotify:user:{owner}")).await;
                (owner, profile.name)
            }
        })
        .buffer_unordered(ATTRIBUTE_CONCURRENCY)
        .collect()
        .await
}

async fn fetch_rootlist(session: Session) -> Result<String, String> {
    let user = session.username();
    let path = format!(
        "/playlist/v2/user/{user}/rootlist?decorate=revision,attributes,length,owner&from=0&length={ROOTLIST_WINDOW}"
    );
    let bytes = get_spclient(&session, &path, "application/x-protobuf").await?;
    let content = SelectedListContent::parse_from_bytes(&bytes)
        .map_err(|err| format!("Invalid rootlist: {err}"))?;

    let entries = rootlist_entries(&content);

    // NOTE: Playlists the rootlist sent without a name get their header from the playlist itself.
    let missing: Vec<String> = entries
        .iter()
        .filter(|(_, _, meta)| {
            meta.as_ref()
                .is_none_or(|found| found.attributes.name().is_empty())
        })
        .map(|(_, id, _)| id.clone())
        .collect();

    let headers: HashMap<String, MetaItem> = stream::iter(missing)
        .map(|id| {
            let session = session.clone();

            async move {
                let content = playlist_content(&session, &id, 0, 1).await.ok()?;
                let mut meta = MetaItem::new();
                meta.attributes = content.attributes.clone();
                meta.set_owner_username(content.owner_username().to_string());
                meta.set_length(content.length());
                meta.set_revision(content.revision().to_vec());
                Some((id, meta))
            }
        })
        .buffer_unordered(ATTRIBUTE_CONCURRENCY)
        .filter_map(|found| async move { found })
        .collect()
        .await;

    let mut owners = HashSet::new();
    let mut resolved = Vec::new();

    for (index, id, meta) in entries {
        let Some(meta) = meta
            .filter(|found| !found.attributes.name().is_empty())
            .or_else(|| headers.get(&id).cloned())
        else {
            continue;
        };

        let owner = meta.owner_username().to_string();

        if !owner.is_empty() && owner != user && owner != "spotify" {
            owners.insert(owner.clone());
        }

        resolved.push((index, id, meta));
    }

    let names = owner_names(&session, owners.into_iter().collect()).await;

    // NOTE: Playlists without a picture of their own get the mosaic the Web API would show.
    let coverless: Vec<(String, String)> = resolved
        .iter()
        .filter(|(_, _, meta)| picture_url(&meta.attributes).is_empty())
        .map(|(_, id, meta)| (id.clone(), bytes_to_hex(meta.revision())))
        .collect();
    let built_covers = playlist_mosaic::covers_for(&session, coverless).await;
    let mut playlists = Vec::with_capacity(resolved.len());

    for (index, id, meta) in resolved {
        let owner = meta.owner_username();
        let mut entry = playlist_json(
            &id,
            &meta.attributes,
            owner,
            meta.length(),
            rootlist_public(&content, index),
        );
        let owner_name = names
            .get(owner)
            .cloned()
            .unwrap_or_else(|| owner.to_string());
        entry["owner_name"] = Value::String(owner_name);

        if let Some(cover) = built_covers.get(&id) {
            entry["image"] = Value::String(cover.clone());
        }

        playlists.push(entry);
    }

    Ok(json!({
        "revision": revision_hex(&content),
        "user": user,
        "playlists": playlists,
    })
    .to_string())
}

/// Track IDs in a window of playlist items, with how many items the window covered.
///
/// Episodes and local files have no track ID here and are skipped.
pub(super) fn window_track_ids(
    content: &SelectedListContent,
    from: u32,
    length: u32,
) -> (Vec<String>, usize) {
    let Some(list) = content.contents.as_ref() else {
        return (Vec::new(), 0);
    };

    // NOTE: A server that ignores from/length sends the whole list from position 0; cut the window.
    let whole = list.pos() == 0 && from > 0 && list.items.len() > length as usize;
    let start = if whole { from as usize } else { 0 };
    let window: Vec<_> = list
        .items
        .iter()
        .skip(start)
        .take(length as usize)
        .collect();
    let ids = window
        .iter()
        .filter_map(|item| item.uri().strip_prefix("spotify:track:"))
        .filter(|id| id.len() == 22)
        .map(str::to_string)
        .collect();

    (ids, window.len())
}

async fn fetch_playlist(
    session: Session,
    id: String,
    from: u32,
    length: u32,
    resolve: bool,
) -> Result<String, String> {
    let content = playlist_content(&session, &id, from, length).await?;
    let (ids, scanned) = window_track_ids(&content, from, length);
    let track_ids = ids.len();
    let mut tracks_json = Vec::new();

    if resolve {
        let order = ids.clone();
        let mut found: HashMap<String, Value> = stream::iter(ids)
            .map(|track_id| tracks::resolve_one(session.clone(), track_id))
            .buffer_unordered(RESOLVE_CONCURRENCY)
            .filter_map(|result| async move { result })
            .collect()
            .await;

        for track_id in order {
            if let Some(entry) = found.remove(&track_id) {
                tracks_json.push(entry);
            }
        }
    }

    let attributes = content.attributes.clone().unwrap_or_default();
    let mut image = picture_url(&attributes);

    if image.is_empty() && from == 0 {
        let albums: Vec<_> = tracks_json
            .iter()
            .filter_map(|track| track.get("artwork")?.as_str().map(str::to_owned))
            .collect();
        image = playlist_mosaic::cover_from(&albums);
    }

    Ok(json!({
        "revision": revision_hex(&content),
        "name": attributes.name(),
        "image": image,
        "owner_id": content.owner_username(),
        "total": content.length().max(0),
        "scanned": scanned,
        "track_ids": track_ids,
        "tracks": tracks_json,
    })
    .to_string())
}

fn begin_output(json_out: *mut *mut c_char, error_out: *mut c_char, error_capacity: usize) -> bool {
    if json_out.is_null() {
        write_c_buffer(error_out, error_capacity, "Invalid output pointer");
        return false;
    }

    unsafe {
        *json_out = std::ptr::null_mut();
    }

    true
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

/// Lists the signed-in account's playlists in their library order, folders flattened.
///
/// Output: `{"revision","user","playlists":[{"id","name","description","image","owner_id",
/// "owner_name","public","collaborative","tracks"}, ...]}`.
/// Returns 0 on success, -2 when not signed in, -1 on other failures.
#[no_mangle]
pub extern "C" fn spotify_bridge_rootlist(
    timeout_ms: c_uint,
    json_out: *mut *mut c_char,
    error_out: *mut c_char,
    error_capacity: usize,
) -> c_int {
    let result = catch_unwind(AssertUnwindSafe(|| {
        if !begin_output(json_out, error_out, error_capacity) {
            return -1;
        }

        let (runtime, session) = match connected_session(error_out, error_capacity) {
            Ok(found) => found,
            Err(code) => return code,
        };

        let limit = call_timeout(timeout_ms);
        let fetched = run_on_worker(&runtime, async move {
            match tokio::time::timeout(limit, fetch_rootlist(session)).await {
                Ok(result) => result,
                Err(_) => Err("Spotify playlists timed out".to_string()),
            }
        });

        finish_output(fetched, json_out, error_out, error_capacity)
    }));

    result.unwrap_or_else(|payload| {
        write_c_buffer(error_out, error_capacity, &format_panic_payload(payload));
        -1
    })
}

/// Reads a window of one playlist: its revision, header and, when `resolve` is set, its songs.
///
/// Output: `{"revision","name","image","owner_id","total","scanned","track_ids","tracks":[...]}`
/// where `track_ids` counts the songs in the window and each track has the shape
/// `spotify_bridge_tracks` returns. Returns 0 on success, -2 when not signed
/// in, -1 on other failures.
#[no_mangle]
pub extern "C" fn spotify_bridge_playlist(
    playlist_id: *const c_char,
    from: c_uint,
    length: c_uint,
    resolve: c_int,
    timeout_ms: c_uint,
    json_out: *mut *mut c_char,
    error_out: *mut c_char,
    error_capacity: usize,
) -> c_int {
    let result = catch_unwind(AssertUnwindSafe(|| {
        if !begin_output(json_out, error_out, error_capacity) {
            return -1;
        }

        let Some(id) = cstr_to_string(playlist_id).filter(|id| valid_playlist_id(id)) else {
            write_c_buffer(error_out, error_capacity, "Invalid playlist ID");
            return -1;
        };

        let (runtime, session) = match connected_session(error_out, error_capacity) {
            Ok(found) => found,
            Err(code) => return code,
        };

        let window = length.clamp(1, PLAYLIST_WINDOW_LIMIT);
        let limit = call_timeout(timeout_ms);
        let fetched = run_on_worker(&runtime, async move {
            let call = fetch_playlist(session, id, from, window, resolve != 0);

            match tokio::time::timeout(limit, call).await {
                Ok(result) => result,
                Err(_) => Err("Spotify playlist timed out".to_string()),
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
    use librespot_protocol::playlist4_external::{Item, ItemAttributes, ListItems, PictureSize};
    use protobuf::MessageField;

    const FIRST: &str = "0000000000000000000001";
    const SECOND: &str = "0000000000000000000002";

    fn item(uri: &str, public: bool) -> Item {
        let mut found = Item::new();
        found.set_uri(uri.to_string());

        let mut attributes = ItemAttributes::new();
        attributes.set_public(public);
        found.attributes = MessageField::some(attributes);
        found
    }

    fn meta(name: &str, owner: &str) -> MetaItem {
        let mut found = MetaItem::new();
        let mut attributes = ListAttributes::new();
        attributes.set_name(name.to_string());
        found.attributes = MessageField::some(attributes);
        found.set_owner_username(owner.to_string());
        found
    }

    fn rootlist(items: Vec<Item>, metas: Vec<MetaItem>) -> SelectedListContent {
        let mut list = ListItems::new();
        list.items = items;
        list.meta_items = metas;

        let mut content = SelectedListContent::new();
        content.contents = MessageField::some(list);
        content
    }

    #[test]
    fn pairs_metadata_one_per_item_across_folders() {
        let content = rootlist(
            vec![
                item("spotify:start-group:abc:Folder", false),
                item(&format!("spotify:playlist:{FIRST}"), true),
                item("spotify:end-group:abc", false),
                item(&format!("spotify:playlist:{SECOND}"), false),
            ],
            vec![
                MetaItem::new(),
                meta("First", "me"),
                MetaItem::new(),
                meta("Second", "friend"),
            ],
        );

        let entries = rootlist_entries(&content);

        assert_eq!(entries.len(), 2);
        assert_eq!(entries[0].1, FIRST);
        assert_eq!(entries[0].2.as_ref().unwrap().attributes.name(), "First");
        assert_eq!(entries[1].2.as_ref().unwrap().owner_username(), "friend");
        assert!(rootlist_public(&content, entries[0].0));
        assert!(!rootlist_public(&content, entries[1].0));
    }

    #[test]
    fn pairs_metadata_one_per_playlist() {
        let content = rootlist(
            vec![
                item("spotify:start-group:abc:Folder", false),
                item(&format!("spotify:playlist:{FIRST}"), false),
                item("spotify:end-group:abc", false),
                item(&format!("spotify:playlist:{SECOND}"), false),
            ],
            vec![meta("First", "me"), meta("Second", "me")],
        );

        let entries = rootlist_entries(&content);

        assert_eq!(entries[1].2.as_ref().unwrap().attributes.name(), "Second");
    }

    #[test]
    fn leaves_metadata_out_when_counts_do_not_match() {
        let content = rootlist(
            vec![
                item(&format!("spotify:playlist:{FIRST}"), false),
                item(&format!("spotify:playlist:{SECOND}"), false),
            ],
            vec![meta("Only", "me")],
        );

        let entries = rootlist_entries(&content);

        assert_eq!(entries.len(), 2);
        assert!(entries.iter().all(|(_, _, meta)| meta.is_none()));
    }

    #[test]
    fn prefers_the_default_sized_picture() {
        let mut attributes = ListAttributes::new();
        attributes.set_picture(vec![0xab, 0x01]);

        assert_eq!(picture_url(&attributes), "https://i.scdn.co/image/ab01");

        let mut small = PictureSize::new();
        small.set_target_name("small".to_string());
        small.set_url("https://example.invalid/small".to_string());

        let mut default = PictureSize::new();
        default.set_target_name("default".to_string());
        default.set_url("https://example.invalid/default".to_string());

        attributes.picture_size = vec![small, default];

        assert_eq!(picture_url(&attributes), "https://example.invalid/default");
    }

    #[test]
    fn cuts_the_window_when_the_server_sends_everything() {
        let mut list = ListItems::new();
        list.items = vec![
            item(&format!("spotify:track:{FIRST}"), false),
            item("spotify:episode:0000000000000000000003", false),
            item(&format!("spotify:track:{SECOND}"), false),
        ];

        let mut content = SelectedListContent::new();
        content.contents = MessageField::some(list);

        let (ids, scanned) = window_track_ids(&content, 1, 2);

        assert_eq!(ids, vec![SECOND.to_string()]);
        assert_eq!(scanned, 2);

        let (ids, scanned) = window_track_ids(&content, 0, 2);

        assert_eq!(ids, vec![FIRST.to_string()]);
        assert_eq!(scanned, 2);
    }
}
