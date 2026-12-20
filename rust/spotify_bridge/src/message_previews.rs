//! Resolve shared Spotify items independently of the conversation fetch.
use super::{bytes_to_hex, get_spclient, tracks, Session, SpotifyId};
use futures_util::{stream, StreamExt};
use librespot_protocol::metadata::{Album, Artist, Episode, ImageGroup, Show};
use librespot_protocol::playlist4_external::SelectedListContent;
use protobuf::Message;
use serde_json::{json, Value};
use std::time::Duration;

fn artwork(group: Option<&ImageGroup>) -> String {
    let image = group.and_then(|g| g.image.iter().find(|image| !image.file_id().is_empty()));

    match image {
        Some(image) => format!("https://i.scdn.co/image/{}", bytes_to_hex(image.file_id())),
        None => String::new(),
    }
}

/// Playlist covers come from several Spotify CDNs (mosaic, blend, pickasso, image-cdn).
/// Accept the same hosts the shared artwork loader allows.
fn spotify_image_url(url: &str) -> bool {
    let Some(rest) = url.strip_prefix("https://") else {
        return false;
    };
    let host = rest.split('/').next().unwrap_or_default();

    host.ends_with(".scdn.co") || host.ends_with(".spotifycdn.com")
}

fn parts(uri: &str) -> Option<(&str, &str)> {
    let (kind, id) = uri.strip_prefix("spotify:")?.split_once(':')?;

    if !matches!(
        kind,
        "track" | "album" | "episode" | "artist" | "show" | "playlist"
    ) || id.len() != 22
        || !id.bytes().all(|ch| ch.is_ascii_alphanumeric())
    {
        return None;
    }

    Some((kind, id))
}

async fn preview(session: &Session, uri: &str) -> Option<Value> {
    let (kind, id) = parts(uri)?;

    if kind == "track" {
        let (_, track) = tracks::resolve_one(session.clone(), id.to_owned()).await?;
        return Some(track);
    }

    let path = if kind == "playlist" {
        format!("/playlist/v2/playlist/{id}?from=0&length=1")
    } else {
        let raw = SpotifyId::from_base62(id).ok()?.to_raw();
        format!("/metadata/4/{kind}/{}", bytes_to_hex(&raw))
    };
    let data = get_spclient(session, &path, "application/x-protobuf")
        .await
        .ok()?;

    match kind {
        "album" => {
            let album = Album::parse_from_bytes(&data).ok()?;
            let artist = album.artist.first().map(Artist::name).unwrap_or_default();
            Some(
                json!({"title":album.name(), "artist":artist, "artwork":artwork(album.cover_group.as_ref())}),
            )
        }
        "artist" => {
            let artist = Artist::parse_from_bytes(&data).ok()?;
            Some(json!({"title":artist.name(), "artwork":artwork(artist.portrait_group.as_ref())}))
        }
        "episode" => {
            let episode = Episode::parse_from_bytes(&data).ok()?;
            let show = episode.show.as_ref().map(Show::name).unwrap_or_default();
            Some(
                json!({"title":episode.name(), "artist":show, "artwork":artwork(episode.cover_image.as_ref())}),
            )
        }
        "show" => {
            let show = Show::parse_from_bytes(&data).ok()?;
            Some(
                json!({"title":show.name(), "artist":show.publisher(), "artwork":artwork(show.cover_image.as_ref())}),
            )
        }
        "playlist" => {
            let playlist = SelectedListContent::parse_from_bytes(&data).ok()?;
            let attributes = playlist.attributes.as_ref()?;
            let sized = attributes
                .picture_size
                .iter()
                .map(|pic| pic.url())
                .find(|url| spotify_image_url(url));
            let image = match sized {
                Some(url) => url.to_owned(),
                None if !attributes.picture().is_empty() => format!(
                    "https://i.scdn.co/image/{}",
                    bytes_to_hex(attributes.picture())
                ),
                None => String::new(),
            };

            Some(
                json!({"title":attributes.name(), "artist":playlist.owner_username(), "artwork":image}),
            )
        }
        _ => None,
    }
}

pub(super) async fn fetch(session: &Session, uris: &[Value]) -> Value {
    let items = stream::iter(uris.iter().filter_map(Value::as_str).take(8))
        .map(|uri| async move {
            let result = tokio::time::timeout(Duration::from_secs(4), preview(session, uri)).await;
            let mut item = result.ok().flatten().unwrap_or_else(|| json!({}));
            item["uri"] = json!(uri);
            item
        })
        .buffered(8)
        .collect::<Vec<_>>()
        .await;

    json!({"items":items})
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn only_accept_catalog_ids() {
        assert_eq!(
            parts("spotify:track:1234567890123456789012"),
            Some(("track", "1234567890123456789012"))
        );
        assert!(parts("spotify:track:../../other").is_none());
        assert!(parts("spotify:unknown:1234567890123456789012").is_none());
        assert!(parts("spotify:playlist:123456789012345678901?").is_none());
    }

    #[test]
    fn accept_every_spotify_cover_host() {
        assert!(spotify_image_url("https://mosaic.scdn.co/640/abc"));
        assert!(spotify_image_url("https://image-cdn-ak.spotifycdn.com/image/abc"));
        assert!(spotify_image_url("https://pickasso.spotifycdn.com/image/abc"));
        assert!(!spotify_image_url("http://i.scdn.co/image/abc"));
        assert!(!spotify_image_url("https://scdn.co.example.com/image"));
        assert!(!spotify_image_url("https://example.com/i.scdn.co/x"));
    }
}
