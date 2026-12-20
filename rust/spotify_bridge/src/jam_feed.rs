//! Spotify Connect queue state for the queue panel and Jams.
//!
//! The Web API queue has no "queued by", no split between songs people added
//! and the playing context, and pads short contexts by repeating them. The
//! Connect cluster has all of that. The bridge registers a hidden observer
//! device (as Spotify's own clients do) so the cluster is pushed over the
//! dealer, keeps the latest queue, and can send `set_queue` to clear it.
use super::{
    desktop_auth_tokens, desktop_http_client, run_on_worker, stations,
    write_c_buffer, SubscriptionState,
};
use base64::{engine::general_purpose::STANDARD, Engine};
use flate2::read::GzDecoder;
use librespot_core::Session;
use librespot_protocol::connect::{
    Capabilities, Cluster, ClusterUpdate, Device, DeviceInfo, MemberType, PutStateReason,
    PutStateRequest,
};
use librespot_protocol::devices::DeviceType;
use librespot_protocol::player::ProvidedTrack;
use protobuf::Message;
use reqwest::StatusCode;
use serde_json::{json, Map, Value};
use std::io::Read;
use std::os::raw::{c_char, c_int};
use std::panic::catch_unwind;
use std::sync::{
    atomic::{AtomicBool, Ordering},
    Arc, Mutex,
};

const HOST: &str = "https://spclient.wg.spotify.com";
const FAILED: &str = "Spotify couldn't clear the queue.";
const QUEUE_LIMIT: usize = 50;

static DIRTY: AtomicBool = AtomicBool::new(false);
// The newest session pushed over the dealer, already in the core's format.
static PUSHED: Mutex<Option<String>> = Mutex::new(None);
static OBSERVING: AtomicBool = AtomicBool::new(false);
static PLAYBACK_DIRTY: AtomicBool = AtomicBool::new(false);
static QUEUE_DIRTY: AtomicBool = AtomicBool::new(false);

#[derive(Default, PartialEq, Clone)]
pub(super) struct Queue {
    device: String,
    playing: String,
    running: bool,
    position_anchor: i64,
    volume: Option<u32>,
    options: (bool, bool, bool),
    revision: String,
    next: Vec<ProvidedTrack>,
    prev: Vec<ProvidedTrack>,
    observer: String,
}

fn playable(track: &ProvidedTrack) -> bool {
    track.uri.starts_with("spotify:track:") || track.uri.starts_with("spotify:episode:")
}

impl Queue {
    // Rows the Web API queue would show, in order: delimiters and ads have none.
    fn rows(&self) -> impl Iterator<Item = &ProvidedTrack> {
        self.next.iter().filter(|track| playable(track)).take(QUEUE_LIMIT)
    }

    // While playing, timestamp minus position is stable across progress updates.
    fn playback_changed(&self, other: &Self) -> bool {
        self.device != other.device
            || self.playing != other.playing
            || self.running != other.running
            || self.options != other.options
            || self.volume != other.volume
            || self.position_anchor.abs_diff(other.position_anchor) > 1500
    }

    // Keep revisions and history for set_queue, but only wake the UI for visible changes.
    fn same_rows(&self, other: &Self) -> bool {
        fn row(track: &ProvidedTrack) -> (&str, &str, Option<&String>) {
            (&track.uri, &track.provider, track.metadata.get("queued_by"))
        }

        self.device == other.device
            && self.playing == other.playing
            && self.rows().map(row).eq(other.rows().map(row))
    }

    pub(super) fn attribution(&self, device: &str) -> Value {
        if device.is_empty() || device != self.device || self.playing.is_empty() {
            return Value::Null;
        }

        let tracks: Vec<Value> = self
            .rows()
            .map(|track| {
                let user = track.metadata.get("queued_by").cloned().unwrap_or_default();
                json!([track.uri, user])
            })
            .collect();

        json!({"playing": self.playing, "tracks": tracks})
    }

    fn export(&self) -> Value {
        if self.playing.is_empty() {
            return json!({});
        }

        let rows: Vec<Value> = self
            .rows()
            .map(|track| {
                json!({
                    "uri": track.uri,
                    "queued": track.provider == "queue",
                    "by": track.metadata.get("queued_by").cloned().unwrap_or_default(),
                })
            })
            .collect();

        json!({"device": self.device, "playing": self.playing, "next": rows})
    }
}

fn decode(message: &Value) -> Option<Vec<u8>> {
    let mut bytes = STANDARD.decode(message["payloads"][0].as_str()?).ok()?;

    if message["headers"]["Transfer-Encoding"] == "gzip" {
        let mut decoded = Vec::new();
        GzDecoder::new(bytes.as_slice())
            .take(2 * 1024 * 1024)
            .read_to_end(&mut decoded)
            .ok()?;
        bytes = decoded;
    }

    Some(bytes)
}

fn from_cluster(cluster: Cluster) -> Option<Queue> {
    let player = cluster.player_state.into_option()?;

    let running = player.is_playing && !player.is_paused && !player.is_buffering;
    let position_anchor = if running {
        player.timestamp.saturating_sub(player.position_as_of_timestamp)
    } else {
        player.position_as_of_timestamp
    };
    let options = player.options.as_ref().map_or((false, false, false), |options| {
        (options.shuffling_context, options.repeating_context, options.repeating_track)
    });

    Some(Queue {
        running,
        position_anchor,
        options,
        volume: cluster.device.get(&cluster.active_device_id).map(|device| device.volume),
        device: cluster.active_device_id,
        playing: player.track.as_ref()?.uri.clone(),
        revision: player.queue_revision,
        next: player.next_tracks,
        prev: player.prev_tracks,
        observer: String::new(),
    })
}

fn queue(message: &Value) -> Option<Queue> {
    let bytes = decode(message)?;
    let cluster = ClusterUpdate::parse_from_bytes(&bytes).ok()?.cluster.into_option()?;
    from_cluster(cluster)
}

fn store(sub: &Arc<Mutex<SubscriptionState>>, mut next: Queue) {
    let callback = {
        let Ok(mut guard) = sub.lock() else {
            return;
        };

        next.observer = guard.jam_queue.observer.clone();

        // Registration alone does not mean this connection supplies usable state.
        let connected = guard.connection_id.is_some()
            && !next.observer.is_empty()
            && !OBSERVING.swap(true, Ordering::AcqRel);
        let changed = !guard.jam_queue.same_rows(&next);
        let playback = guard.jam_queue.playback_changed(&next);
        guard.jam_queue = next;

        if !changed && !playback && !connected {
            return;
        }

        if changed {
            QUEUE_DIRTY.store(true, Ordering::Release);
        }

        if playback || connected {
            PLAYBACK_DIRTY.store(true, Ordering::Release);
        }

        guard.notify
    };

    if let Some(notify) = callback {
        notify();
    }
}

// Pushed session changes arrive without the "hm://" prefix; accept both forms.
fn topic<'a>(uri: &'a str) -> &'a str {
    uri.strip_prefix("hm://").unwrap_or(uri)
}

fn pushed_session(message: &Value) -> Option<String> {
    let payload = &message["payloads"][0];
    let parsed = match payload.as_str() {
        Some(text) => serde_json::from_str::<Value>(text).ok()?,
        None => payload.clone(),
    };
    let reason = parsed["reason"].as_str().unwrap_or("");
    let session = &parsed["session"];

    // Leaving, being removed or an ended Jam all mean no session for this user.
    if matches!(reason, "YOU_LEFT" | "YOU_WERE_KICKED" | "SESSION_DELETED") || session["active"] == false {
        return Some("{}".into());
    }

    let mut result = super::jam::session_result(session)?;

    if let Some(link) = session["join_session_url"]
        .as_str()
        .filter(|s| s.starts_with("https://") && s.len() < 256 && !s.contains('\0'))
    {
        result["link"] = json!(link);
    }

    Some(result.to_string())
}

pub(super) fn update(sub: &Arc<Mutex<SubscriptionState>>, uri: &str, message: &Value) {
    let uri = topic(uri);

    if uri.starts_with("connect-state/v1/cluster") {
        if let Some(next) = queue(message) {
            store(sub, next);
        }

        return;
    }

    if !uri.starts_with("social-connect/v2/session_update") {
        return;
    }

    if let Some(session) = pushed_session(message) {
        if let Ok(mut pushed) = PUSHED.lock() {
            *pushed = Some(session);
        }
    }

    let callback = sub.lock().ok().and_then(|guard| guard.notify);
    DIRTY.store(true, Ordering::Release);

    if let Some(notify) = callback {
        notify();
    }
}

fn observer_id(session: &Session) -> String {
    // Spotify's web clients observe with a "hobs_" device that never appears in device lists.
    let id: String = session.device_id().chars().filter(|c| c.is_ascii_alphanumeric()).take(35).collect();
    format!("hobs_{id}")
}

fn observer_request(device: &str) -> Vec<u8> {
    let mut capabilities = Capabilities::new();
    capabilities.can_be_player = false;
    capabilities.hidden = true;
    capabilities.is_observable = true;
    capabilities.needs_full_player_state = true;
    capabilities.supports_gzip_pushes = true;

    let mut info = DeviceInfo::new();
    info.can_play = false;
    info.name = "Native Spotify".into();
    info.device_id = device.into();
    info.device_type = DeviceType::COMPUTER.into();
    info.capabilities = Some(capabilities).into();

    let mut entry = Device::new();
    entry.device_info = Some(info).into();

    let mut request = PutStateRequest::new();
    request.member_type = MemberType::CONNECT_STATE.into();
    request.put_state_reason = PutStateReason::NEW_DEVICE.into();
    request.device = Some(entry).into();
    request.write_to_bytes().unwrap_or_default()
}

/// Registers the hidden observer on this dealer connection. Spotify answers
/// with the current cluster and pushes every change after that.
pub(super) async fn register(session: &Session, sub: &Arc<Mutex<SubscriptionState>>, connection: &str) {
    let device = observer_id(session);

    let Ok(http) = desktop_http_client() else {
        return;
    };

    let Ok((access, client)) = desktop_auth_tokens(session).await else {
        return;
    };

    let reply = http
        .put(format!("{HOST}/connect-state/v1/devices/{device}"))
        .bearer_auth(&access)
        .header("client-token", &client)
        .header("X-Spotify-Connection-Id", connection)
        .header("Content-Type", "application/x-protobuf")
        .header("Accept", "application/x-protobuf")
        .body(observer_request(&device))
        .send()
        .await;

    let Ok(reply) = reply else {
        return;
    };

    if !reply.status().is_success() {
        return;
    }

    if let Ok(mut guard) = sub.lock() {
        if guard.connection_id.as_deref() != Some(connection) {
            return;
        }

        guard.jam_queue.observer = device;
    }

    let Ok(bytes) = reply.bytes().await else {
        return;
    };

    if let Some(next) = Cluster::parse_from_bytes(&bytes).ok().and_then(from_cluster) {
        store(sub, next);
    }
}

fn track_json(track: &ProvidedTrack) -> Value {
    let mut entry = Map::new();
    entry.insert("uri".into(), json!(track.uri));

    if !track.uid.is_empty() {
        entry.insert("uid".into(), json!(track.uid));
    }

    if !track.metadata.is_empty() {
        entry.insert("metadata".into(), json!(track.metadata));
    }

    if !track.provider.is_empty() {
        entry.insert("provider".into(), json!(track.provider));
    }

    Value::Object(entry)
}

/// The `set_queue` command Spotify's clients send for "Clear queue": the same
/// upcoming context without the songs people added.
fn clear_command(queue: &Queue) -> Option<Value> {
    if queue.revision.is_empty() || !queue.next.iter().any(|track| track.provider == "queue") {
        return None;
    }

    let next: Vec<Value> = queue
        .next
        .iter()
        .filter(|track| track.provider != "queue")
        .map(track_json)
        .collect();
    let prev: Vec<Value> = queue.prev.iter().map(track_json).collect();
    let id: String = (0..16).map(|_| format!("{:02x}", rand::random::<u8>())).collect();

    Some(json!({
        "command": {
            "endpoint": "set_queue",
            "next_tracks": next,
            "prev_tracks": prev,
            "queue_revision": queue.revision,
            "logging_params": {"command_id": id}
        }
    }))
}

async fn send_clear(session: Session, queue: Queue) -> Result<String, String> {
    let body = clear_command(&queue).ok_or("Nothing to clear.")?;

    if queue.observer.is_empty() || queue.device.is_empty() {
        return Err(FAILED.into());
    }

    let http = desktop_http_client().map_err(|_| FAILED)?;
    let (access, client) = desktop_auth_tokens(&session)
        .await
        .map_err(|_| "Reconnect Spotify in Settings.")?;
    let mut url = url::Url::parse(&format!("{HOST}/connect-state/v1/player/command/from")).map_err(|_| FAILED)?;
    url.path_segments_mut()
        .map_err(|_| FAILED)?
        .extend([queue.observer.as_str(), "to", queue.device.as_str()]);

    // Request errors can contain private URLs. Never pass them to the UI.
    let reply = http
        .post(url)
        .bearer_auth(&access)
        .header("client-token", &client)
        .json(&body)
        .send()
        .await
        .map_err(|_| FAILED)?;

    match reply.status() {
        status if status.is_success() => Ok("{}".into()),
        StatusCode::UNAUTHORIZED => Err("Reconnect Spotify in Settings.".into()),
        StatusCode::FORBIDDEN => Err("Spotify doesn't let this device change the queue.".into()),
        _ => Err(FAILED.into()),
    }
}

#[no_mangle]
pub extern "C" fn spotify_bridge_playback_dirty() -> i32 {
    i32::from(PLAYBACK_DIRTY.swap(false, Ordering::AcqRel))
}

pub(super) fn disconnected() {
    OBSERVING.store(false, Ordering::Release);
}

#[no_mangle]
pub extern "C" fn spotify_bridge_queue_live() -> i32 {
    i32::from(OBSERVING.load(Ordering::Acquire))
}

/// Takes the newest pushed session (1) or reports there is none (0).
#[no_mangle]
pub extern "C" fn spotify_bridge_jam_pushed(output: *mut c_char, capacity: usize) -> c_int {
    let taken = catch_unwind(|| PUSHED.lock().ok().and_then(|mut pushed| pushed.take()))
        .ok()
        .flatten();

    match taken {
        Some(text) if text.len() < capacity => {
            write_c_buffer(output, capacity, &text);
            1
        }
        _ => 0,
    }
}

#[no_mangle]
pub extern "C" fn spotify_bridge_jam_dirty() -> i32 {
    i32::from(DIRTY.swap(false, Ordering::AcqRel))
}

/// The latest Connect queue as JSON, or `{}` when none is known.
#[no_mangle]
pub extern "C" fn spotify_bridge_connect_queue(output: *mut c_char, capacity: usize) -> c_int {
    let text = catch_unwind(|| {
        let state = super::state().ok()?;
        let sub = state.lock().ok()?.sub.clone();

        // Reading the queue starts the dealer (and so the observer) if nothing else has.
        let started = sub.lock().ok()?.dealer_started;

        if !started {
            if let Ok((runtime, session)) = stations::connected_session(std::ptr::null_mut(), 0) {
                let dealer = sub.clone();
                runtime.spawn(async move {
                    super::ensure_dealer_started(&session, &dealer).await;
                });
            }
        }

        let guard = sub.lock().ok()?;
        Some(guard.jam_queue.export().to_string())
    })
    .ok()
    .flatten()
    .unwrap_or_else(|| "{}".into());

    if text.len() >= capacity {
        return -1;
    }

    write_c_buffer(output, capacity, &text);
    0
}

#[no_mangle]
pub extern "C" fn spotify_bridge_connect_queue_dirty() -> i32 {
    i32::from(QUEUE_DIRTY.swap(false, Ordering::AcqRel))
}

/// Removes every song people added, through Spotify Connect.
#[no_mangle]
pub extern "C" fn spotify_bridge_clear_queue(output: *mut c_char, capacity: usize) -> c_int {
    let result = catch_unwind(|| {
        let (runtime, session) = stations::connected_session(std::ptr::null_mut(), 0)
            .map_err(|_| "Connect Spotify in Settings.")?;
        let sub = super::state()?.lock().map_err(|_| FAILED)?.sub.clone();
        let queue = sub.lock().map_err(|_| FAILED)?.jam_queue.clone();
        run_on_worker(&runtime, send_clear(session, queue))
    });

    match result {
        Ok(Ok(_)) => 0,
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
    use librespot_protocol::player::PlayerState;

    fn track(uri: &str, provider: &str, by: &str) -> ProvidedTrack {
        let mut track = ProvidedTrack {
            uri: uri.into(),
            uid: format!("uid-{uri}"),
            provider: provider.into(),
            ..Default::default()
        };

        if !by.is_empty() {
            track.metadata.insert("queued_by".into(), by.into());
        }

        track
    }

    fn sample() -> Queue {
        let mut player = PlayerState::new();
        player.track = Some(track("spotify:track:now", "context", "")).into();
        player.queue_revision = "42".into();
        player.next_tracks = vec![
            track("spotify:track:a", "queue", "guest"),
            track("spotify:delimiter", "context", ""),
            track("spotify:track:b", "context", ""),
        ];
        player.prev_tracks = vec![track("spotify:track:old", "context", "")];

        let mut cluster = Cluster::new();
        cluster.active_device_id = "dev".into();
        cluster.player_state = Some(player).into();
        let mut queue = from_cluster(cluster).unwrap();
        queue.observer = "hobs_1".into();
        queue
    }

    #[test]
    fn progress_keeps_the_same_anchor_but_seek_and_pause_wake_playback() {
        let mut original = sample();
        original.running = true;
        original.position_anchor = 100_000;
        let mut next = original.clone();
        next.position_anchor += 10;
        assert!(!original.playback_changed(&next));
        next.position_anchor += 10_000;
        assert!(original.playback_changed(&next));
        next.position_anchor = original.position_anchor;
        next.running = false;
        assert!(original.playback_changed(&next));
        assert!(original.same_rows(&next));
    }

    #[test]
    fn queue_notifications_ignore_history_and_revision_only_changes() {
        let original = sample();
        let mut updated = original.clone();
        updated.revision = "43".into();
        updated.prev.clear();
        assert!(original.same_rows(&updated));

        updated.next[0].metadata.insert("queued_by".into(), "another".into());
        assert!(!original.same_rows(&updated));
        updated.next[0] = original.next[0].clone();
        updated.next.reverse();
        assert!(!original.same_rows(&updated));
    }

    #[test]
    fn cluster_updates_decode_and_attribute_rows() {
        let mut event = ClusterUpdate::new();
        let mut cluster = Cluster::new();
        let mut player = PlayerState::new();
        player.track = Some(track("spotify:track:now", "context", "")).into();
        player.next_tracks = vec![track("spotify:delimiter", "", ""), track("spotify:track:a", "queue", "guest")];
        cluster.active_device_id = "dev".into();
        cluster.player_state = Some(player).into();
        event.cluster = Some(cluster).into();

        let encoded = STANDARD.encode(event.write_to_bytes().unwrap());
        let data = queue(&json!({"payloads": [encoded]})).unwrap();
        assert!(data.attribution("other").is_null());
        assert_eq!(data.attribution("dev")["tracks"][0][1], "guest");
    }

    #[test]
    fn pushes_without_prefix_carry_the_session() {
        assert_eq!(topic("social-connect/v2/session_update"), "social-connect/v2/session_update");
        assert_eq!(topic("hm://connect-state/v1/cluster"), "connect-state/v1/cluster");

        let session = json!({"session_id": "s", "is_session_owner": true, "queue_only_mode": true,
            "participantVolumeControl": "DISABLED", "session_members": [],
            "join_session_url": "https://open.spotify.com/socialsession/x"});
        let pushed = pushed_session(&json!({"payloads": [{"reason": "VOLUME_CONTROL_PERMISSIONS_CHANGED", "session": session}]}))
            .unwrap();
        let value: Value = serde_json::from_str(&pushed).unwrap();
        assert_eq!(value["volume"], "DISABLED");
        assert_eq!(value["queue_only"], true);
        assert_eq!(value["link"], "https://open.spotify.com/socialsession/x");

        let ended = pushed_session(&json!({"payloads": [{"reason": "SESSION_DELETED", "session": {}}]}));
        assert_eq!(ended.as_deref(), Some("{}"));
    }

    #[test]
    fn export_marks_songs_people_added() {
        let exported = sample().export();
        assert_eq!(exported["next"][0]["queued"], true);
        assert_eq!(exported["next"][0]["by"], "guest");
        assert_eq!(exported["next"][1]["uri"], "spotify:track:b");
        assert_eq!(exported["next"][1]["queued"], false);
    }

    #[test]
    fn clearing_keeps_the_context_and_revision() {
        let command = clear_command(&sample()).unwrap();
        let next = command["command"]["next_tracks"].as_array().unwrap();
        assert_eq!(command["command"]["endpoint"], "set_queue");
        assert_eq!(command["command"]["queue_revision"], "42");
        assert!(next.iter().all(|entry| entry["provider"] != "queue"));
        assert_eq!(next.len(), 2);
        assert_eq!(command["command"]["prev_tracks"][0]["uid"], "uid-spotify:track:old");

        let mut nothing = sample();
        nothing.next.retain(|entry| entry.provider != "queue");
        assert!(clear_command(&nothing).is_none());
    }
}
