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
use librespot_core::{Session, SpotifyId};
use librespot_protocol::playlist4_external::{
    op, Add, Delta, Item, ListAttributes, ListAttributesPartialState, ListChanges, MetaItem, Op,
    Rem, SelectedListContent, UpdateListAttributes,
};
use protobuf::{Message, MessageField};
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
        let found: HashMap<String, Value> = stream::iter(ids)
            .map(|track_id| tracks::resolve_one(session.clone(), track_id))
            .buffer_unordered(RESOLVE_CONCURRENCY)
            .filter_map(|result| async move { result })
            .collect()
            .await;

        for track_id in order {
            if let Some(entry) = found.get(&track_id) {
                tracks_json.push(entry.clone());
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

// Playlist writes over spclient: POST a ListChanges to /playlist/v2/playlist/<id>/changes,
// or to /playlist/v2/user/<user>/rootlist/changes when the playlist joins the library.

#[derive(Clone, Copy)]
enum PlaylistWrite {
    Add,
    Remove,
    Replace,
}

fn playlist_item(uri: String) -> Item {
    let mut item = Item::new();
    item.uri = Some(uri);
    item
}

fn track_items(track_ids: &[String]) -> Vec<Item> {
    track_ids
        .iter()
        .map(|id| playlist_item(format!("spotify:track:{id}")))
        .collect()
}

fn add_op(track_ids: &[String], at: i32) -> Op {
    let mut add = Add::new();
    add.items = track_items(track_ids);
    add.from_index = Some(at);
    let mut op = Op::new();
    op.set_kind(op::Kind::ADD);
    op.add = MessageField::some(add);
    op
}

// One range removal per song, highest index first so the lower indices stay valid.
fn remove_ops(content: &SelectedListContent, track_ids: &[String]) -> Vec<Op> {
    let Some(list) = content.contents.as_ref() else {
        return Vec::new();
    };

    let mut used = vec![false; list.items.len()];
    let mut indices = Vec::new();

    for id in track_ids {
        let uri = format!("spotify:track:{id}");

        for (index, item) in list.items.iter().enumerate() {
            if !used[index] && item.uri() == uri {
                used[index] = true;
                indices.push(index);
                break;
            }
        }
    }

    indices.sort_unstable_by(|a, b| b.cmp(a));
    indices
        .into_iter()
        .map(|index| {
            let mut rem = Rem::new();
            rem.from_index = Some(index as i32);
            rem.length = Some(1);
            let mut op = Op::new();
            op.set_kind(op::Kind::REM);
            op.rem = MessageField::some(rem);
            op
        })
        .collect()
}

fn remove_range_op(length: i32) -> Op {
    let mut rem = Rem::new();
    rem.from_index = Some(0);
    rem.length = Some(length);
    let mut op = Op::new();
    op.set_kind(op::Kind::REM);
    op.rem = MessageField::some(rem);
    op
}

async fn post_changes(
    session: &Session,
    endpoint: &str,
    base_revision: Option<Vec<u8>>,
    ops: Vec<Op>,
) -> Result<(), String> {
    let mut changes = ListChanges::new();
    changes.base_revision = base_revision;
    let mut delta = Delta::new();
    delta.ops = ops;
    changes.deltas.push(delta);

    // Read revisions and submit edits through the same spclient host and
    // authenticated client, including on Android.
    let payload = changes
        .write_to_bytes()
        .map_err(|err| format!("Invalid playlist update: {err}"))?;
    let (access, client) = super::desktop_auth_tokens(session).await?;
    let response = super::desktop_http_client()?
        .post(format!("https://spclient.wg.spotify.com{endpoint}"))
        .bearer_auth(access)
        .header("client-token", client)
        .header("Content-Type", "application/x-protobuf")
        .header("Accept", "application/x-protobuf")
        .body(payload)
        .send()
        .await
        .map_err(|err| format!("Spotify playlist request failed: {}", err.without_url()))?;

    if !response.status().is_success() {
        return Err(super::http_status_error(&response));
    }

    Ok(())
}

async fn write_playlist(
    session: Session,
    id: String,
    operation: PlaylistWrite,
    track_ids: Vec<String>,
) -> Result<(), String> {
    let endpoint = format!("/playlist/v2/playlist/{id}/changes");
    let mut last = String::new();

    // Another device can change the list between the read and the write; the
    // server rejects the stale revision, so read it again and retry once.
    for _ in 0..2 {
        let content = playlist_content(&session, &id, 0, PLAYLIST_WINDOW_LIMIT).await?;
        let ops = match operation {
            PlaylistWrite::Add => vec![add_op(&track_ids, content.length())],
            PlaylistWrite::Remove => remove_ops(&content, &track_ids),
            PlaylistWrite::Replace => {
                let mut ops = Vec::new();

                if content.length() > 0 {
                    ops.push(remove_range_op(content.length()));
                }

                if !track_ids.is_empty() {
                    ops.push(add_op(&track_ids, 0));
                }

                ops
            }
        };

        if ops.is_empty() {
            return Ok(());
        }

        match post_changes(&session, &endpoint, content.revision, ops).await {
            Ok(()) => return Ok(()),
            Err(err) => last = err,
        }
    }

    Err(last)
}

async fn set_playlist_header(
    session: &Session,
    id: &str,
    name: &str,
    description: &str,
) -> Result<(), String> {
    let revision = playlist_content(session, id, 0, 1)
        .await
        .ok()
        .and_then(|content| content.revision);
    let mut attributes = ListAttributes::new();
    attributes.name = Some(name.to_string());
    attributes.description = Some(description.to_string());
    let mut partial = ListAttributesPartialState::new();
    partial.values = MessageField::some(attributes);
    let mut update = UpdateListAttributes::new();
    update.new_attributes = MessageField::some(partial);
    let mut op = Op::new();
    op.set_kind(op::Kind::UPDATE_LIST_ATTRIBUTES);
    op.update_list_attributes = MessageField::some(update);

    post_changes(
        session,
        &format!("/playlist/v2/playlist/{id}/changes"),
        revision,
        vec![op],
    )
    .await
}

async fn rootlist_item_change(session: &Session, id: &str, add_item: bool) -> Result<(), String> {
    let user = session.username();
    let endpoint = format!("/playlist/v2/user/{user}/rootlist/changes");
    let uri = format!("spotify:playlist:{id}");
    let mut op = Op::new();

    if add_item {
        let mut add = Add::new();
        let mut item = playlist_item(uri);
        let mut attributes = librespot_protocol::playlist4_external::ItemAttributes::new();
        attributes.set_public(false);
        item.attributes = MessageField::some(attributes);
        add.items.push(item);
        add.add_last = Some(true);
        op.set_kind(op::Kind::ADD);
        op.add = MessageField::some(add);
    } else {
        let mut rem = Rem::new();
        rem.items.push(playlist_item(uri));
        rem.items_as_key = Some(true);
        op.set_kind(op::Kind::REM);
        op.rem = MessageField::some(rem);
    }

    let mut last = String::new();

    for _ in 0..2 {
        let rootlist = rootlist_content(session).await?;

        match post_changes(session, &endpoint, rootlist.revision, vec![op.clone()]).await {
            Ok(()) => return Ok(()),
            Err(err) => last = err,
        }
    }

    Err(last)
}

async fn create_playlist(
    session: Session,
    name: String,
    description: String,
) -> Result<String, String> {
    let mut raw = [0u8; 16];
    rand::Rng::fill(&mut rand::rng(), &mut raw);
    let id = SpotifyId::from_raw(&raw)
        .ok()
        .and_then(|found| found.to_base62().ok())
        .filter(|id| valid_playlist_id(id))
        .ok_or_else(|| "Could not make a playlist ID".to_string())?;

    // Spotify may create the list on its first change or only once the rootlist
    // names it, so try the header both before and after the rootlist entry.
    let header = set_playlist_header(&session, &id, &name, &description).await;

    rootlist_item_change(&session, &id, true).await?;

    if header.is_ok() {
        return Ok(id);
    }

    match set_playlist_header(&session, &id, &name, &description).await {
        Ok(()) => Ok(id),
        Err(err) => {
            let _ = rootlist_item_change(&session, &id, false).await;
            Err(err)
        }
    }
}

async fn rootlist_content(session: &Session) -> Result<SelectedListContent, String> {
    let user = session.username();
    let path = format!("/playlist/v2/user/{user}/rootlist?from=0&length=1");
    let bytes = get_spclient(session, &path, "application/x-protobuf").await?;

    SelectedListContent::parse_from_bytes(&bytes).map_err(|err| format!("Invalid rootlist: {err}"))
}

fn write_track_list(
    playlist_id: *const c_char,
    track_ids: *const c_char,
    operation: PlaylistWrite,
    error_out: *mut c_char,
    error_capacity: usize,
) -> c_int {
    let result = catch_unwind(AssertUnwindSafe(|| {
        let Some(id) = cstr_to_string(playlist_id).filter(|id| valid_playlist_id(id)) else {
            write_c_buffer(error_out, error_capacity, "Invalid playlist ID");
            return -1;
        };
        let Some(ids) = cstr_to_string(track_ids) else {
            write_c_buffer(error_out, error_capacity, "Invalid track list");
            return -1;
        };
        let ids: Vec<String> = ids
            .lines()
            .map(str::trim)
            .filter(|id| valid_playlist_id(id))
            .map(str::to_string)
            .collect();

        // An empty replacement clears the playlist; empty adds or removals are mistakes.
        if ids.is_empty() && !matches!(operation, PlaylistWrite::Replace) {
            write_c_buffer(error_out, error_capacity, "No tracks to write");
            return -1;
        }

        let (runtime, session) = match connected_session(error_out, error_capacity) {
            Ok(found) => found,
            Err(code) => return code,
        };

        let written = run_on_worker(&runtime, async move {
            match tokio::time::timeout(DEFAULT_TIMEOUT, write_playlist(session, id, operation, ids))
                .await
            {
                Ok(result) => result,
                Err(_) => Err("Spotify playlist timed out".to_string()),
            }
        });

        match written {
            Ok(()) => 0,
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

/// Adds tracks to a playlist. `track_ids` is newline separated base62 IDs.
#[no_mangle]
pub extern "C" fn spotify_bridge_playlist_add(
    playlist_id: *const c_char,
    track_ids: *const c_char,
    error_out: *mut c_char,
    error_capacity: usize,
) -> c_int {
    write_track_list(
        playlist_id,
        track_ids,
        PlaylistWrite::Add,
        error_out,
        error_capacity,
    )
}

/// Removes tracks from a playlist. `track_ids` is newline separated base62 IDs.
#[no_mangle]
pub extern "C" fn spotify_bridge_playlist_remove(
    playlist_id: *const c_char,
    track_ids: *const c_char,
    error_out: *mut c_char,
    error_capacity: usize,
) -> c_int {
    write_track_list(
        playlist_id,
        track_ids,
        PlaylistWrite::Remove,
        error_out,
        error_capacity,
    )
}

/// Replaces a playlist's tracks. `track_ids` is newline separated base62 IDs.
#[no_mangle]
pub extern "C" fn spotify_bridge_playlist_replace(
    playlist_id: *const c_char,
    track_ids: *const c_char,
    error_out: *mut c_char,
    error_capacity: usize,
) -> c_int {
    write_track_list(
        playlist_id,
        track_ids,
        PlaylistWrite::Replace,
        error_out,
        error_capacity,
    )
}

/// Creates a private playlist and puts it in the account's rootlist.
///
/// `id_out` receives the new base62 playlist ID. Returns 0 on success,
/// -2 when not signed in, -1 on other failures.
#[no_mangle]
pub extern "C" fn spotify_bridge_playlist_create(
    name: *const c_char,
    description: *const c_char,
    id_out: *mut c_char,
    id_capacity: usize,
    error_out: *mut c_char,
    error_capacity: usize,
) -> c_int {
    if !id_out.is_null() && id_capacity > 0 {
        unsafe {
            *id_out = 0;
        }
    }

    let result = catch_unwind(AssertUnwindSafe(|| {
        let Some(name) = cstr_to_string(name).filter(|name| !name.is_empty()) else {
            write_c_buffer(error_out, error_capacity, "Invalid playlist name");
            return -1;
        };
        let description = cstr_to_string(description).unwrap_or_default();
        let (runtime, session) = match connected_session(error_out, error_capacity) {
            Ok(found) => found,
            Err(code) => return code,
        };

        let created = run_on_worker(&runtime, async move {
            match tokio::time::timeout(DEFAULT_TIMEOUT, create_playlist(session, name, description))
                .await
            {
                Ok(result) => result,
                Err(_) => Err("Spotify playlist creation timed out".to_string()),
            }
        });

        match created {
            Ok(id) => {
                write_c_buffer(id_out, id_capacity, &id);
                0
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

    #[test]
    fn add_and_remove_ops_carry_the_tracks() {
        let ids = vec![FIRST.to_string(), SECOND.to_string()];
        let add = add_op(&ids, 4);

        assert_eq!(add.kind(), op::Kind::ADD);
        let added = add.add.as_ref().unwrap();
        assert_eq!(added.items.len(), 2);
        assert_eq!(added.items[0].uri(), format!("spotify:track:{FIRST}"));
        assert_eq!(added.from_index(), 4);
        assert_eq!(added.add_last, None);

        let mut list = ListItems::new();
        list.items = vec![
            item(&format!("spotify:track:{FIRST}"), false),
            item("spotify:episode:0000000000000000000003", false),
            item(&format!("spotify:track:{SECOND}"), false),
        ];
        let mut content = SelectedListContent::new();
        content.contents = MessageField::some(list);
        let rem = remove_ops(&content, &ids);

        // Highest index first, so removing the later song does not shift the earlier one.
        assert_eq!(rem.len(), 2);
        assert_eq!(rem[0].kind(), op::Kind::REM);
        assert_eq!(rem[0].rem.as_ref().unwrap().from_index(), 2);
        assert_eq!(rem[1].rem.as_ref().unwrap().from_index(), 0);
        assert_eq!(rem[0].rem.as_ref().unwrap().length(), 1);
    }

    #[test]
    fn a_range_removal_clears_the_list() {
        let op = remove_range_op(7);
        let rem = op.rem.as_ref().unwrap();

        assert_eq!(op.kind(), op::Kind::REM);
        assert_eq!(rem.from_index(), 0);
        assert_eq!(rem.length(), 7);
    }
}
