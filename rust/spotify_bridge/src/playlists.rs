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
use librespot_protocol::playlist4_external::{
    Add, ChangeInfo, CreateListReply, Delta, Item, ItemAttributes, ListAttributes,
    ListAttributesPartialState, ListChanges, MetaItem, Op, OpList, Rem, SelectedListContent,
    UpdateListAttributes, op,
};
use protobuf::{Message, MessageField};
use serde_json::{json, Value};

use super::playlist_mosaic;
use super::stations::{connected_session, hand_out_json};
use super::{
    bytes_to_hex, cstr_to_string, format_panic_payload, get_spclient, post_spclient_protobuf,
    resolve_profile, run_on_worker, state, tracks, write_c_buffer,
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

/// The window's items in list order, cut locally when the server ignored from/length and
/// sent the whole list from position 0.
fn window_items<'a>(
    content: &'a SelectedListContent,
    from: u32,
    length: u32,
) -> Vec<&'a Item> {
    let Some(list) = content.contents.as_ref() else {
        return Vec::new();
    };

    let whole = list.pos() == 0 && from > 0 && list.items.len() > length as usize;
    let start = if whole { from as usize } else { 0 };

    list.items.iter().skip(start).take(length as usize).collect()
}

/// Track IDs in a window of playlist items, with how many items the window covered.
///
/// Episodes and local files have no track ID here and are skipped.
pub(super) fn window_track_ids(
    content: &SelectedListContent,
    from: u32,
    length: u32,
) -> (Vec<String>, usize) {
    let window = window_items(content, from, length);
    let ids = window
        .iter()
        .filter_map(|item| item.uri().strip_prefix("spotify:track:"))
        .filter(|id| id.len() == 22)
        .map(str::to_string)
        .collect();

    (ids, window.len())
}

/// Every item in the window with the time it was added (milliseconds), in list order, so
/// callers can keep positions and dates even for songs they could not describe.
fn window_item_rows(content: &SelectedListContent, from: u32, length: u32) -> Vec<Value> {
    window_items(content, from, length)
        .iter()
        .map(|item| {
            json!({
                "uri": item.uri(),
                "timestamp_ms": item
                    .attributes
                    .as_ref()
                    .map(|attributes| attributes.timestamp())
                    .unwrap_or(0),
            })
        })
        .collect()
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
        "items": window_item_rows(&content, from, length),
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

fn now_ms() -> i64 {
    std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .map(|elapsed| elapsed.as_millis() as i64)
        .unwrap_or(0)
}

fn uri_item(uri: &str) -> Item {
    let mut item = Item::new();
    item.set_uri(uri.to_string());
    item
}

fn add_first_op(uri: &str) -> Op {
    let mut add = Add::new();
    add.set_from_index(0);
    add.set_add_first(true);
    add.items.push(uri_item(uri));

    let mut op = Op::new();
    op.set_kind(op::Kind::ADD);
    op.add = MessageField::some(add);
    op
}

fn remove_at_op(uri: &str, position: u32) -> Op {
    let mut rem = Rem::new();
    rem.set_from_index(position as i32);
    rem.set_length(1);
    rem.items.push(uri_item(uri));

    let mut op = Op::new();
    op.set_kind(op::Kind::REM);
    op.rem = MessageField::some(rem);
    op
}

fn create_ops(name: &str, description: &str) -> Vec<Op> {
    let mut attributes = ListAttributes::new();
    attributes.set_name(name.to_string());

    if !description.is_empty() {
        attributes.set_description(description.to_string());
    }

    let mut partial = ListAttributesPartialState::new();
    partial.values = MessageField::some(attributes);

    let mut update = UpdateListAttributes::new();
    update.new_attributes = MessageField::some(partial);

    let mut op = Op::new();
    op.set_kind(op::Kind::UPDATE_LIST_ATTRIBUTES);
    op.update_list_attributes = MessageField::some(update);
    vec![op]
}

fn list_changes(revision: &[u8], user: &str, op: Op, timestamp_ms: i64) -> ListChanges {
    let mut info = ChangeInfo::new();
    info.set_user(user.to_string());
    info.set_timestamp(timestamp_ms);

    let mut delta = Delta::new();
    delta.ops.push(op);
    delta.info = MessageField::some(info);

    let mut changes = ListChanges::new();
    changes.set_base_revision(revision.to_vec());
    changes.deltas.push(delta);
    changes
}

async fn post_list_changes(
    session: &Session,
    path: &str,
    changes: &ListChanges,
) -> Result<SelectedListContent, String> {
    let body = changes.write_to_bytes().map_err(|err| err.to_string())?;
    let bytes = post_spclient_protobuf(session, &format!("{path}/changes"), &body).await?;

    SelectedListContent::parse_from_bytes(&bytes)
        .map_err(|err| format!("Invalid playlist response: {err}"))
}

async fn apply_change(session: &Session, path: &str, revision: &[u8], op: Op) -> Result<(), String> {
    let changes = list_changes(revision, &session.username(), op, now_ms());
    post_list_changes(session, path, &changes).await?;
    Ok(())
}

async fn playlist_revision(session: &Session, id: &str) -> Result<Vec<u8>, String> {
    let content = playlist_content(session, id, 0, 1).await?;

    Ok(content.revision().to_vec())
}

async fn create_playlist(session: &Session, name: &str, description: &str) -> Result<String, String> {
    let mut list = OpList::new();
    list.ops = create_ops(name, description);

    let body = list.write_to_bytes().map_err(|err| err.to_string())?;
    let bytes = post_spclient_protobuf(session, "/playlist/v2/playlist", &body).await?;
    let reply =
        CreateListReply::parse_from_bytes(&bytes).map_err(|err| format!("Invalid create reply: {err}"))?;
    let uri = reply.uri().to_string();

    if playlist_id_from(&uri).is_none() {
        return Err("Playlist create answered no playlist URI".to_string());
    }

    Ok(uri)
}

async fn add_first_to_playlist(session: &Session, id: &str, uri: &str) -> Result<(), String> {
    let revision = playlist_revision(session, id).await?;
    let path = format!("/playlist/v2/playlist/{id}");

    apply_change(session, &path, &revision, add_first_op(uri)).await
}

async fn remove_from_playlist(
    session: &Session,
    id: &str,
    uri: &str,
    position: u32,
) -> Result<(), String> {
    let revision = playlist_revision(session, id).await?;
    let path = format!("/playlist/v2/playlist/{id}");

    apply_change(session, &path, &revision, remove_at_op(uri, position)).await
}

async fn add_first_to_rootlist(session: &Session, uri: &str) -> Result<(), String> {
    let user = session.username();
    let path = format!("/playlist/v2/user/{user}/rootlist?decorate=revision&from=0&length=1");
    let bytes = get_spclient(session, &path, "application/x-protobuf").await?;
    let content = SelectedListContent::parse_from_bytes(&bytes)
        .map_err(|err| format!("Invalid rootlist: {err}"))?;

    // NOTE: A newly listed playlist starts hidden from the profile.
    let mut item = uri_item(uri);
    let mut attributes = ItemAttributes::new();
    attributes.set_public(false);
    item.attributes = MessageField::some(attributes);

    let mut add = Add::new();
    add.set_from_index(0);
    add.set_add_first(true);
    add.items.push(item);

    let mut change = Op::new();
    change.set_kind(op::Kind::ADD);
    change.add = MessageField::some(add);

    let rootlist_path = format!("/playlist/v2/user/{user}/rootlist");

    apply_change(session, &rootlist_path, content.revision(), change).await
}

fn valid_track_uri(uri: &str) -> bool {
    uri.strip_prefix("spotify:track:")
        .is_some_and(valid_playlist_id)
}

fn ok_json() -> String {
    json!({ "ok": true }).to_string()
}

/// Creates an empty playlist owned by the signed-in user through spclient. The playlist is not
/// in the user's library yet: list it with `spotify_bridge_rootlist_add_first`.
///
/// Output: `{"uri","id"}`. Returns 0 on success, -2 when not signed in, -1 on other failures.
#[no_mangle]
pub extern "C" fn spotify_bridge_playlist_create(
    name: *const c_char,
    description: *const c_char,
    timeout_ms: c_uint,
    json_out: *mut *mut c_char,
    error_out: *mut c_char,
    error_capacity: usize,
) -> c_int {
    let result = catch_unwind(AssertUnwindSafe(|| {
        if !begin_output(json_out, error_out, error_capacity) {
            return -1;
        }

        let Some(name) = cstr_to_string(name).filter(|name| !name.is_empty()) else {
            write_c_buffer(error_out, error_capacity, "Invalid playlist name");
            return -1;
        };
        let description = cstr_to_string(description).unwrap_or_default();

        let (runtime, session) = match connected_session(error_out, error_capacity) {
            Ok(found) => found,
            Err(code) => return code,
        };

        let limit = call_timeout(timeout_ms);
        let fetched = run_on_worker(&runtime, async move {
            let call = async {
                let uri = create_playlist(&session, &name, &description).await?;
                let id = playlist_id_from(&uri).unwrap_or_default().to_string();

                Ok::<String, String>(json!({ "uri": uri, "id": id }).to_string())
            };

            match tokio::time::timeout(limit, call).await {
                Ok(result) => result,
                Err(_) => Err("Spotify playlist create timed out".to_string()),
            }
        });

        finish_output(fetched, json_out, error_out, error_capacity)
    }));

    result.unwrap_or_else(|payload| {
        write_c_buffer(error_out, error_capacity, &format_panic_payload(payload));
        -1
    })
}

/// Adds a track at the start of a playlist through spclient, based on the playlist's current
/// revision. Sent once: a retry could add the track twice.
///
/// Returns 0 on success, -2 when not signed in, -1 on other failures.
#[no_mangle]
pub extern "C" fn spotify_bridge_playlist_add_first(
    playlist_id: *const c_char,
    track_uri: *const c_char,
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
        let Some(uri) = cstr_to_string(track_uri).filter(|uri| valid_track_uri(uri)) else {
            write_c_buffer(error_out, error_capacity, "Invalid track URI");
            return -1;
        };

        let (runtime, session) = match connected_session(error_out, error_capacity) {
            Ok(found) => found,
            Err(code) => return code,
        };

        let limit = call_timeout(timeout_ms);
        let fetched = run_on_worker(&runtime, async move {
            let call = add_first_to_playlist(&session, &id, &uri);

            match tokio::time::timeout(limit, call).await {
                Ok(result) => result.map(|()| ok_json()),
                Err(_) => Err("Spotify playlist add timed out".to_string()),
            }
        });

        finish_output(fetched, json_out, error_out, error_capacity)
    }));

    result.unwrap_or_else(|payload| {
        write_c_buffer(error_out, error_capacity, &format_panic_payload(payload));
        -1
    })
}

/// Removes the one item at a position from a playlist through spclient, based on the playlist's
/// current revision, so other copies of the same track stay.
///
/// Returns 0 on success, -2 when not signed in, -1 on other failures.
#[no_mangle]
pub extern "C" fn spotify_bridge_playlist_remove_at(
    playlist_id: *const c_char,
    track_uri: *const c_char,
    position: c_uint,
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
        let Some(uri) = cstr_to_string(track_uri).filter(|uri| valid_track_uri(uri)) else {
            write_c_buffer(error_out, error_capacity, "Invalid track URI");
            return -1;
        };

        let (runtime, session) = match connected_session(error_out, error_capacity) {
            Ok(found) => found,
            Err(code) => return code,
        };

        let limit = call_timeout(timeout_ms);
        let fetched = run_on_worker(&runtime, async move {
            let call = remove_from_playlist(&session, &id, &uri, position);

            match tokio::time::timeout(limit, call).await {
                Ok(result) => result.map(|()| ok_json()),
                Err(_) => Err("Spotify playlist remove timed out".to_string()),
            }
        });

        finish_output(fetched, json_out, error_out, error_capacity)
    }));

    result.unwrap_or_else(|payload| {
        write_c_buffer(error_out, error_capacity, &format_panic_payload(payload));
        -1
    })
}

/// Puts a playlist at the start of the signed-in user's rootlist through spclient, based on
/// the rootlist's current revision, hidden from the profile.
///
/// Returns 0 on success, -2 when not signed in, -1 on other failures.
#[no_mangle]
pub extern "C" fn spotify_bridge_rootlist_add_first(
    playlist_uri: *const c_char,
    timeout_ms: c_uint,
    json_out: *mut *mut c_char,
    error_out: *mut c_char,
    error_capacity: usize,
) -> c_int {
    let result = catch_unwind(AssertUnwindSafe(|| {
        if !begin_output(json_out, error_out, error_capacity) {
            return -1;
        }

        let Some(uri) = cstr_to_string(playlist_uri)
            .filter(|uri| playlist_id_from(uri).is_some())
        else {
            write_c_buffer(error_out, error_capacity, "Invalid playlist URI");
            return -1;
        };

        let (runtime, session) = match connected_session(error_out, error_capacity) {
            Ok(found) => found,
            Err(code) => return code,
        };

        let limit = call_timeout(timeout_ms);
        let fetched = run_on_worker(&runtime, async move {
            let call = add_first_to_rootlist(&session, &uri);

            match tokio::time::timeout(limit, call).await {
                Ok(result) => result.map(|()| ok_json()),
                Err(_) => Err("Spotify rootlist add timed out".to_string()),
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

    #[test]
    fn window_rows_carry_added_timestamps_in_order() {
        let mut first = item(&format!("spotify:track:{FIRST}"), false);
        let mut attributes = ItemAttributes::new();
        attributes.set_timestamp(1_700_000_000_000);
        first.attributes = MessageField::some(attributes);

        let mut list = ListItems::new();
        list.items = vec![first, item("spotify:local:a:b:c:10", false)];

        let mut content = SelectedListContent::new();
        content.contents = MessageField::some(list);

        let rows = window_item_rows(&content, 0, 2);

        assert_eq!(rows.len(), 2);
        assert_eq!(rows[0]["uri"], format!("spotify:track:{FIRST}"));
        assert_eq!(rows[0]["timestamp_ms"], 1_700_000_000_000_i64);
        assert_eq!(rows[1]["timestamp_ms"], 0);
    }

    #[test]
    fn builds_add_first_and_remove_at_changes() {
        let uri = format!("spotify:track:{FIRST}");
        let added = list_changes(b"rev", "me", add_first_op(&uri), 42);
        let op = &added.deltas[0].ops[0];

        assert_eq!(added.base_revision(), b"rev");
        assert_eq!(added.deltas[0].info.as_ref().unwrap().user(), "me");
        assert_eq!(added.deltas[0].info.as_ref().unwrap().timestamp(), 42);
        assert_eq!(op.kind(), op::Kind::ADD);
        assert!(op.add.as_ref().unwrap().add_first());
        assert_eq!(op.add.as_ref().unwrap().from_index(), 0);
        assert_eq!(op.add.as_ref().unwrap().items[0].uri(), uri);

        let removed = list_changes(b"rev", "me", remove_at_op(&uri, 3), 42);
        let op = &removed.deltas[0].ops[0];

        assert_eq!(op.kind(), op::Kind::REM);
        let rem = op.rem.as_ref().unwrap();
        assert_eq!(rem.from_index(), 3);
        assert_eq!(rem.length(), 1);
        assert!(!rem.items_as_key());
        assert_eq!(rem.items[0].uri(), uri);
    }

    #[test]
    fn builds_create_ops_with_name_and_description() {
        let ops = create_ops("Shazam History", "Songs identified with Shazam");

        assert_eq!(ops.len(), 1);
        assert_eq!(ops[0].kind(), op::Kind::UPDATE_LIST_ATTRIBUTES);
        let values = ops[0]
            .update_list_attributes
            .as_ref()
            .unwrap()
            .new_attributes
            .as_ref()
            .unwrap()
            .values
            .as_ref()
            .unwrap();

        assert_eq!(values.name(), "Shazam History");
        assert_eq!(values.description(), "Songs identified with Shazam");
        assert!(valid_track_uri(&format!("spotify:track:{FIRST}")));
        assert!(!valid_track_uri(&format!("spotify:episode:{FIRST}")));
    }
}
