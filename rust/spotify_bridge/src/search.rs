//! Search through Spotify's own services, normalized to the Web API's search shape.
//!
//! The official client searches with the Pathfinder `searchDesktop` query: its `searchV2`
//! answer carries Spotify's best match and its ranked catalogue (Spotify playlists, lyric
//! matches included). SearchView is the next spclient answer, and the public Web API is the
//! last resort outside this module.

use std::collections::HashMap;
use std::os::raw::{c_char, c_int};
use std::panic::{catch_unwind, AssertUnwindSafe};
use std::time::{Duration, SystemTime, UNIX_EPOCH};

use futures_util::{stream, StreamExt};
use librespot_core::Session;
use serde_json::{json, Value};

use super::message_wire::Fields;
use super::playlist_mosaic::image_url;
use super::stations::{connected_session, hand_out_json, pathfinder};
use super::{cstr_to_string, format_panic_payload, get_spclient, run_on_worker, write_c_buffer};

const ENDPOINT: &str = "/searchview/v3/search";
// The web player's persisted searchDesktop query.
const SEARCH_QUERY: &str = "eff59fa0a3d026b88b56fddbcf4bdfa16a186b8175a5c1a358c072e053c2e5b0";
const PAGE: usize = 10;
// SearchView's window cap; deeper pages stay with the Web API.
const LIMIT_CAP: usize = 50;
const CALL_TIMEOUT: Duration = Duration::from_secs(15);

const FILTER_SONGS: u64 = 1;
const FILTER_ARTISTS: u64 = 2;
const FILTER_ALBUMS: u64 = 3;
const FILTER_PLAYLISTS: u64 = 4;

fn id_of(uri: &str, prefix: &str) -> Option<String> {
    uri.strip_prefix(prefix)
        .filter(|id| id.len() == 22 && id.bytes().all(|b| b.is_ascii_alphanumeric()))
        .map(str::to_string)
}

fn images(uri: &str) -> Value {
    json!([{"url": image_url(uri)}])
}

fn related_list(fields: &Fields, tag: u32, prefix: &str) -> Vec<Value> {
    fields
        .data(tag)
        .filter_map(|bytes| {
            let entry = Fields::decode(bytes).ok()?;
            let uri = entry.string(1);
            Some(json!({"id": id_of(uri, prefix).unwrap_or_default(), "name": entry.string(2)}))
        })
        .collect()
}

fn track(entity: &Fields, id: &str, name: &str) -> Option<Value> {
    let track = entity.child(5).ok()?;
    let album = track.child(3).ok()?;
    let album_uri = album.string(1);
    let duration = track.child(18).ok();
    let seconds = duration.as_ref().map(|found| found.num(1)).unwrap_or(0);
    let nanos = duration.as_ref().map(|found| found.num(2)).unwrap_or(0);

    Some(json!({
        "type": "track",
        "id": id,
        "name": name,
        "artists": related_list(&track, 4, "spotify:artist:"),
        "duration_ms": seconds.saturating_mul(1000).saturating_add(nanos / 1_000_000),
        "explicit": track.num(1) != 0,
        "lyrics_match": track.num(7) != 0,
        "album": {
            "id": id_of(&album_uri, "spotify:album:").unwrap_or_default(),
            "name": album.string(2),
            "images": images(entity.string(3)),
        },
    }))
}

fn album(entity: &Fields, id: &str, name: &str) -> Value {
    let found = entity.child(6).ok();
    let year = found.as_ref().map(|album| album.num(3)).unwrap_or(0);
    let kind = match found.as_ref().map(|album| album.num(2)).unwrap_or(0) {
        1 => "album",
        2 => "single",
        3 => "compilation",
        4 => "ep",
        _ => "",
    };
    let artists = found
        .as_ref()
        .map(|album| related_list(album, 7, "spotify:artist:"))
        .unwrap_or_default();

    json!({
        "type": "album",
        "id": id,
        "name": name,
        "artists": artists,
        "album_type": kind,
        "release_date": if year > 0 { year.to_string() } else { String::new() },
        "images": images(entity.string(3)),
    })
}

fn artist(entity: &Fields, id: &str, name: &str) -> Value {
    json!({
        "type": "artist",
        "id": id,
        "name": name,
        "images": images(entity.string(3)),
    })
}

fn playlist(entity: &Fields, id: &str, name: &str) -> Value {
    let found = entity.child(7).ok();
    let owner = found.as_ref().map(|list| list.string(5)).unwrap_or("");
    let tracks = found.as_ref().map(|list| list.num(3)).unwrap_or(0);

    json!({
        "type": "playlist",
        "id": id,
        "name": name,
        "owner": {"id": "", "display_name": owner},
        "public": true,
        "tracks": {"total": tracks},
        "images": images(entity.string(3)),
    })
}

fn entity(bytes: &[u8]) -> Option<Value> {
    let fields = Fields::decode(bytes).ok()?;
    let uri = fields.string(1);
    let name = fields.string(2);

    if let Some(id) = id_of(uri, "spotify:track:") {
        return track(&fields, &id, name);
    }

    if let Some(id) = id_of(uri, "spotify:album:") {
        return Some(album(&fields, &id, name));
    }

    if let Some(id) = id_of(uri, "spotify:artist:") {
        return Some(artist(&fields, &id, name));
    }

    id_of(uri, "spotify:playlist:").map(|id| playlist(&fields, &id, name))
}

fn request_id() -> String {
    let now = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|elapsed| elapsed.as_nanos())
        .unwrap_or(0);
    let mix = now ^ ((std::process::id() as u128) << 64) ^ (rand::random::<u64>() as u128);

    format!(
        "{:08x}-{:04x}-4{:03x}-8{:03x}-{:012x}",
        mix >> 96,
        (mix >> 80) as u16,
        (mix >> 64) as u16 & 0x0fff,
        (mix >> 48) as u16 & 0x0fff,
        mix & 0xffff_ffff_ffff
    )
}

fn path(query: &str, entity: &str, limit: usize) -> String {
    let encoded: String = url::form_urlencoded::byte_serialize(query.as_bytes()).collect();
    let timestamp = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|elapsed| elapsed.as_millis())
        .unwrap_or(0);

    format!(
        "{ENDPOINT}?query={encoded}&entity_types={entity}&limit={limit}&timestamp={timestamp}&request_id={}",
        request_id()
    )
}

// One entity type's ranked hits for the window ending at offset + PAGE.
async fn hits(session: &Session, query: &str, kind: &str, offset: usize) -> Result<(Vec<Value>, bool), String> {
    let limit = (offset + PAGE).min(LIMIT_CAP);

    if offset >= LIMIT_CAP {
        return Err("Search window too deep for spclient".to_string());
    }

    let bytes = get_spclient(session, &path(query, kind, limit), "application/x-protobuf").await?;
    let response = Fields::decode(&bytes).map_err(|_| "Invalid Spotify search response".to_string())?;
    let all: Vec<Value> = response.data(1).filter_map(entity).collect();
    let more = all.len() >= limit;
    let window = all.into_iter().skip(offset).take(PAGE).collect();

    Ok((window, more))
}

fn section(items: Vec<Value>, offset: usize, paged: bool, more: bool) -> Value {
    if !paged {
        return json!({"items": items});
    }

    json!({
        "items": items,
        "offset": offset,
        "limit": PAGE,
        "total": offset + items.len() + usize::from(more),
        "next": if more { json!("more") } else { Value::Null },
    })
}

fn best_image(sources: &Value) -> Value {
    let best = sources.as_array().and_then(|items| {
        items
            .iter()
            .filter_map(|source| {
                let url = source.get("url").and_then(Value::as_str)?;
                let width = source.get("width").and_then(Value::as_u64).unwrap_or(0);
                Some((url, width))
            })
            .min_by_key(|(_, width)| (*width as i64 - 300).abs())
    });

    match best {
        Some((url, _)) => json!([{"url": url}]),
        None => json!([]),
    }
}

fn pathfinder_artists(artists: &Value, prefix: &str) -> Vec<Value> {
    artists
        .get("items")
        .and_then(Value::as_array)
        .map(|items| {
            items
                .iter()
                .filter_map(|artist| {
                    let uri = artist.get("uri").and_then(Value::as_str)?;
                    Some(json!({
                        "id": id_of(uri, prefix).unwrap_or_default(),
                        "name": artist.pointer("/profile/name").and_then(Value::as_str).unwrap_or(""),
                    }))
                })
                .collect()
        })
        .unwrap_or_default()
}

// One searchV2 entity, in the Web API shape the shared parser reads.
fn pathfinder_entity(data: &Value) -> Option<Value> {
    let uri = data.get("uri").and_then(Value::as_str).unwrap_or("");
    let name = data.get("name").and_then(Value::as_str).unwrap_or("");

    match data.get("__typename").and_then(Value::as_str)? {
        "Track" => {
            let album = data.get("albumOfTrack")?;
            let album_uri = album.get("uri").and_then(Value::as_str).unwrap_or("");

            Some(json!({
                "type": "track",
                "id": id_of(uri, "spotify:track:")?,
                "name": name,
                "artists": pathfinder_artists(data.get("artists")?, "spotify:artist:"),
                "duration_ms": data.pointer("/duration/totalMilliseconds").and_then(Value::as_u64).unwrap_or(0),
                "album": {
                    "id": id_of(album_uri, "spotify:album:").unwrap_or_default(),
                    "name": album.get("name").and_then(Value::as_str).unwrap_or(""),
                    "images": best_image(album.pointer("/coverArt/sources").unwrap_or(&Value::Null)),
                },
            }))
        }
        "Album" => {
            let year = data.pointer("/date/year").and_then(Value::as_u64).unwrap_or(0);

            Some(json!({
                "type": "album",
                "id": id_of(uri, "spotify:album:")?,
                "name": name,
                "artists": pathfinder_artists(data.get("artists")?, "spotify:artist:"),
                "release_date": if year > 0 { year.to_string() } else { String::new() },
                "images": best_image(data.pointer("/coverArt/sources").unwrap_or(&Value::Null)),
            }))
        }
        "Artist" => Some(json!({
            "type": "artist",
            "id": id_of(uri, "spotify:artist:")?,
            "name": data.pointer("/profile/name").and_then(Value::as_str).unwrap_or(name),
            "images": best_image(data.pointer("/visuals/avatarImage/sources").unwrap_or(&Value::Null)),
        })),
        "Playlist" => Some(json!({
            "type": "playlist",
            "id": id_of(uri, "spotify:playlist:")?,
            "name": name,
            "description": data.get("description").and_then(Value::as_str).unwrap_or(""),
            "owner": {
                "id": "",
                "display_name": data.pointer("/ownerV2/data/username").and_then(Value::as_str).unwrap_or(""),
            },
            "public": true,
            "images": best_image(data.pointer("/images/items/0/sources").unwrap_or(&Value::Null)),
        })),
        _ => None,
    }
}

fn lyric_heuristic(query: &str, track: &Value) -> bool {
    let mut fields = vec![
        track["name"].as_str().unwrap_or("").to_lowercase(),
        track.pointer("/album/name").and_then(Value::as_str).unwrap_or("").to_lowercase(),
    ];

    for artist in track["artists"].as_array().into_iter().flatten() {
        fields.push(artist["name"].as_str().unwrap_or("").to_lowercase());
    }

    let mut checked = false;

    for word in query.split_whitespace().filter(|word| word.chars().count() >= 3) {
        checked = true;
        let word = word.to_lowercase();

        if fields.iter().any(|field| field.contains(&word)) {
            return false;
        }
    }

    checked
}

// SearchView states the match reason per track; Pathfinder does not, so its window decides
// what it can and a visible-metadata check fills the rest.
fn label_track(row: Value, flags: &HashMap<String, bool>, query: &str) -> Value {
    if row["type"] != "track" {
        return row;
    }

    let mut row = row;
    let matched = flags
        .get(row["id"].as_str().unwrap_or(""))
        .copied()
        .unwrap_or_else(|| lyric_heuristic(query, &row));
    row["lyrics_match"] = json!(matched);
    row
}

fn hit_page(items: &Value, offset: usize, hits: bool, flags: &HashMap<String, bool>, query: &str) -> Value {
    let entries = items.get("items").and_then(Value::as_array);
    let total = items.get("totalCount").and_then(Value::as_u64).unwrap_or(0);
    let next = items.pointer("/pagingInfo/nextOffset").filter(|value| !value.is_null());
    let rows: Vec<Value> = entries
        .into_iter()
        .flatten()
        .filter_map(|entry| {
            let wrapper = if hits { entry.get("item")? } else { entry };
            pathfinder_entity(wrapper.get("data")?)
        })
        .map(|row| label_track(row, flags, query))
        .collect();

    json!({
        "items": rows,
        "offset": offset,
        "limit": PAGE,
        "total": total.max(rows.len() as u64),
        "next": if next.is_some() { json!("more") } else { Value::Null },
    })
}

fn normalize_pathfinder(answer: &Value, offset: usize, flags: &HashMap<String, bool>, query: &str) -> Option<String> {
    let search = answer.get("data")?.get("searchV2")?;

    if !search.is_object() {
        return None;
    }

    let top = if offset == 0 {
        search
            .pointer("/topResultsV2/itemsV2/0/item/data")
            .and_then(pathfinder_entity)
            .map(|row| label_track(row, flags, query))
    } else {
        None
    };
    let tracks = hit_page(search.get("tracksV2").unwrap_or(&Value::Null), offset, true, flags, query);
    let artists = hit_page(search.get("artists").unwrap_or(&Value::Null), offset, false, flags, query);
    let albums = hit_page(search.get("albumsV2").unwrap_or(&Value::Null), offset, false, flags, query);
    let playlists = hit_page(search.get("playlists").unwrap_or(&Value::Null), offset, false, flags, query);

    Some(
        json!({
            "top": top,
            "tracks": tracks,
            "artists": artists,
            "albums": albums,
            "playlists": playlists,
        })
        .to_string(),
    )
}

fn pathfinder_request(query: &str, offset: usize) -> Value {
    json!({
        "operationName": "searchDesktop",
        "variables": {
            "searchTerm": query,
            "offset": offset,
            "limit": PAGE,
            "numberOfTopResults": 5,
            "includeAudiobooks": false,
            "includeArtistHasConcertsField": false,
            "includePreReleases": true,
            "includeAlbumPreReleases": false,
            "includeAuthors": false,
            "includeEpisodeContentRatingsV2": false,
            "isPrefix": null,
            "sectionFilters": ["GENERIC"],
        },
        "extensions": {"persistedQuery": {"version": 1, "sha256Hash": SEARCH_QUERY}},
    })
}

async fn search(session: Session, request: Value) -> Result<String, String> {
    let query = request["query"].as_str().unwrap_or("").trim().to_string();

    if query.is_empty() {
        return Err("Empty search".to_string());
    }

    let offset = request["offset"].as_u64().unwrap_or(0) as usize;
    let (answer, view_tracks) = tokio::join!(
        pathfinder(&session, pathfinder_request(&query, offset)),
        hits(&session, &query, "track", offset)
    );
    let flags: HashMap<String, bool> = view_tracks
        .unwrap_or_default()
        .0
        .iter()
        .filter_map(|item| {
            Some((
                item["id"].as_str()?.to_string(),
                item["lyrics_match"].as_bool().unwrap_or(false),
            ))
        })
        .collect();

    if let Ok(answer) = answer {
        if let Some(page) = normalize_pathfinder(&answer, offset, &flags, &query) {
            return Ok(page);
        }
    }

    search_view(session, request).await
}

async fn search_view(session: Session, request: Value) -> Result<String, String> {
    let query = request["query"].as_str().unwrap_or("").trim().to_string();

    if query.is_empty() {
        return Err("Empty search".to_string());
    }

    let filter = request["filter"].as_u64().unwrap_or(0);
    let offset = request["offset"].as_u64().unwrap_or(0) as usize;
    let entities: Vec<String> = match filter {
        FILTER_SONGS => vec!["track".to_string()],
        FILTER_ARTISTS => vec!["artist".to_string()],
        FILTER_ALBUMS => vec!["album".to_string()],
        FILTER_PLAYLISTS => vec!["playlist".to_string()],
        _ => vec![
            "track".to_string(),
            "artist".to_string(),
            "album".to_string(),
            "playlist".to_string(),
        ],
    };
    let slots = entities.len();
    let results: Vec<(String, Result<(Vec<Value>, bool), String>)> =
        stream::iter(entities.clone())
            .map(|kind| {
                let session = session.clone();
                let query = query.clone();

                async move {
                    let answer = hits(&session, &query, &kind, offset).await;
                    (kind, answer)
                }
            })
            .buffer_unordered(slots)
            .collect()
            .await;
    let mut found: HashMap<String, (Vec<Value>, bool)> = HashMap::new();

    for (kind, result) in results {
        if let Ok(answer) = result {
            found.insert(kind, answer);
        }
    }

    // The main section decides the page; a missing side section only trims the previews.
    let main = entities[0].clone();

    if !found.contains_key(&main) {
        return Err("Spotify search failed".to_string());
    }

    let mut sections = serde_json::Map::new();

    for kind in entities {
        let paged = kind == main;
        let (items, more) = found.remove(&kind).unwrap_or_default();
        sections.insert(format!("{kind}s"), section(items, offset, paged, more));
    }

    Ok(Value::Object(sections).to_string())
}

/// Searches Spotify through spclient's SearchView.
///
/// Input: `{"query","filter","offset"}`. Output: the Web API search shape
/// (`tracks`, `artists`, `albums`, `playlists`), so callers share one parser.
#[no_mangle]
pub extern "C" fn spotify_bridge_search(
    input: *const c_char,
    json_out: *mut *mut c_char,
    error_out: *mut c_char,
    error_capacity: usize,
) -> c_int {
    catch_unwind(AssertUnwindSafe(|| {
        if json_out.is_null() {
            write_c_buffer(error_out, error_capacity, "Invalid output pointer");
            return -1;
        }

        unsafe {
            *json_out = std::ptr::null_mut();
        }

        let Some(input) = cstr_to_string(input) else {
            write_c_buffer(error_out, error_capacity, "Invalid search request");
            return -1;
        };
        let Ok(request) = serde_json::from_str::<Value>(&input) else {
            write_c_buffer(error_out, error_capacity, "Invalid search request");
            return -1;
        };
        let (runtime, session) = match connected_session(error_out, error_capacity) {
            Ok(answered) => answered,
            Err(code) => return code,
        };
        let fetched = run_on_worker(&runtime, async move {
            match tokio::time::timeout(CALL_TIMEOUT, search(session, request)).await {
                Ok(result) => result,
                Err(_) => Err("Spotify search timed out".to_string()),
            }
        });

        match fetched {
            Ok(text) => hand_out_json(json_out, text, error_out, error_capacity),
            Err(err) => {
                write_c_buffer(error_out, error_capacity, &err);
                -1
            }
        }
    }))
    .unwrap_or_else(|payload| {
        write_c_buffer(error_out, error_capacity, &format_panic_payload(payload));
        -1
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    fn number(mut value: u64) -> Vec<u8> {
        let mut out = Vec::new();

        while value >= 0x80 {
            out.push((value as u8 & 0x7f) | 0x80);
            value >>= 7;
        }

        out.push(value as u8);
        out
    }

    fn field(tag: u32, value: &[u8]) -> Vec<u8> {
        let mut out = number(((tag as u64) << 3) | 2);
        out.extend(number(value.len() as u64));
        out.extend_from_slice(value);
        out
    }

    fn varint(tag: u32, value: u64) -> Vec<u8> {
        let mut out = number((tag as u64) << 3);
        out.extend(number(value));
        out
    }

    #[test]
    fn track_hits_carry_their_album_artists_and_duration() {
        let album = [field(1, b"spotify:album:0123456789012345678902"), field(2, b"Record")].concat();
        let artist = [field(1, b"spotify:artist:0123456789012345678903"), field(2, b"Band")].concat();
        let duration = [varint(1, 123), varint(2, 500_000_000)].concat();
        let track = [
            varint(1, 1),
            field(3, &album),
            field(4, &artist),
            field(18, &duration),
        ]
        .concat();
        let hit = [
            field(1, b"spotify:track:0123456789012345678901"),
            field(2, b"Song"),
            field(3, b"spotify:image:ab67616d00001e02ab67616d00001e02ab67616d"),
            field(5, &track),
        ]
        .concat();
        let decoded = Fields::decode(&hit).unwrap();
        assert_eq!(decoded.string(1), "spotify:track:0123456789012345678901");
        assert_eq!(decoded.child(5).unwrap().child(3).unwrap().string(2), "Record");
        let parsed = entity(&hit).unwrap();

        assert_eq!(parsed["id"], "0123456789012345678901");
        assert_eq!(parsed["name"], "Song");
        assert_eq!(parsed["explicit"], true);
        assert_eq!(parsed["duration_ms"], 123_500);
        assert_eq!(parsed["album"]["id"], "0123456789012345678902");
        assert_eq!(parsed["album"]["name"], "Record");
        assert_eq!(parsed["artists"][0]["name"], "Band");
        assert_eq!(parsed["album"]["images"][0]["url"],
            "https://i.scdn.co/image/ab67616d00001e02ab67616d00001e02ab67616d");
    }

    #[test]
    fn playlists_keep_their_owner_and_spotify_playlists_parse_too() {
        let list = [varint(3, 42), field(5, b"Spotify")].concat();
        let hit = [
            field(1, b"spotify:playlist:0123456789012345678904"),
            field(2, b"This Is Someone"),
            field(7, &list),
        ]
        .concat();
        let parsed = entity(&hit).unwrap();

        assert_eq!(parsed["id"], "0123456789012345678904");
        assert_eq!(parsed["owner"]["display_name"], "Spotify");
        assert_eq!(parsed["tracks"]["total"], 42);
    }

    #[test]
    fn entries_without_a_catalogue_uri_are_skipped() {
        assert!(entity(&field(2, b"No uri")).is_none());
        assert!(entity(&field(1, b"spotify:track:bad")).is_none());
    }

    #[test]
    fn pathfinder_page_keeps_the_best_match_and_sections() {
        let answer = json!({"data": {"searchV2": {
            "topResultsV2": {"itemsV2": [{"item": {
                "__typename": "PlaylistResponseWrapper",
                "data": {"__typename": "Playlist", "uri": "spotify:playlist:0123456789012345678904",
                         "name": "This Is Someone", "ownerV2": {"data": {"username": "Spotify"}},
                         "images": {"items": [{"sources": [{"url": "https://i.scdn.co/a", "width": 300}]}]}}
            }}]},
            "tracksV2": {"totalCount": 1, "pagingInfo": {"nextOffset": null}, "items": [{"item": {"data": {
                "__typename": "Track", "uri": "spotify:track:0123456789012345678901", "name": "Song",
                "duration": {"totalMilliseconds": 1000},
                "albumOfTrack": {"uri": "spotify:album:0123456789012345678902", "name": "Record",
                                 "coverArt": {"sources": []}},
                "artists": {"items": [{"uri": "spotify:artist:0123456789012345678903",
                                       "profile": {"name": "Band"}}]}
            }}}]},
            "artists": {"totalCount": 0, "pagingInfo": {"nextOffset": null}, "items": []},
            "albumsV2": {"totalCount": 0, "pagingInfo": {"nextOffset": null}, "items": []},
            "playlists": {"totalCount": 0, "pagingInfo": {"nextOffset": null}, "items": []}
        }}});
        let mut flags = HashMap::new();
        flags.insert("0123456789012345678901".to_string(), true);
        let text = normalize_pathfinder(&answer, 0, &flags, "michael jackson").unwrap();
        let page: Value = serde_json::from_str(&text).unwrap();

        assert_eq!(page["top"]["name"], "This Is Someone");
        assert_eq!(page["top"]["owner"]["display_name"], "Spotify");
        assert_eq!(page["tracks"]["items"][0]["album"]["name"], "Record");
        assert_eq!(page["tracks"]["items"][0]["artists"][0]["name"], "Band");
        assert_eq!(page["tracks"]["items"][0]["lyrics_match"], true);
        assert_eq!(page["tracks"]["offset"], 0);
        assert!(page["tracks"]["next"].is_null());
        assert!(normalize_pathfinder(&json!({"data": {"searchV2": null}}), 0, &HashMap::new(), "")
            .is_none());
    }

    #[test]
    fn paged_sections_fill_the_shared_web_shape() {
        let items = vec![json!({"id": "a"})];
        let paged = section(items.clone(), 10, true, true);
        let plain = section(items, 10, false, true);

        assert_eq!(paged["offset"], 10);
        assert_eq!(paged["limit"], PAGE);
        assert_eq!(paged["next"], "more");
        assert_eq!(plain["offset"], Value::Null);
        assert!(plain.get("next").is_none());
    }
}
