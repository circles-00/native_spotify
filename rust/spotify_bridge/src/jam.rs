//! The social-connect REST flow is described in docs/protocols/jams.md.
use super::{
    cstr_to_string, desktop_auth_tokens, desktop_http_client, run_on_worker, stations,
    write_c_buffer,
};
use librespot_core::Session;
use reqwest::{Method, StatusCode};
use serde_json::{json, Value};
use std::os::raw::{c_char, c_int};
use std::panic::catch_unwind;
use url::Url;

const HOST: &str = "https://spclient.wg.spotify.com";
const FAILED: &str = "Spotify couldn't update the Jam.";

fn request(operation: &str, id: &str) -> Result<(Method, Url), String> {
    let (method, path, suffix) = match operation {
        "start" => (
            Method::GET,
            "/social-connect/v2/sessions/current_or_new?activate=true",
            None,
        ),
        "queue-only" => (
            Method::PUT,
            "/social-connect/v2/sessions/current/queue_only_mode/enabled",
            None,
        ),
        "playback" => (
            Method::PUT,
            "/social-connect/v2/sessions/current/queue_only_mode/disabled",
            None,
        ),
        "volume-on" => (
            Method::PUT,
            "/social-connect/v2/sessions/current/volume_control/ENABLED",
            None,
        ),
        "volume-off" => (
            Method::PUT,
            "/social-connect/v2/sessions/current/volume_control/DISABLED",
            None,
        ),
        "poll" | "status" => (
            Method::GET,
            "/social-connect/v2/devices",
            Some("jam_status"),
        ),
        "leave" => (Method::POST, "/social-connect/v3/sessions", Some("leave")),
        "end" => (Method::DELETE, "/social-connect/v3/sessions", None),
        "kick" | "kick-all" => (Method::POST, "/social-connect/v3/sessions", None),
        _ => return Err(FAILED.into()),
    };

    let mut url = Url::parse(&format!("{HOST}{path}")).map_err(|_| FAILED)?;

    // Removing one guest names the session and the member, separated by a newline.
    if operation == "kick" || operation == "kick-all" {
        let (session, member) = id.split_once('\n').unwrap_or((id, ""));
        let member_needed = operation == "kick";

        if matches!(session, "" | "." | "..")
            || (member_needed && matches!(member, "" | "." | ".."))
        {
            return Err(FAILED.into());
        }

        let mut parts = url.path_segments_mut().map_err(|_| FAILED)?;
        parts.push(session);

        if member_needed {
            parts.extend(["member", member, "kick"]);
        } else {
            parts.extend(["participant", "all", "kick"]);
        }

        drop(parts);
        return Ok((method, url));
    }

    if matches!(operation, "poll" | "status" | "leave" | "end") {
        if matches!(id, "" | "." | "..") {
            return Err("Play music on a device first.".into());
        }

        let mut parts = url.path_segments_mut().map_err(|_| FAILED)?;
        parts.push(id);

        if let Some(segment) = suffix {
            parts.push(segment);
        }
    }

    Ok((method, url))
}

fn invite_body(session: &Value) -> Option<Value> {
    let token = session["join_session_token"].as_str()?;
    let uri = session["join_session_uri"].as_str()?;

    if token.is_empty() || uri.is_empty() {
        return None;
    }

    Some(json!({
        "spotify_uri": uri,
        "custom_data": [{"key":"ssp","value":"1"},{"key":"app_destination","value":"socialsession"}],
        "link_preview": {
            "title":"Join my Jam on Spotify",
            "image_url":format!("https://shareables.scdn.co/publish/socialsession/{token}")
        },
        "utm_parameters": {
            "utm_campaign": null, "utm_term": null, "utm_medium": "share-link",
            "utm_content": null, "utm_source": "share-options-sheet"
        }
    }))
}

fn direct_link(session: &Value) -> Option<String> {
    // Spotify's own session read carries a ready-made join link.
    if let Some(url) = session["join_session_url"]
        .as_str()
        .filter(|s| s.starts_with("https://") && s.len() < 256 && !s.contains('\0'))
    {
        return Some(url.to_string());
    }

    let token = session["join_session_token"].as_str()?;
    let safe = !token.is_empty()
        && token.len() < 128
        && token
            .bytes()
            .all(|byte| byte.is_ascii_alphanumeric() || byte == b'-' || byte == b'_');

    safe.then(|| format!("https://open.spotify.com/socialsession/{token}"))
}

/// The session as the core reads it, from any social-connect session object
/// (REST replies and dealer pushes share the shape).
pub(super) fn session_result(jam: &Value) -> Option<Value> {
    let session_id = jam["session_id"]
        .as_str()
        .filter(|s| !s.is_empty() && s.len() < 256 && !s.contains('\0'))?;
    let owner = jam["is_session_owner"].as_bool()?;
    let members: Vec<_> = jam["session_members"]
        .as_array()
        .into_iter()
        .flatten()
        .take(32)
        .map(|m| {
            json!({"id":m["id"],"username":m["username"],"name":m["display_name"],"image":m["image_url"],
            "host":m["id"].is_string() && m["id"]==jam["session_owner_id"]})
        })
        .collect();

    Some(json!({"id":session_id, "owner":owner, "members":members,
        "queue_only":jam["queue_only_mode"],"volume":jam["participantVolumeControl"],
        "timestamp":jam["timestamp"]}))
}

async fn execute(session: Session, operation: String, id: String) -> Result<String, String> {
    let (method, url) = request(&operation, &id)?;
    let http = desktop_http_client().map_err(|_| FAILED)?;
    let (access, client) = desktop_auth_tokens(&session)
        .await
        .map_err(|_| "Reconnect Spotify in Settings.")?;
    let authorized = |request: reqwest::RequestBuilder| {
        request
            .bearer_auth(&access)
            .header("client-token", &client)
            .header("Accept", "application/json")
            .header("Content-Type", "application/json")
    };

    // These calls carry no body, but Spotify answers 411 without an explicit length.
    let bodiless = method != Method::GET;
    let request = authorized(http.request(method, url));
    let request = if bodiless { request.header("Content-Length", "0") } else { request };

    // Request errors can contain private URLs. Never pass them to the UI.
    let response = request
        .send()
        .await
        .map_err(|_| FAILED)?;
    let status = response.status();

    if matches!(operation.as_str(), "poll" | "status" | "leave" | "end")
        && status == StatusCode::NOT_FOUND
    {
        return Ok("{}".into());
    }

    if !status.is_success() {
        return Err(match status {
            StatusCode::FORBIDDEN if operation == "start" => {
                "Can't host a Jam. Check Spotify Premium."
            }
            StatusCode::UNAUTHORIZED => "Reconnect Spotify in Settings.",
            StatusCode::TOO_MANY_REQUESTS => "Try again in a few minutes.",
            _ => FAILED,
        }
        .into());
    }

    if operation == "end" || operation == "leave" {
        return Ok("{}".into());
    }

    // The core polls the session again to see who is left.
    if operation == "kick" || operation == "kick-all" {
        return Ok("{\"removed\":true}".into());
    }


    let body: Value = response.json().await.map_err(|_| FAILED)?;
    let jam = if operation == "status" || operation == "poll" {
        if body["session"].is_null() || body["session"]["active"] == false {
            return Ok("{}".into());
        }
        &body["session"]
    } else {
        &body
    };

    let mut result = session_result(jam).ok_or(FAILED)?;

    if operation == "poll" || operation == "status" {
        let sub = super::state()?.lock().map_err(|_| FAILED)?.sub.clone();
        if let Ok(guard) = sub.lock() {
            result["queue"] = guard.jam_queue.attribution(&id);
        };
    }

    if operation != "start" && operation != "status" {
        return Ok(result.to_string());
    }

    // jam_status can leave out the join token; the current session read carries it.
    let mut source = jam.clone();

    if invite_body(&source).is_none() {
        let current = http.get(format!("{HOST}/social-connect/v2/sessions/current"));

        if let Ok(reply) = authorized(current).send().await {
            if reply.status().is_success() {
                if let Ok(session) = reply.json::<Value>().await {
                    if session["session_id"] == jam["session_id"] {
                        source = session;
                    }
                }
            }
        }
    }

    // A failed invite must leave the user able to end the active session.
    if let Some(payload) = invite_body(&source) {
        let post = http
            .post(format!("{HOST}/url-dispenser/v1/generate-url"))
            .json(&payload);
        if let Ok(reply) = authorized(post).send().await {
            if reply.status() == StatusCode::CREATED {
                if let Ok(link) = reply.json::<Value>().await {
                    if let Some(url) = link["shareable_url"]
                        .as_str()
                        .filter(|s| s.starts_with("https://") && s.len() < 256 && !s.contains('\0'))
                    {
                        result["link"] = json!(url);
                    }
                }
            }
        }
    }

    // Without a short link, Spotify's own join link (or its web join route) still works.
    if result["link"].is_null() {
        if let Some(link) = direct_link(&source) {
            result["link"] = json!(link);
        }
    }

    Ok(result.to_string())
}

#[no_mangle]
pub extern "C" fn spotify_bridge_jam(
    operation: *const c_char,
    id: *const c_char,
    output: *mut c_char,
    capacity: usize,
) -> c_int {
    let result = catch_unwind(|| {
        let (runtime, session) = stations::connected_session(std::ptr::null_mut(), 0)
            .map_err(|_| "Connect Spotify in Settings.")?;
        let op = cstr_to_string(operation).ok_or(FAILED)?;
        let target = cstr_to_string(id).ok_or(FAILED)?;
        let sub = super::state()?.lock().map_err(|_| FAILED)?.sub.clone();
        let dealer = sub.clone();
        let source = session.clone();
        runtime.spawn(async move {
            super::ensure_dealer_started(&source, &dealer).await;
        });

        let text = run_on_worker(&runtime, execute(session, op, target))?;
        if let Ok(mut guard) = sub.lock() {
            if text.starts_with("{\"removed\"") {
                return Ok::<String, String>(text);
            }

            guard.jam_active = text != "{}";
            if !guard.jam_active {
                guard.jam_queue = Default::default();
            }
        }
        Ok::<String, String>(text)
    });

    match result {
        Ok(Ok(text)) if text.len() < capacity => {
            write_c_buffer(output, capacity, &text);
            0
        }
        Ok(Err(message)) => {
            write_c_buffer(output, capacity, &message);
            -1
        }
        _ => -1,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn direct_invite_prefers_spotify_join_url() {
        let session = json!({"join_session_url": "https://open.spotify.com/socialsession/x", "join_session_token": "y"});
        assert_eq!(direct_link(&session).as_deref(), Some("https://open.spotify.com/socialsession/x"));
        assert!(direct_link(&json!({"join_session_url": "http://insecure"})).is_some() == false);
    }

    #[test]
    fn direct_invite_needs_a_plain_token() {
        let link = direct_link(&json!({"join_session_token": "AbC_12-x"}));
        assert_eq!(link.as_deref(), Some("https://open.spotify.com/socialsession/AbC_12-x"));
        assert!(direct_link(&json!({"join_session_token": "a/b"})).is_none());
        assert!(direct_link(&json!({"join_session_token": ""})).is_none());
        assert!(direct_link(&json!({})).is_none());
    }

    #[test]
    fn removing_guests_uses_separate_segments() {
        let (method, url) = request("kick", "s1\nm/2").unwrap();
        assert_eq!(method, Method::POST);
        assert_eq!(url.path(), "/social-connect/v3/sessions/s1/member/m%2F2/kick");

        let (_, url) = request("kick-all", "s1").unwrap();
        assert_eq!(url.path(), "/social-connect/v3/sessions/s1/participant/all/kick");

        assert!(request("kick", "s1").is_err());
        assert!(request("kick", "..\nm").is_err());
    }

    #[test]
    fn only_start_activates_and_session_ids_are_segments() {
        let (method, url) = request("start", "").unwrap();
        assert_eq!(method, Method::GET);
        assert_eq!(
            url.as_str(),
            format!("{HOST}/social-connect/v2/sessions/current_or_new?activate=true")
        );
        assert_eq!(
            request("status", "dev").unwrap().1.path(),
            "/social-connect/v2/devices/dev/jam_status"
        );
        assert!(request("status", "").is_err());
        assert_eq!(request("end", "abc").unwrap().0, Method::DELETE);
        let (method, url) = request("leave", "a/b").unwrap();
        assert_eq!(method, Method::POST);
        assert_eq!(url.path(), "/social-connect/v3/sessions/a%2Fb/leave");
    }

    #[test]
    fn host_permissions_use_distinct_casing() {
        for (action, suffix) in [
            ("queue-only", "queue_only_mode/enabled"),
            ("playback", "queue_only_mode/disabled"),
            ("volume-on", "volume_control/ENABLED"),
            ("volume-off", "volume_control/DISABLED"),
        ] {
            let (method, url) = request(action, "ignored").unwrap();
            assert_eq!(method, Method::PUT);
            assert_eq!(
                url.path(),
                format!("/social-connect/v2/sessions/current/{suffix}")
            );
        }
    }

    #[test]
    fn invites_require_both_fields() {
        let mut jam = json!({"join_session_uri":"spotify:example"});
        assert!(invite_body(&jam).is_none());
        jam["join_session_token"] = json!("example");
        let body = invite_body(&jam).unwrap();
        assert_eq!(body["spotify_uri"], jam["join_session_uri"]);
        assert_eq!(body["utm_parameters"]["utm_medium"], "share-link");
    }
}

// Live diagnostics, never run by default. Prints HTTP status codes, JSON key
// names and the guest-control values only; never tokens, IDs or names.
// NATIVE_PROBE_CREDENTIALS=<file> cargo test --release jam_probe -- --ignored --nocapture
#[cfg(test)]
mod probe {
    use super::*;
    use crate::{connect_stored, desktop_auth_tokens};
    use std::sync::Arc;

    fn keys(value: &Value) -> Vec<String> {
        value.as_object().map(|o| o.keys().cloned().collect()).unwrap_or_default()
    }

    #[test]
    #[ignore]
    fn jam_probe() {
        let path = std::env::var("NATIVE_PROBE_CREDENTIALS").expect("credentials path");
        let creds = std::fs::read_to_string(path).expect("credentials");
        let runtime = Arc::new(tokio::runtime::Runtime::new().unwrap());
        let session = connect_stored(&runtime, creds).expect("session");

        runtime.block_on(async {
            let http = desktop_http_client().unwrap();
            let (access, client) = desktop_auth_tokens(&session).await.unwrap();
            let get = |path: &str| {
                http.get(format!("{HOST}{path}"))
                    .bearer_auth(&access)
                    .header("client-token", &client)
                    .header("Accept", "application/json")
            };

            let reply = get("/social-connect/v2/sessions/current").send().await.unwrap();
            let status = reply.status();
            let body: Value = reply.json().await.unwrap_or(Value::Null);
            println!("current: {status} keys={:?}", keys(&body));
            println!(
                "  queue_only_mode={} participantVolumeControl={} owner={}",
                body["queue_only_mode"], body["participantVolumeControl"], body["is_session_owner"]
            );

            println!("  session_config={}", body["session_config"]);
            println!("  user_capabilities={}", body["user_capabilities"]);
            println!("  requires_jam_lens={} initialSessionType={}", body["requires_jam_lens"], body["initialSessionType"]);

            // The app's own path, writing back the current values.
            let playback = if body["queue_only_mode"].as_bool().unwrap_or(false) { "queue-only" } else { "playback" };
            let volume_op = if body["participantVolumeControl"] == "DISABLED" { "volume-off" } else { "volume-on" };
            for op in [playback, volume_op] {
                let outcome = execute(session.clone(), op.into(), String::new()).await;
                println!("execute {op}: {}", match &outcome { Ok(text) => format!("ok keys={:?}", keys(&serde_json::from_str(text).unwrap_or(Value::Null))), Err(e) => format!("err {e}") });
            }

            // Write the current value back, so nothing changes for the people in the Jam.
            let queue_only = body["queue_only_mode"].as_bool().unwrap_or(false);
            let volume = body["participantVolumeControl"].as_str().unwrap_or("ENABLED").to_string();
            let attempts = [
                format!("/social-connect/v2/sessions/current/queue_only_mode/{}", if queue_only { "enabled" } else { "disabled" }),
                format!("/social-connect/v2/sessions/current/volume_control/{volume}"),
            ];

            for path in attempts {
                for (method, body) in [(reqwest::Method::PUT, "length0"), (reqwest::Method::PUT, "{}")] {
                    let request = http
                        .request(method.clone(), format!("{HOST}{path}"))
                        .bearer_auth(&access)
                        .header("client-token", &client)
                        .header("Accept", "application/json")
                        .header("Content-Type", "application/json");
                    let request = if body == "length0" {
                        request.header("Content-Length", "0")
                    } else {
                        request.body(body)
                    };
                    let reply = request
                        .send()
                        .await
                        .unwrap();
                    let status = reply.status();
                    let text = reply.text().await.unwrap_or_default();
                    let parsed: Value = serde_json::from_str(&text).unwrap_or(Value::Null);
                    let name = path.rsplit_once("current/").map(|x| x.1).unwrap_or("");
                    println!("{method} ({body}) {name}: {status} body_len={} keys={:?}", text.len(), keys(&parsed));
                }
            }
        });
    }

    // Flips "Let others change the volume" and back, and reports which dealer
    // pushes arrive and when. Prints URIs, timing and key names only.
    #[test]
    #[ignore]
    fn jam_push_probe() {
        use futures_util::{SinkExt, StreamExt};
        use std::time::{Duration, Instant};

        let path = std::env::var("NATIVE_PROBE_CREDENTIALS").expect("credentials path");
        let creds = std::fs::read_to_string(path).expect("credentials");
        let runtime = Arc::new(tokio::runtime::Runtime::new().unwrap());
        let session = connect_stored(&runtime, creds).expect("session");

        runtime.block_on(async {
            let (access, client) = desktop_auth_tokens(&session).await.unwrap();
            let host = crate::resolve_dealer_host().await.unwrap();
            let (ws, _) = tokio_tungstenite::connect_async(format!("wss://{host}/?access_token={access}"))
                .await
                .unwrap();
            let (mut sink, mut read) = ws.split();
            let start = Instant::now();
            let mut connection = None;

            while connection.is_none() {
                let Some(Ok(tokio_tungstenite::tungstenite::Message::Text(text))) = read.next().await else {
                    continue;
                };
                let value: Value = serde_json::from_str(text.as_str()).unwrap_or(Value::Null);
                let uri = value["uri"].as_str().unwrap_or("");

                if uri.starts_with("hm://pusher/v1/connections") {
                    connection = value["headers"]["Spotify-Connection-Id"]
                        .as_str()
                        .map(String::from)
                        .or_else(|| uri.strip_prefix("hm://pusher/v1/connections/").map(String::from));
                }
            }

            let sub = Arc::new(std::sync::Mutex::new(crate::SubscriptionState::new()));
            crate::jam_feed::register(&session, &sub, connection.as_deref().unwrap()).await;
            println!("{:>5}ms observer registered", start.elapsed().as_millis());

            let http = desktop_http_client().unwrap();
            let flip = |value: &'static str| {
                let http = http.clone();
                let access = access.clone();
                let client = client.clone();
                async move {
                    let reply = http
                        .put(format!("{HOST}/social-connect/v2/sessions/current/volume_control/{value}"))
                        .bearer_auth(&access)
                        .header("client-token", &client)
                        .header("Content-Length", "0")
                        .send()
                        .await
                        .unwrap();
                    reply.status()
                }
            };

            let reader = async {
                let deadline = Instant::now() + Duration::from_secs(8);

                while Instant::now() < deadline {
                    let next = tokio::time::timeout(Duration::from_millis(500), read.next()).await;
                    let Ok(Some(Ok(tokio_tungstenite::tungstenite::Message::Text(text)))) = next else {
                        continue;
                    };
                    let value: Value = serde_json::from_str(text.as_str()).unwrap_or(Value::Null);
                    let headers: Vec<String> = value["headers"]
                        .as_object()
                        .map(|o| o.keys().cloned().collect())
                        .unwrap_or_default();
                    println!(
                        "{:>5}ms push {} type={} headers={:?} payloads={}",
                        start.elapsed().as_millis(),
                        value["uri"].as_str().unwrap_or("-"),
                        value["type"],
                        headers,
                        value["payloads"].as_array().map(|a| a.len()).unwrap_or(0)
                    );
                    let payload = &value["payloads"][0];
                    let parsed = if payload.is_string() {
                        serde_json::from_str::<Value>(payload.as_str().unwrap()).unwrap_or(Value::Null)
                    } else {
                        payload.clone()
                    };
                    println!(
                        "        content-type={} payload_is_string={} keys={:?} session_keys={:?} reason={}",
                        value["headers"]["Content-Type"],
                        payload.is_string(),
                        keys(&parsed),
                        keys(&parsed["session"]),
                        parsed["reason"]
                    );
                }
            };

            let writer = async {
                tokio::time::sleep(Duration::from_millis(1500)).await;
                println!("{:>5}ms PUT DISABLED -> {}", start.elapsed().as_millis(), flip("DISABLED").await);
                tokio::time::sleep(Duration::from_millis(1500)).await;
                println!("{:>5}ms PUT ENABLED -> {}", start.elapsed().as_millis(), flip("ENABLED").await);
            };

            tokio::join!(reader, writer);
            let _ = sink.close().await;
        });
    }

}
