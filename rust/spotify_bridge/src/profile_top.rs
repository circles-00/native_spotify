//! Monthly profile shelves use the Web Player's userTopContent persisted query.
use super::stations::{connected_session, hand_out_json, pathfinder};
use super::{cstr_to_string, run_on_worker};
use serde_json::{json, Value};
use std::os::raw::{c_char, c_int};
use std::panic::{catch_unwind, AssertUnwindSafe};
use std::time::Duration;

const QUERY: &str = "61b7353d3625780022dbc63d459eb64cd609e7e5e2a820f9160d65030efe2e15";

fn request() -> Value {
    let input = json!({"offset":0, "limit":50, "sortBy":"AFFINITY", "timeRange":"SHORT_TERM"});

    json!({
        "operationName": "userTopContent",
        "variables": {
            "includeTopArtists": true, "topArtistsInput": input,
            "includeTopTracks": true, "topTracksInput": input
        },
        "extensions": {"persistedQuery":{"version":1, "sha256Hash":QUERY}}
    })
}

fn id<'a>(item: &'a Value, prefix: &str) -> Option<&'a str> {
    item["uri"]
        .as_str()?
        .strip_prefix(prefix)
        .filter(|s| s.len() == 22 && s.bytes().all(|b| b.is_ascii_alphanumeric()))
}

fn artist(item: &Value) -> Option<Value> {
    let id = id(item, "spotify:artist:")?;
    let name = item["profile"]["name"].as_str()?;

    Some(json!({"type":"artist", "id":id, "name":name,
        "images":item["visuals"]["avatarImage"]["sources"]}))
}

fn track(item: &Value) -> Option<Value> {
    let track_id = id(item, "spotify:track:")?;
    let name = item["name"].as_str()?;
    let album = &item["albumOfTrack"];
    let artists: Vec<_> = item["artists"]["items"]
        .as_array()?
        .iter()
        .filter_map(artist)
        .collect();

    if album.is_null() || artists.is_empty() {
        return None;
    }

    Some(json!({
        "type":"track", "id":track_id, "name":name, "artists":artists,
        "duration_ms":item["duration"]["totalMilliseconds"],
        "explicit":item["contentRating"]["label"] == "EXPLICIT",
        "album":{"id":id(album,"spotify:album:"), "name":album["name"],
                 "images":album["coverArt"]["sources"]}
    }))
}

fn shelf(page: &Value, convert: fn(&Value) -> Option<Value>) -> Option<Vec<Value>> {
    let entries = page["items"].as_array()?;
    let items: Vec<_> = entries
        .iter()
        .filter_map(|entry| convert(&entry["data"]))
        .take(50)
        .collect();

    if items.is_empty() && (!entries.is_empty() || page["totalCount"].as_u64() != Some(0)) {
        return None;
    }

    Some(items)
}

fn normalize(response: &Value) -> Result<String, String> {
    let profile = &response["data"]["me"]["profile"];
    let artists = shelf(&profile["topArtists"], artist);
    let tracks = shelf(&profile["topTracks"], track);

    if artists.is_none() && tracks.is_none() {
        return Err("No profile shelves".into());
    }

    Ok(json!({"artists":artists,"tracks":tracks}).to_string())
}

// Private listening data must belong to the same account as the visible profile.
#[no_mangle]
pub extern "C" fn spotify_bridge_profile_top(user: *const c_char, out: *mut *mut c_char) -> c_int {
    catch_unwind(AssertUnwindSafe(|| {
        if out.is_null() {
            return -1;
        }

        unsafe {
            *out = std::ptr::null_mut();
        }
        let mut error = [0 as c_char; 160];
        let Ok((runtime, session)) = connected_session(error.as_mut_ptr(), error.len()) else {
            return -1;
        };
        let Some(user) = cstr_to_string(user) else {
            return -1;
        };

        if user.is_empty() || user != session.username() {
            return -1;
        }

        let result = run_on_worker(&runtime, async move {
            let response =
                tokio::time::timeout(Duration::from_secs(8), pathfinder(&session, request()))
                    .await
                    .map_err(|_| "Profile request timed out".to_owned())??;
            normalize(&response)
        });

        match result {
            Ok(text) => hand_out_json(out, text, error.as_mut_ptr(), error.len()),
            Err(_) => -1,
        }
    }))
    .unwrap_or(-1)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn monthly_shelves_keep_rank_and_metadata() {
        let vars = &request()["variables"];
        assert_eq!(vars["topArtistsInput"], vars["topTracksInput"]);
        assert_eq!(vars["topTracksInput"]["timeRange"], "SHORT_TERM");

        let a = json!({"uri":"spotify:artist:0123456789012345678901","profile":{"name":"One"},
            "visuals":{"avatarImage":{"sources":[{"url":"art"}]}}});
        let t = json!({"uri":"spotify:track:0123456789012345678902","name":"Song",
            "artists":{"items":[a]},"duration":{"totalMilliseconds":1234},
            "albumOfTrack":{"name":"Record","coverArt":{"sources":[{"url":"cover"}]}}});
        let root = json!({"data":{"me":{"profile":{
            "topArtists":{"items":[{"data":a}]},
            "topTracks":{"items":[{"data":null},{"data":t}]}
        }}}});
        let result: Value = serde_json::from_str(&normalize(&root).unwrap()).unwrap();
        assert_eq!(result["artists"][0]["images"][0]["url"], "art");
        assert_eq!(result["tracks"][0]["artists"][0]["name"], "One");
        assert_eq!(result["tracks"][0]["duration_ms"], 1234);
        assert_eq!(result["tracks"][0]["album"]["images"][0]["url"], "cover");
    }

    #[test]
    fn distinguish_unavailable_from_empty() {
        assert!(normalize(&json!({"errors":[{}]})).is_err());
        assert!(shelf(&json!({"items":[{}]}), artist).is_none());
        assert_eq!(
            shelf(&json!({"items":[],"totalCount":0}), track),
            Some(vec![])
        );
    }
}
