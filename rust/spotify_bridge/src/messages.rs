//! Android Messages transport. Only fixed operations can reach the private service.
use super::message_wire::{contribution, Fields, Result};
use super::{
    cstr_to_string, desktop_auth_tokens, desktop_http_client, get_spclient, resolve_profile, state,
    MetaCache,
};
use futures_util::{stream, StreamExt};
use librespot_core::Session;
use serde_json::{json, Value};
use std::ffi::{c_char, CString};
use std::sync::{Arc, Mutex};
use std::time::Duration;

const FAILED: &str = "Spotify Messages is unavailable.";
const INVALID: &str = "Invalid message or recipient.";
const LIMIT: usize = 2 * 1024 * 1024;

async fn post(session: &Session, route: &str, body: Fields) -> Result<Fields> {
    let (access, client) = desktop_auth_tokens(session).await.map_err(|_| FAILED)?;
    let url = format!("https://spclient.wg.spotify.com/speechless/v1/{route}");
    let mut response = desktop_http_client()
        .map_err(|_| FAILED)?
        .post(url)
        .bearer_auth(access)
        .header("client-token", client)
        .header("Accept", "application/x-protobuf")
        .header("Content-Type", "application/x-protobuf")
        .body(body.bytes())
        .send()
        .await
        .map_err(|_| FAILED)?;

    match response.status().as_u16() {
        200..=299 => (),
        401 | 403 => return Err("Spotify denied access to Messages for this session."),
        429 => return Err("Too many requests. Try again later."),
        _ => return Err(FAILED),
    }

    let mut bytes = Vec::new();

    while let Some(chunk) = response.chunk().await.map_err(|_| FAILED)? {
        if bytes.len() + chunk.len() > LIMIT {
            return Err("Messages response too large.");
        }

        bytes.extend_from_slice(&chunk);
    }

    Fields::decode(&bytes)
}

fn username(value: &str) -> bool {
    !value.is_empty()
        && value.len() <= 128
        && value != "."
        && value != ".."
        && !value.contains(['/', '?', '#', '\\', ':', '%'])
        && !value.chars().any(char::is_control)
}

/// People the signed-in user follows, so Share and New message can find friends who have
/// no conversation yet. Artists are skipped; a failed lookup just yields an empty list.
async fn following(session: &Session) -> Vec<Value> {
    let me = session.username();

    if !username(&me) {
        return Vec::new();
    }

    let path = format!("/user-profile-view/v3/profile/{me}/following?market=from_token");
    let request = get_spclient(session, &path, "application/json");

    let Ok(Ok(bytes)) = tokio::time::timeout(Duration::from_secs(4), request).await else {
        return Vec::new();
    };

    let Ok(body) = serde_json::from_slice::<Value>(&bytes) else {
        return Vec::new();
    };

    let Some(profiles) = body["profiles"].as_array() else {
        return Vec::new();
    };

    profiles
        .iter()
        .filter_map(|profile| {
            let user = profile["uri"].as_str()?.strip_prefix("spotify:user:")?;

            if !username(user) || user == me {
                return None;
            }

            let name = profile["name"].as_str().filter(|n| !n.is_empty()).unwrap_or(user);
            let image = profile["image_url"].as_str().unwrap_or("");
            Some(json!({"user": user, "name": name, "image": image}))
        })
        .collect()
}

async fn inbox(session: &Session, meta: &Arc<Mutex<MetaCache>>) -> Result<Value> {
    let request = Fields::default().number(1, 2).number(2, 50);
    let (response, people) = tokio::join!(
        post(session, "retrieve/chats-share-set/latest", request),
        following(session)
    );
    let response = response?;
    let rows = response.inbox(&session.username())?;

    let chats = stream::iter(rows)
        .map(|mut row| async move {
            let user = row["users"][0].as_str().unwrap_or("").to_owned();

            if !row["group"].as_bool().unwrap_or(false) && username(&user) {
                let uri = format!("spotify:user:{user}");

                if let Ok(profile) = tokio::time::timeout(
                    Duration::from_secs(2),
                    resolve_profile(session, meta, &uri),
                )
                .await
                {
                    row["name"] = json!(profile.name);
                    row["image"] = json!(profile.image_url);
                }
            }

            row
        })
        .buffered(8)
        .collect::<Vec<_>>()
        .await;

    Ok(json!({"chats": chats, "following": people}))
}

async fn execute(session: Session, meta: Arc<Mutex<MetaCache>>, input: Value) -> Result<Value> {
    let me = session.username();
    let op = input["op"].as_str().unwrap_or("");
    let chat = input["id"].as_str().unwrap_or("");
    let text = input["text"].as_str().unwrap_or("").trim();

    if !matches!(op, "inbox" | "direct" | "group" | "previews")
        && (chat.is_empty() || chat.len() > 512)
    {
        return Err(INVALID);
    }

    let request = Fields::default();

    match op {
        "previews" => {
            let uris = input["uris"].as_array().ok_or(INVALID)?;
            return Ok(super::message_previews::fetch(&session, uris).await);
        }
        "inbox" => return inbox(&session, &meta).await,
        "history" => {
            let request = request.text(1, chat).number(3, 100).number(5, 2);
            let response = post(&session, "retrieve/hierarchy", request).await?;
            return Ok(json!({"messages": response.history(&me)?}));
        }
        "direct" if username(text) && text != me => {
            let lookup = request.text(1, text).number(2, 1);
            let response = post(&session, "can-message-users", lookup).await?;

            if let Some(id) = response.direct(text)? {
                return Ok(json!({"id": id}));
            }

            let create = Fields::default()
                .number(1, 1)
                .text(2, text)
                .wrap(8)
                .wrap(1)
                .wrap(1);
            let result = post(&session, "submit/request", create).await?;
            return Ok(json!({"id": result.child(1)?.id()?}));
        }
        "group" => {
            let members = input["users"].as_array().ok_or(INVALID)?;

            if !(2..=9).contains(&members.len()) || text.len() > 256 {
                return Err(INVALID);
            }

            let mut create = request;

            for user in members {
                let user = user
                    .as_str()
                    .filter(|u| username(u) && *u != me)
                    .ok_or(INVALID)?;
                create = create.text(2, user);
            }

            if !text.is_empty() {
                create = create.text(3, text);
            }

            let result = post(&session, "group/create", create).await?;
            return Ok(json!({"id": result.child(1)?.id()?}));
        }
        "send" if !text.is_empty() && text.len() <= 4096 => {
            let share = input["share"].as_bool().unwrap_or(false);

            if share && !text.starts_with("spotify:") {
                return Err(INVALID);
            }

            post(&session, "submit/request", contribution(chat, text, share)).await?;
        }
        "seen" => {
            let ack = request
                .number(3, 1)
                .wrap(2)
                .text(1, chat)
                .wrap(2)
                .wrap(3)
                .wrap(1);
            post(&session, "submit/request", ack).await?;
        }
        "accept" | "decline" => {
            let reply = request
                .text(1, chat)
                .number(2, if op == "accept" { 2 } else { 4 });
            post(&session, "submit/request", reply.wrap(4).wrap(1).wrap(1)).await?;
        }
        _ => return Err(INVALID),
    }

    Ok(json!({"ok": true}))
}

fn run(input: *const c_char) -> Result<Value> {
    let input = cstr_to_string(input).ok_or(INVALID)?;
    let request = serde_json::from_str(&input).map_err(|_| INVALID)?;
    let (runtime, session, meta) = {
        let bridge = state().map_err(|_| FAILED)?.lock().map_err(|_| FAILED)?;
        (
            bridge.runtime.clone(),
            bridge.session.clone().ok_or(FAILED)?,
            bridge.meta.clone(),
        )
    };

    runtime.block_on(async {
        tokio::time::timeout(Duration::from_secs(35), execute(session, meta, request))
            .await
            .map_err(|_| "Spotify Messages timed out.")?
    })
}

#[no_mangle]
pub extern "C" fn spotify_bridge_messages(input: *const c_char) -> *mut c_char {
    std::panic::catch_unwind(|| {
        let value = run(input).unwrap_or_else(|error| json!({"error": error}));
        let output = value.to_string();

        if output.len() > LIMIT {
            return std::ptr::null_mut();
        }

        CString::new(output)
            .map(CString::into_raw)
            .unwrap_or_default()
    })
    .unwrap_or_default()
}
