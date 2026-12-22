use std::collections::HashMap;
use std::ffi::{CStr, CString};
use std::os::raw::{c_char, c_int};
use std::panic::{catch_unwind, AssertUnwindSafe};
use std::path::PathBuf;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex, OnceLock};
use std::time::{Duration, Instant};

use base64::engine::general_purpose::URL_SAFE_NO_PAD;
use base64::Engine;
use chrono::DateTime;
use data_encoding::HEXUPPER_PERMISSIVE;
use futures_util::{stream, SinkExt, StreamExt};
use librespot_core::authentication::Credentials;
use librespot_core::config::SessionConfig;
use librespot_core::util::solve_hash_cash;
use librespot_core::version::{FALLBACK_USER_AGENT, SPOTIFY_SEMANTIC_VERSION};
use librespot_core::{Session, SpotifyId};
use librespot_protocol::authentication::AuthenticationType;
use librespot_protocol::client_info::ClientInfo;
use librespot_protocol::clienttoken_http::{
    ChallengeAnswer, ChallengeType, ClientTokenRequest, ClientTokenRequestType,
    ClientTokenResponse, ClientTokenResponseType,
};
use librespot_protocol::credentials::StoredCredential;
use librespot_protocol::hashcash::HashcashSolution;
use librespot_protocol::login5::login_request::Login_method;
use librespot_protocol::login5::login_response::Response as Login5Response;
use librespot_protocol::login5::{ChallengeSolution, LoginError, LoginRequest, LoginResponse};
use librespot_protocol::metadata::Track;
use librespot_protocol::playlist4_external::SelectedListContent;
use protobuf::well_known_types::duration::Duration as ProtoDuration;
use protobuf::{Enum, Message, MessageField};
use rand::RngCore;
use serde_json::{json, Value};
use sha2::{Digest, Sha256};
use tokio::io::{AsyncReadExt, AsyncWriteExt};
use tokio::net::TcpListener;
use tokio::runtime::{Builder, Runtime};
use tokio::sync::Notify;
use tokio_tungstenite::tungstenite::Message as WsMessage;
use url::Url;

mod credits;
mod jam;
mod jam_feed;
mod message_previews;
mod message_wire;
mod messages;
mod playlist_mosaic;
mod playlists;
mod profile;
mod profile_top;
mod profile_cache;
mod search;
mod stations;
mod tracks;

use profile_cache::ProfileMeta;

const OAUTH_CLIENT_ID: &str = "65b708073fc0480ea92a077233ca87bd";
const OAUTH_REDIRECT_URI: &str = "http://127.0.0.1:8898/login";
const OAUTH_LISTEN_ADDR: &str = "127.0.0.1:8898";
#[cfg(target_os = "android")]
const OAUTH_SUCCESS_HTML: &str = "<!doctype html><html><head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width,initial-scale=1\"><meta http-equiv=\"refresh\" content=\"0;url=nativespotify://auth-complete\"><title>Native Spotify</title><style>body{margin:0;min-height:100vh;display:grid;place-items:center;background:#121118;color:#e2e1e7;font-family:system-ui,-apple-system,Segoe UI,sans-serif;text-align:center}.card{padding:32px 28px;border-radius:16px;background:#18161e;border:1px solid #322f3b;max-width:340px;margin:16px}h1{margin:0 0 8px;font-size:20px;font-weight:700}p{margin:0 0 20px;color:#9a96a6;font-size:14px}.dot{width:40px;height:40px;border-radius:50%;background:#ae8cf2;color:#121118;display:inline-grid;place-items:center;font-weight:700;font-size:20px;margin-bottom:16px}.btn{display:inline-block;padding:12px 24px;border-radius:999px;background:#ae8cf2;color:#121118;font-weight:700;font-size:14px;text-decoration:none}</style></head><body><div class=\"card\"><div class=\"dot\">&#10003;</div><h1>Listening activity connected</h1><p>Returning to Native Spotify...</p><a class=\"btn\" href=\"nativespotify://auth-complete\">Open Native Spotify</a></div><script>window.location.replace(\"nativespotify://auth-complete\");</script></body></html>";
#[cfg(not(target_os = "android"))]
const OAUTH_SUCCESS_HTML: &str = "<!doctype html><html><head><meta charset=\"utf-8\"><title>Native Spotify</title><style>body{margin:0;min-height:100vh;display:grid;place-items:center;background:#121118;color:#e2e1e7;font-family:system-ui,-apple-system,Segoe UI,sans-serif;text-align:center}.card{padding:32px 40px;border-radius:16px;background:#18161e;border:1px solid #322f3b;max-width:420px}h1{margin:0 0 8px;font-size:20px;font-weight:700}p{margin:0;color:#9a96a6;font-size:14px}.dot{width:40px;height:40px;border-radius:50%;background:#ae8cf2;color:#121118;display:inline-grid;place-items:center;font-weight:700;font-size:20px;margin-bottom:16px}</style></head><body><div class=\"card\"><div class=\"dot\">&#10003;</div><h1>Listening activity connected</h1><p>You can close this tab and return to Native Spotify.</p></div></body></html>";
const OAUTH_CANCEL_HTML: &str = "<!doctype html><html><head><meta charset=\"utf-8\"><title>Native Spotify</title><style>body{margin:0;min-height:100vh;display:grid;place-items:center;background:#121118;color:#e2e1e7;font-family:system-ui,-apple-system,Segoe UI,sans-serif;text-align:center}.card{padding:32px 40px;border-radius:16px;background:#18161e;border:1px solid #322f3b;max-width:420px}h1{margin:0 0 8px;font-size:20px;font-weight:700}p{margin:0;color:#9a96a6;font-size:14px}</style></head><body><div class=\"card\"><h1>Sign-in not completed</h1><p>Authorization was cancelled or invalid. You can close this tab and return to Native Spotify.</p></div></body></html>";
const FEED_URL: &str = "https://spclient.wg.spotify.com/listening-activity/v1/feed";
const SUBSCRIBE_URL: &str = "https://spclient.wg.spotify.com/listening-activity/v1/subscribe";
const UNSUBSCRIBE_URL: &str = "https://spclient.wg.spotify.com/listening-activity/v1/unsubscribe";
const RESOLVE_CONCURRENCY: usize = 8;

type NotifyCallback = extern "C" fn();
type OpenUrlCallback = extern "C" fn(*const c_char);

#[derive(Clone, Debug)]
struct TrackMeta {
    name: String,
    artist: String,
    artist_id: String,
    album: String,
    album_id: String,
    image_url: String,
}

struct MetaCache {
    profiles: HashMap<String, ProfileMeta>,
    tracks: HashMap<String, TrackMeta>,
    playlists: HashMap<String, String>,
    following_loaded: bool,
    disk_owner: Option<String>,
}

impl MetaCache {
    fn new() -> Self {
        Self {
            profiles: HashMap::new(),
            tracks: HashMap::new(),
            playlists: HashMap::new(),
            following_loaded: false,
            disk_owner: None,
        }
    }
}

struct SubscriptionState {
    jam_queue: jam_feed::Queue,
    dealer_started: bool,
    connection_id: Option<String>,
    subscribed_users: Vec<String>,
    notify: Option<NotifyCallback>,
    dirty: AtomicBool,
    syncing: bool,
    generation: u64,
}

impl SubscriptionState {
    fn new() -> Self {
        Self {
            jam_queue: jam_feed::Queue::default(),
            dealer_started: false,
            connection_id: None,
            subscribed_users: Vec::new(),
            notify: None,
            dirty: AtomicBool::new(false),
            syncing: false,
            generation: 0,
        }
    }
}

struct BridgeState {
    runtime: Arc<Runtime>,
    session: Option<Session>,
    meta: Arc<Mutex<MetaCache>>,
    sub: Arc<Mutex<SubscriptionState>>,
}

static STATE: OnceLock<Mutex<BridgeState>> = OnceLock::new();
static CONNECTED: AtomicBool = AtomicBool::new(false);
static DIRTY: AtomicBool = AtomicBool::new(false);
static LOGIN_CANCELLED: AtomicBool = AtomicBool::new(false);
static LOGIN_NOTIFY: OnceLock<Arc<Notify>> = OnceLock::new();
static OPEN_URL_CB: Mutex<Option<OpenUrlCallback>> = Mutex::new(None);
static PROFILE_DIR: Mutex<Option<PathBuf>> = Mutex::new(None);
static HTTP_CLIENT: OnceLock<reqwest::Client> = OnceLock::new();

fn open_browser_url(url: &str) -> Result<(), String> {
    let cb = OPEN_URL_CB.lock().ok().and_then(|g| *g);

    if let Some(func) = cb {
        let c_url = CString::new(url).map_err(|_| "Invalid authorize URL".to_string())?;
        func(c_url.as_ptr());
        return Ok(());
    }

    Err("No browser launcher configured".to_string())
}

fn login_notify() -> Arc<Notify> {
    LOGIN_NOTIFY.get_or_init(|| Arc::new(Notify::new())).clone()
}

fn state() -> Result<&'static Mutex<BridgeState>, String> {
    if let Some(existing) = STATE.get() {
        return Ok(existing);
    }

    let runtime = Builder::new_multi_thread()
        .enable_all()
        .thread_stack_size(4 * 1024 * 1024)
        .worker_threads(2)
        .build()
        .map_err(|err| format!("Failed to start Tokio runtime: {err}"))?;

    let _ = STATE.set(Mutex::new(BridgeState {
        runtime: Arc::new(runtime),
        session: None,
        meta: Arc::new(Mutex::new(MetaCache::new())),
        sub: Arc::new(Mutex::new(SubscriptionState::new())),
    }));

    STATE
        .get()
        .ok_or_else(|| "Failed to initialize Spotify bridge state".to_string())
}

fn cstr_to_string(ptr: *const c_char) -> Option<String> {
    if ptr.is_null() {
        return None;
    }

    let raw = unsafe { CStr::from_ptr(ptr) };
    raw.to_str().ok().map(|s| s.to_string())
}

fn write_c_buffer(out: *mut c_char, capacity: usize, text: &str) -> c_int {
    if out.is_null() || capacity == 0 {
        return -1;
    }

    let clean = text.replace('\0', " ");
    let bytes = clean.as_bytes();
    let copy_len = bytes.len().min(capacity - 1);

    unsafe {
        std::ptr::copy_nonoverlapping(bytes.as_ptr(), out as *mut u8, copy_len);
        *out.add(copy_len) = 0;
    }

    copy_len as c_int
}

fn format_panic_payload(payload: Box<dyn std::any::Any + Send>) -> String {
    if let Some(s) = payload.downcast_ref::<&str>() {
        return format!("Internal error: {s}");
    }

    if let Some(s) = payload.downcast_ref::<String>() {
        return format!("Internal error: {s}");
    }

    "Internal error in Listening Activity bridge".to_string()
}

fn run_on_worker<F, T>(runtime: &Runtime, fut: F) -> Result<T, String>
where
    F: std::future::Future<Output = Result<T, String>> + Send + 'static,
    T: Send + 'static,
{
    let handle = runtime.spawn(fut);
    match runtime.block_on(handle) {
        Ok(result) => result,
        Err(join_err) => {
            if join_err.is_panic() {
                Err(format_panic_payload(join_err.into_panic()))
            } else {
                Err(format!("Listening Activity task cancelled: {join_err}"))
            }
        }
    }
}

fn bytes_to_hex(bytes: &[u8]) -> String {
    let mut out = String::with_capacity(bytes.len() * 2);
    for b in bytes {
        use std::fmt::Write;
        let _ = write!(out, "{b:02x}");
    }
    out
}

fn gid_to_base62(gid: &[u8]) -> String {
    if gid.is_empty() {
        return String::new();
    }

    SpotifyId::from_raw(gid)
        .ok()
        .and_then(|id| id.to_base62().ok())
        .unwrap_or_default()
}

fn parse_iso_timestamp_ms(val: Option<&Value>) -> u64 {
    let Some(v) = val else {
        return 0;
    };

    if let Some(n) = v.as_u64() {
        return n;
    }

    if let Some(s) = v.as_str() {
        if let Ok(dt) = DateTime::parse_from_rfc3339(s) {
            return dt.timestamp_millis().max(0) as u64;
        }
    }

    0
}

struct TokenCache {
    client_token: Option<(String, Instant)>,
    access_token: Option<(String, Instant)>,
}

impl TokenCache {
    fn new() -> Self {
        Self {
            client_token: None,
            access_token: None,
        }
    }
}

static TOKEN_CACHE: OnceLock<Mutex<TokenCache>> = OnceLock::new();

fn token_cache() -> &'static Mutex<TokenCache> {
    TOKEN_CACHE.get_or_init(|| Mutex::new(TokenCache::new()))
}

fn clear_token_cache() {
    if let Ok(mut guard) = token_cache().lock() {
        *guard = TokenCache::new();
    }
}

// NOTE: One shared client so requests reuse pooled keep-alive connections instead of
// paying DNS, TCP and TLS setup on every call. reqwest::Client clones share the pool.
fn desktop_http_client() -> Result<reqwest::Client, String> {
    if let Some(client) = HTTP_CLIENT.get() {
        return Ok(client.clone());
    }

    let client = reqwest::Client::builder()
        .user_agent(FALLBACK_USER_AGENT)
        .timeout(Duration::from_secs(15))
        .build()
        .map_err(|err| format!("Failed to initialize HTTP client: {err}"))?;

    Ok(HTTP_CLIENT.get_or_init(|| client).clone())
}

async fn desktop_client_token(session: &Session) -> Result<String, String> {
    if let Ok(guard) = token_cache().lock() {
        if let Some((tok, exp)) = &guard.client_token {
            if Instant::now() < *exp {
                return Ok(tok.clone());
            }
        }
    }

    let http = desktop_http_client()?;
    let mut request = ClientTokenRequest::new();
    request.request_type = ClientTokenRequestType::REQUEST_CLIENT_DATA_REQUEST.into();

    let client_data = request.mut_client_data();
    client_data.client_version = SPOTIFY_SEMANTIC_VERSION.to_string();
    client_data.client_id = OAUTH_CLIENT_ID.to_string();

    let connectivity_data = client_data.mut_connectivity_sdk_data();
    connectivity_data.device_id = session.device_id().to_string();

    let linux_data = connectivity_data
        .platform_specific_data
        .mut_or_insert_default()
        .mut_desktop_linux();
    linux_data.system_name = "Linux".to_string();
    linux_data.system_release = "6.0".to_string();
    linux_data.system_version = "0".to_string();
    linux_data.hardware = "x86_64".to_string();

    let mut body = request
        .write_to_bytes()
        .map_err(|err| format!("Failed to encode client token request: {err}"))?;

    for _ in 0..3 {
        let resp = http
            .post("https://clienttoken.spotify.com/v1/clienttoken")
            .header("Accept", "application/x-protobuf")
            .header("Content-Type", "application/x-protobuf")
            .body(body.clone())
            .send()
            .await
            .map_err(|err| format!("Client token request failed: {err}"))?;

        if !resp.status().is_success() {
            return Err(format!("Client token rejected ({})", resp.status()));
        }

        let bytes = resp
            .bytes()
            .await
            .map_err(|err| format!("Client token read failed: {err}"))?;

        let msg = ClientTokenResponse::parse_from_bytes(&bytes)
            .map_err(|err| format!("Invalid client token response: {err}"))?;

        match ClientTokenResponseType::from_i32(msg.response_type.value()) {
            Some(ClientTokenResponseType::RESPONSE_GRANTED_TOKEN_RESPONSE) => {
                let granted = msg.granted_token();
                let tok = granted.token.clone();
                let ttl = granted.refresh_after_seconds.max(60) as u64;
                if let Ok(mut guard) = token_cache().lock() {
                    guard.client_token =
                        Some((tok.clone(), Instant::now() + Duration::from_secs(ttl)));
                }
                return Ok(tok);
            }
            Some(ClientTokenResponseType::RESPONSE_CHALLENGES_RESPONSE) => {
                let challenges = msg.challenges();
                let Some(challenge) = challenges.challenges.first() else {
                    return Err("Empty client token challenge".to_string());
                };
                let hc = challenge.evaluate_hashcash_parameters();
                let prefix = HEXUPPER_PERMISSIVE
                    .decode(hc.prefix.as_bytes())
                    .map_err(|err| format!("Invalid hashcash prefix: {err}"))?;
                let mut suffix = [0u8; 16];
                solve_hash_cash(&[], &prefix, hc.length, &mut suffix)
                    .map_err(|err| format!("Hashcash solve failed: {err}"))?;

                let mut answer_msg = ClientTokenRequest::new();
                answer_msg.request_type =
                    ClientTokenRequestType::REQUEST_CHALLENGE_ANSWERS_REQUEST.into();
                let answers = answer_msg.mut_challenge_answers();
                answers.state = challenges.state.clone();
                let mut ans = ChallengeAnswer::new();
                ans.ChallengeType = ChallengeType::CHALLENGE_HASH_CASH.into();
                ans.mut_hash_cash().suffix = HEXUPPER_PERMISSIVE.encode(&suffix);
                answers.answers.push(ans);

                body = answer_msg
                    .write_to_bytes()
                    .map_err(|err| format!("Failed to encode challenge answer: {err}"))?;
            }
            _ => {
                return Err("Unexpected client token response".to_string());
            }
        }
    }

    Err("Failed to obtain client token after retries".to_string())
}

async fn desktop_auth_tokens(session: &Session) -> Result<(String, String), String> {
    let ct = desktop_client_token(session).await?;

    if let Ok(guard) = token_cache().lock() {
        if let Some((tok, exp)) = &guard.access_token {
            if Instant::now() < *exp {
                return Ok((tok.clone(), ct));
            }
        }
    }

    let auth_data = session.auth_data();
    if auth_data.is_empty() {
        return Err("No stored Spotify session credentials".to_string());
    }

    let http = desktop_http_client()?;
    let mut login_request = LoginRequest {
        client_info: MessageField::some(ClientInfo {
            client_id: OAUTH_CLIENT_ID.to_string(),
            device_id: session.device_id().to_string(),
            special_fields: Default::default(),
        }),
        login_method: Some(Login_method::StoredCredential(StoredCredential {
            username: session.username(),
            data: auth_data,
            ..Default::default()
        })),
        ..Default::default()
    };

    for _ in 0..3 {
        let body = login_request
            .write_to_bytes()
            .map_err(|err| format!("Failed to encode login5 request: {err}"))?;

        let resp = http
            .post("https://login5.spotify.com/v3/login")
            .header("Accept", "application/x-protobuf")
            .header("Content-Type", "application/x-protobuf")
            .header("client-token", &ct)
            .body(body)
            .send()
            .await
            .map_err(|err| format!("Login5 request failed: {err}"))?;

        if !resp.status().is_success() {
            return Err(format!("Login5 rejected ({})", resp.status()));
        }

        let bytes = resp
            .bytes()
            .await
            .map_err(|err| format!("Login5 read failed: {err}"))?;

        let msg = LoginResponse::parse_from_bytes(&bytes)
            .map_err(|err| format!("Invalid login5 response: {err}"))?;

        if let Some(Login5Response::Ok(ok)) = msg.response {
            let tok = ok.access_token;
            let ttl = ok.access_token_expires_in.saturating_sub(60).max(60) as u64;
            if let Ok(mut guard) = token_cache().lock() {
                guard.access_token =
                    Some((tok.clone(), Instant::now() + Duration::from_secs(ttl)));
            }
            return Ok((tok, ct));
        }

        if msg.has_error() {
            match msg.error() {
                LoginError::TIMEOUT | LoginError::TOO_MANY_ATTEMPTS => {
                    tokio::time::sleep(Duration::from_secs(2)).await;
                    continue;
                }
                other => return Err(format!("Spotify auth rejected: {other:?}")),
            }
        }

        if msg.has_challenges() {
            for challenge in &msg.challenges().challenges {
                if !challenge.has_hashcash() {
                    continue;
                }
                let hc = challenge.hashcash();
                let mut suffix = [0u8; 16];
                let duration = solve_hash_cash(&msg.login_context, &hc.prefix, hc.length, &mut suffix)
                    .map_err(|err| format!("Login5 hashcash failed: {err}"))?;

                let mut sol = ChallengeSolution::new();
                sol.set_hashcash(HashcashSolution {
                    suffix: suffix.to_vec(),
                    duration: MessageField::some(ProtoDuration {
                        seconds: duration.as_secs() as i64,
                        nanos: duration.subsec_nanos() as i32,
                        ..Default::default()
                    }),
                    ..Default::default()
                });
                login_request
                    .challenge_solutions
                    .mut_or_insert_default()
                    .solutions
                    .push(sol);
            }
            login_request.login_context = msg.login_context;
        }
    }

    Err("Failed to obtain Spotify auth token".to_string())
}

async fn post_spclient_json(session: &Session, url: &str, body: &[u8]) -> Result<Vec<u8>, String> {
    let (access_token, client_token) = desktop_auth_tokens(session).await?;
    let http = desktop_http_client()?;

    let resp = http
        .post(url)
        .header("Accept", "application/json")
        .header("Content-Type", "application/json")
        .header("Authorization", format!("Bearer {access_token}"))
        .header("client-token", &client_token)
        .body(body.to_vec())
        .send()
        .await
        .map_err(|err| format!("Request failed: {err}"))?;

    if !resp.status().is_success() {
        return Err(format!("Spotify returned {}", resp.status()));
    }

    resp.bytes()
        .await
        .map(|b| b.to_vec())
        .map_err(|err| format!("Failed to read response: {err}"))
}

fn http_status_error(resp: &reqwest::Response) -> String {
    let status = resp.status();

    if status.as_u16() == 429 {
        if let Some(seconds) = resp
            .headers()
            .get(reqwest::header::RETRY_AFTER)
            .and_then(|value| value.to_str().ok())
            .and_then(|value| value.trim().parse::<u64>().ok())
        {
            return format!("Spotify returned 429 retry after {seconds}s");
        }
    }

    format!("Spotify returned {status}")
}

async fn get_spclient(session: &Session, path: &str, accept: &str) -> Result<Vec<u8>, String> {
    let (access_token, client_token) = desktop_auth_tokens(session).await?;
    let http = desktop_http_client()?;
    let url = format!("https://spclient.wg.spotify.com{path}");

    let resp = http
        .get(&url)
        .header("Accept", accept)
        .header("Authorization", format!("Bearer {access_token}"))
        .header("client-token", &client_token)
        .send()
        .await
        .map_err(|err| format!("Request failed: {err}"))?;

    if !resp.status().is_success() {
        return Err(http_status_error(&resp));
    }

    resp.bytes()
        .await
        .map(|b| b.to_vec())
        .map_err(|err| format!("Failed to read response: {err}"))
}

// NOTE: Playlist changes are sent once, never retried: a change is not idempotent, and resent
// after the server applied it but its answer got lost, an add would land twice. The desktop
// client declares this content type although the body is protobuf.
async fn post_spclient_protobuf(
    session: &Session,
    path: &str,
    body: &[u8],
) -> Result<Vec<u8>, String> {
    let (access_token, client_token) = desktop_auth_tokens(session).await?;
    let http = desktop_http_client()?;
    let url = format!("https://spclient.wg.spotify.com{path}");

    let resp = http
        .post(&url)
        .header("Accept", "application/x-protobuf")
        .header("Content-Type", "application/x-www-form-urlencoded")
        .header("Authorization", format!("Bearer {access_token}"))
        .header("client-token", &client_token)
        .body(body.to_vec())
        .send()
        .await
        .map_err(|err| format!("Request failed: {err}"))?;

    if !resp.status().is_success() {
        return Err(http_status_error(&resp));
    }

    resp.bytes()
        .await
        .map(|b| b.to_vec())
        .map_err(|err| format!("Failed to read response: {err}"))
}

fn build_subscriptions_body(usernames: &[String], connection_id: &str) -> Vec<u8> {
    let list: Vec<Value> = usernames
        .iter()
        .map(|u| {
            json!({
                "username": u,
                "pusher": { "connectionId": connection_id }
            })
        })
        .collect();

    json!({ "subscriptions": list }).to_string().into_bytes()
}

async fn resolve_dealer_host() -> Result<String, String> {
    let http = desktop_http_client()?;
    let resp = http
        .get("https://apresolve.spotify.com/?type=dealer")
        .send()
        .await
        .map_err(|err| format!("Dealer resolve failed: {err}"))?;

    let val: Value = resp
        .json()
        .await
        .map_err(|err| format!("Invalid dealer JSON: {err}"))?;

    val.get("dealer")
        .and_then(|v| v.as_array())
        .and_then(|arr| arr.first())
        .and_then(|v| v.as_str())
        .map(|s| s.to_string())
        .ok_or_else(|| "No dealer host returned".to_string())
}

async fn ensure_dealer_started(session: &Session, sub_state: &Arc<Mutex<SubscriptionState>>) {
    {
        let Ok(mut guard) = sub_state.lock() else {
            return;
        };

        if guard.dealer_started {
            return;
        }

        guard.dealer_started = true;
    }

    let Ok((access_token, _)) = desktop_auth_tokens(session).await else {
        if let Ok(mut guard) = sub_state.lock() {
            guard.dealer_started = false;
        }
        return;
    };

    let Ok(dealer_host) = resolve_dealer_host().await else {
        if let Ok(mut guard) = sub_state.lock() {
            guard.dealer_started = false;
        }
        return;
    };

    let ws_url = format!("wss://{dealer_host}/?access_token={access_token}");
    let Ok((ws_stream, _)) = tokio_tungstenite::connect_async(&ws_url).await else {
        if let Ok(mut guard) = sub_state.lock() {
            guard.dealer_started = false;
        }
        return;
    };

    let (mut ws_sink, mut ws_read) = ws_stream.split();
    let (conn_tx, conn_rx) = tokio::sync::oneshot::channel::<String>();
    let sub_arc = sub_state.clone();

    tokio::spawn(async move {
        let mut conn_tx = Some(conn_tx);
        let mut last_frame = tokio::time::Instant::now();
        let mut ping_interval = tokio::time::interval(Duration::from_secs(30));
        ping_interval.tick().await;

        loop {
            tokio::select! {
                _ = ping_interval.tick() => {
                    if last_frame.elapsed() >= Duration::from_secs(90) {
                        break;
                    }

                    if ws_sink.send(WsMessage::Text(r#"{"type":"ping"}"#.into())).await.is_err() {
                        break;
                    }
                }
                msg = ws_read.next() => {
                    let Some(Ok(frame)) = msg else {
                        break;
                    };

                    last_frame = tokio::time::Instant::now();
                    if let WsMessage::Text(text) = frame {
                        if let Ok(val) = serde_json::from_str::<Value>(text.as_str()) {
                            let uri = val.get("uri").and_then(|v| v.as_str()).unwrap_or("");
                            jam_feed::update(&sub_arc, uri, &val);
                            if uri.starts_with("hm://pusher/v1/connections") {
                                let cid = val
                                    .get("headers")
                                    .and_then(|h| h.get("Spotify-Connection-Id").or_else(|| h.get("spotify-connection-id")))
                                    .and_then(|v| v.as_str())
                                    .map(|s| s.to_string())
                                    .or_else(|| uri.strip_prefix("hm://pusher/v1/connections/").map(|s| s.to_string()));

                                if let Some(id) = cid {
                                    if let Ok(mut guard) = sub_arc.lock() {
                                        guard.connection_id = Some(id.clone());
                                    }
                                    if let Some(tx) = conn_tx.take() {
                                        let _ = tx.send(id);
                                    }
                                }
                            } else if uri.starts_with("hm://presence2/user/") || uri.starts_with("hm://listening-activity/") {
                                DIRTY.store(true, Ordering::Release);
                                let cb = if let Ok(guard) = sub_arc.lock() {
                                    guard.dirty.store(true, Ordering::Release);
                                    guard.notify
                                } else {
                                    None
                                };
                                if let Some(func) = cb {
                                    func();
                                }
                            }
                        }
                    }
                }
            }
        }

        let notify = sub_arc.lock().ok().and_then(|mut guard| {
            guard.dealer_started = false;
            guard.connection_id = None;
            guard.jam_queue = Default::default();
            jam_feed::disconnected();
            guard.notify
        });

        if let Some(notify) = notify {
            notify();
        }
    });

    // Each new dealer connection needs its own observer registration for Connect queue pushes.
    if let Ok(Ok(connection)) = tokio::time::timeout(Duration::from_secs(5), conn_rx).await {
        jam_feed::register(session, sub_state, &connection).await;
    }
}

fn subscription_generation(sub_state: &Arc<Mutex<SubscriptionState>>) -> Option<u64> {
    sub_state.lock().ok().map(|guard| guard.generation)
}

async fn sync_subscriptions(
    session: &Session,
    sub_state: &Arc<Mutex<SubscriptionState>>,
    usernames: Vec<String>,
    generation: u64,
) {
    ensure_dealer_started(session, sub_state).await;

    let (conn_id, prev_users, current) = match sub_state.lock() {
        Ok(guard) => (guard.connection_id.clone(), guard.subscribed_users.clone(), guard.generation),
        Err(_) => return,
    };

    let Some(cid) = conn_id else {
        return;
    };

    // NOTE: An unsubscribe or logout since this sync started means the panel closed; stay quiet.
    if current != generation {
        return;
    }

    if usernames.is_empty() || usernames == prev_users {
        return;
    }

    if !prev_users.is_empty() {
        let unsub_body = build_subscriptions_body(&prev_users, &cid);
        let _ = post_spclient_json(session, UNSUBSCRIBE_URL, &unsub_body).await;
    }

    let sub_body = build_subscriptions_body(&usernames, &cid);

    if post_spclient_json(session, SUBSCRIBE_URL, &sub_body).await.is_err() {
        return;
    }

    if subscription_generation(sub_state) != Some(generation) {
        let _ = post_spclient_json(session, UNSUBSCRIBE_URL, &sub_body).await;
        return;
    }

    if let Ok(mut guard) = sub_state.lock() {
        guard.subscribed_users = usernames;
    }
}

/// Subscribes to live updates in the background so the feed result is not held up by the
/// dealer websocket handshake. At most one sync runs at a time.
fn spawn_subscription_sync(session: &Session, sub_state: &Arc<Mutex<SubscriptionState>>, usernames: Vec<String>) {
    let generation = match sub_state.lock() {
        Ok(mut guard) => {
            if guard.syncing {
                return;
            }

            guard.syncing = true;
            guard.generation
        }
        Err(_) => return,
    };

    let session = session.clone();
    let sub_state = sub_state.clone();

    tokio::spawn(async move {
        sync_subscriptions(&session, &sub_state, usernames, generation).await;

        if let Ok(mut guard) = sub_state.lock() {
            guard.syncing = false;
        }
    });
}

async fn unsubscribe_active(session: &Session, sub_state: &Arc<Mutex<SubscriptionState>>) {
    let (conn_id, prev_users) = match sub_state.lock() {
        Ok(mut guard) => {
            guard.generation += 1;
            let users = std::mem::take(&mut guard.subscribed_users);
            (guard.connection_id.clone(), users)
        }
        Err(_) => return,
    };

    let Some(cid) = conn_id else {
        return;
    };

    if prev_users.is_empty() {
        return;
    }

    let unsub_body = build_subscriptions_body(&prev_users, &cid);
    let _ = post_spclient_json(session, UNSUBSCRIBE_URL, &unsub_body).await;
}

fn profile_dir() -> Option<PathBuf> {
    PROFILE_DIR.lock().ok().and_then(|guard| guard.clone())
}

/// Loads the on-disk profile cache once per bridge account, keeping any fresher entry
/// already in memory.
fn load_disk_profiles(session: &Session, meta: &Arc<Mutex<MetaCache>>) {
    let owner = session.username();

    if owner.is_empty() {
        return;
    }

    let already_loaded = meta
        .lock()
        .map(|guard| guard.disk_owner.as_deref() == Some(owner.as_str()))
        .unwrap_or(true);

    if already_loaded {
        return;
    }

    let stored = match profile_dir() {
        Some(dir) => profile_cache::load(&dir, &owner),
        None => HashMap::new(),
    };

    if let Ok(mut guard) = meta.lock() {
        for (uri, entry) in stored {
            let keep_existing = guard
                .profiles
                .get(&uri)
                .is_some_and(|existing| existing.fetched_at >= entry.fetched_at);

            if !keep_existing {
                guard.profiles.insert(uri, entry);
            }
        }

        guard.disk_owner = Some(owner);
    }
}

fn save_disk_profiles(session: &Session, meta: &Arc<Mutex<MetaCache>>) {
    let Some(dir) = profile_dir() else {
        return;
    };

    let owner = session.username();

    let snapshot: HashMap<String, ProfileMeta> = match meta.lock() {
        Ok(guard) => guard
            .profiles
            .iter()
            .filter(|(_, entry)| entry.fetched_at > 0)
            .map(|(uri, entry)| (uri.clone(), entry.clone()))
            .collect(),
        Err(_) => return,
    };

    let _ = profile_cache::save(&dir, &snapshot, &owner);
}

fn cached_profile(meta: &Arc<Mutex<MetaCache>>, user_uri: &str, now: u64) -> Option<ProfileMeta> {
    let guard = meta.lock().ok()?;
    let found = guard.profiles.get(user_uri)?;

    if found.fresh(now) {
        return Some(found.clone());
    }

    None
}

async fn ensure_following_profiles(session: &Session, meta: &Arc<Mutex<MetaCache>>) {
    let already_loaded = meta.lock().map(|g| g.following_loaded).unwrap_or(false);
    if already_loaded {
        return;
    }

    let username = session.username();
    if username.is_empty() {
        return;
    }

    let ep = format!("/user-profile-view/v3/profile/{username}/following?market=from_token");
    if let Ok(bytes) = get_spclient(session, &ep, "application/json").await {
        if let Ok(val) = serde_json::from_slice::<Value>(&bytes) {
            if let Some(profiles) = val.get("profiles").and_then(|p| p.as_array()) {
                let now = profile_cache::now_secs();

                if let Ok(mut guard) = meta.lock() {
                    for p in profiles {
                        let Some(uri) = p.get("uri").and_then(|v| v.as_str()) else {
                            continue;
                        };
                        let fallback = uri.strip_prefix("spotify:user:").unwrap_or(uri);
                        let name = p
                            .get("name")
                            .and_then(|v| v.as_str())
                            .unwrap_or(fallback)
                            .to_string();
                        let image_url = p
                            .get("image_url")
                            .and_then(|v| v.as_str())
                            .unwrap_or("")
                            .to_string();
                        guard.profiles.insert(
                            uri.to_string(),
                            ProfileMeta {
                                name,
                                image_url,
                                fetched_at: now,
                            },
                        );
                    }
                    guard.following_loaded = true;
                }
            }
        }
    }
}

async fn resolve_profile(
    session: &Session,
    meta: &Arc<Mutex<MetaCache>>,
    user_uri: &str,
) -> ProfileMeta {
    if let Some(found) = cached_profile(meta, user_uri, profile_cache::now_secs()) {
        return found;
    }

    let user_id = user_uri.strip_prefix("spotify:user:").unwrap_or(user_uri);
    let ep = format!("/user-profile-view/v3/profile/{user_id}?market=from_token");

    // NOTE: fetched_at 0 marks a fallback after a failed request: shown now, never saved
    // to disk, and retried on the next fetch.
    let mut resolved = ProfileMeta {
        name: user_id.to_string(),
        image_url: String::new(),
        fetched_at: 0,
    };

    if let Ok(bytes) = get_spclient(session, &ep, "application/json").await {
        if let Ok(val) = serde_json::from_slice::<Value>(&bytes) {
            if let Some(name) = val.get("name").and_then(|v| v.as_str()) {
                if !name.is_empty() {
                    resolved.name = name.to_string();
                }
            }
            if let Some(img) = val.get("image_url").and_then(|v| v.as_str()) {
                resolved.image_url = img.to_string();
            }

            resolved.fetched_at = profile_cache::now_secs();
        }
    }

    if let Ok(mut guard) = meta.lock() {
        guard.profiles.insert(user_uri.to_string(), resolved.clone());
    }

    resolved
}

/// Fills the profile cache for every friend in the feed, requesting only names and avatars
/// that are missing or past their TTL, and saves the cache when anything was fetched.
async fn resolve_feed_profiles(session: &Session, meta: &Arc<Mutex<MetaCache>>, user_uris: &[String]) {
    load_disk_profiles(session, meta);

    let now = profile_cache::now_secs();
    let missing = |uris: &[String]| -> Vec<String> {
        uris.iter()
            .filter(|uri| cached_profile(meta, uri, now).is_none())
            .cloned()
            .collect()
    };

    let mut pending = missing(user_uris);

    if pending.is_empty() {
        return;
    }

    ensure_following_profiles(session, meta).await;
    pending = missing(&pending);

    stream::iter(pending)
        .map(|uri| async move {
            resolve_profile(session, meta, &uri).await;
        })
        .buffer_unordered(RESOLVE_CONCURRENCY)
        .collect::<Vec<()>>()
        .await;

    save_disk_profiles(session, meta);
}

async fn resolve_track(
    session: &Session,
    meta: &Arc<Mutex<MetaCache>>,
    track_uri: &str,
) -> TrackMeta {
    if let Ok(guard) = meta.lock() {
        if let Some(found) = guard.tracks.get(track_uri) {
            return found.clone();
        }
    }

    let mut resolved = TrackMeta {
        name: String::new(),
        artist: String::new(),
        artist_id: String::new(),
        album: String::new(),
        album_id: String::new(),
        image_url: String::new(),
    };

    if let Some(track_b62) = track_uri.strip_prefix("spotify:track:") {
        if let Ok(tid) = SpotifyId::from_base62(track_b62) {
            let ep = format!("/metadata/4/track/{}", bytes_to_hex(&tid.to_raw()));
            if let Ok(bytes) = get_spclient(session, &ep, "application/x-protobuf").await {
                if let Ok(track) = Track::parse_from_bytes(&bytes) {
                    resolved.name = track.name().to_string();

                    if let Some(first_artist) = track.artist.first() {
                        resolved.artist_id = gid_to_base62(first_artist.gid());
                        resolved.artist = first_artist.name().to_string();
                    }

                    if let Some(album) = track.album.as_ref() {
                        resolved.album = album.name().to_string();
                        resolved.album_id = gid_to_base62(album.gid());

                        if let Some(cover) = album.cover_group.as_ref() {
                            if let Some(img) = cover.image.first() {
                                let file_id = img.file_id();
                                if !file_id.is_empty() {
                                    resolved.image_url =
                                        format!("https://i.scdn.co/image/{}", bytes_to_hex(file_id));
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    if !resolved.name.is_empty() {
        if let Ok(mut guard) = meta.lock() {
            guard.tracks.insert(track_uri.to_string(), resolved.clone());
        }
    }

    resolved
}

async fn resolve_playlist_name(
    session: &Session,
    meta: &Arc<Mutex<MetaCache>>,
    context_uri: &str,
) -> String {
    let Some(playlist_b62) = context_uri.strip_prefix("spotify:playlist:") else {
        return String::new();
    };

    if let Ok(guard) = meta.lock() {
        if let Some(found) = guard.playlists.get(context_uri) {
            return found.clone();
        }
    }

    let mut name = String::new();

    let ep = format!("/playlist/v2/playlist/{playlist_b62}");
    if let Ok(bytes) = get_spclient(session, &ep, "application/x-protobuf").await {
        if let Ok(content) = SelectedListContent::parse_from_bytes(&bytes) {
            if let Some(attrs) = content.attributes.as_ref() {
                name = attrs.name().to_string();
            }
        }
    }

    if !name.is_empty() {
        if let Ok(mut guard) = meta.lock() {
            guard
                .playlists
                .insert(context_uri.to_string(), name.clone());
        }
    }

    name
}

fn connect_stored(runtime: &Runtime, creds_json: String) -> Result<Session, String> {
    run_on_worker(runtime, async move {
        let credentials: Credentials = serde_json::from_str(&creds_json)
            .map_err(|_| "Saved Spotify session is invalid".to_string())?;

        let config = SessionConfig::default();
        let session = Session::new(config, None);

        session
            .connect(credentials, false)
            .await
            .map_err(|err| format!("Failed to restore Spotify session: {err}"))?;

        // NOTE: Warm the client and access tokens now so the first Listening Activity or
        // radio request does not pay for them. A failure here is retried on first use.
        let _ = desktop_auth_tokens(&session).await;

        Ok(session)
    })
}

enum OAuthOutcome {
    Ok(Session, String),
    Cancelled,
    Err(String),
}

fn random_base64url(num_bytes: usize) -> String {
    let mut bytes = vec![0u8; num_bytes];
    rand::rng().fill_bytes(&mut bytes);
    URL_SAFE_NO_PAD.encode(bytes)
}

fn connect_oauth(runtime: &Runtime) -> OAuthOutcome {
    LOGIN_CANCELLED.store(false, Ordering::Release);
    let cancel_notify = login_notify();

    let result = run_on_worker(runtime, async move {
        let config = SessionConfig::default();
        let client_id = OAUTH_CLIENT_ID.to_string();

        let verifier = random_base64url(64);
        let challenge = URL_SAFE_NO_PAD.encode(Sha256::digest(verifier.as_bytes()));
        let expected_state = random_base64url(24);

        let listener = TcpListener::bind(OAUTH_LISTEN_ADDR)
            .await
            .map_err(|err| format!("Could not start local sign-in listener: {err}"))?;

        let mut auth_url = Url::parse("https://accounts.spotify.com/authorize")
            .map_err(|err| format!("Failed to build authorize URL: {err}"))?;
        auth_url
            .query_pairs_mut()
            .append_pair("client_id", &client_id)
            .append_pair("response_type", "code")
            .append_pair("redirect_uri", OAUTH_REDIRECT_URI)
            .append_pair("scope", "streaming")
            .append_pair("code_challenge_method", "S256")
            .append_pair("code_challenge", &challenge)
            .append_pair("state", &expected_state);

        if let Err(err) = open_browser_url(auth_url.as_str()) {
            return Err(format!("Could not open browser for sign-in: {err}"));
        }

        let deadline = tokio::time::sleep(Duration::from_secs(120));
        tokio::pin!(deadline);

        let code = loop {
            if LOGIN_CANCELLED.load(Ordering::Acquire) {
                return Ok(None);
            }

            let accept_res = tokio::select! {
                res = listener.accept() => res,
                _ = cancel_notify.notified() => return Ok(None),
                _ = &mut deadline => return Ok(None),
            };

            let (mut stream, _) = match accept_res {
                Ok(pair) => pair,
                Err(_) => continue,
            };

            let mut buf = [0u8; 4096];
            let n = match tokio::time::timeout(Duration::from_secs(3), stream.read(&mut buf)).await {
                Ok(Ok(n)) if n > 0 => n,
                _ => continue,
            };

            let req_text = String::from_utf8_lossy(&buf[..n]);
            let first_line = req_text.lines().next().unwrap_or("");
            let path = first_line.split_whitespace().nth(1).unwrap_or("");

            if !path.starts_with("/login") {
                let _ = stream
                    .write_all(b"HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n")
                    .await;
                continue;
            }

            let full_url = Url::parse(&format!("http://127.0.0.1:8898{path}")).ok();
            let mut got_code: Option<String> = None;
            let mut got_state: Option<String> = None;
            let mut got_error = false;

            if let Some(u) = full_url {
                for (k, v) in u.query_pairs() {
                    if k == "code" {
                        got_code = Some(v.into_owned());
                    } else if k == "state" {
                        got_state = Some(v.into_owned());
                    } else if k == "error" {
                        got_error = true;
                    }
                }
            }

            let state_ok = got_state.as_deref() == Some(expected_state.as_str());

            if !got_error && state_ok {
                if let Some(c) = got_code {
                    let resp = format!(
                        "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\nContent-Length: {}\r\nConnection: close\r\n\r\n{}",
                        OAUTH_SUCCESS_HTML.len(),
                        OAUTH_SUCCESS_HTML
                    );
                    let _ = stream.write_all(resp.as_bytes()).await;
                    let _ = stream.shutdown().await;
                    break c;
                }
            }

            let resp = format!(
                "HTTP/1.1 400 Bad Request\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\nContent-Length: {}\r\nConnection: close\r\n\r\n{}",
                OAUTH_CANCEL_HTML.len(),
                OAUTH_CANCEL_HTML
            );
            let _ = stream.write_all(resp.as_bytes()).await;
            let _ = stream.shutdown().await;
            return Ok(None);
        };

        let http = reqwest::Client::new();
        let token_resp = http
            .post("https://accounts.spotify.com/api/token")
            .form(&[
                ("grant_type", "authorization_code"),
                ("code", code.as_str()),
                ("redirect_uri", OAUTH_REDIRECT_URI),
                ("client_id", client_id.as_str()),
                ("code_verifier", verifier.as_str()),
            ])
            .send()
            .await
            .map_err(|err| format!("Failed to complete Spotify sign-in: {err}"))?;

        if !token_resp.status().is_success() {
            return Err(format!(
                "Spotify rejected sign-in token exchange ({})",
                token_resp.status()
            ));
        }

        let token_json: Value = token_resp
            .json()
            .await
            .map_err(|err| format!("Invalid Spotify token response: {err}"))?;

        let access_token = token_json
            .get("access_token")
            .and_then(|v| v.as_str())
            .ok_or_else(|| "Spotify sign-in response did not include an access token".to_string())?
            .to_string();

        let credentials = Credentials::with_access_token(access_token);
        let session = Session::new(config, None);

        session
            .connect(credentials, false)
            .await
            .map_err(|err| format!("Failed to connect Spotify session: {err}"))?;

        let reusable = Credentials {
            username: Some(session.username()),
            auth_type: AuthenticationType::AUTHENTICATION_STORED_SPOTIFY_CREDENTIALS,
            auth_data: session.auth_data(),
        };

        let serialized = serde_json::to_string(&reusable)
            .map_err(|err| format!("Failed to serialize Spotify session: {err}"))?;

        Ok(Some((session, serialized)))
    });

    match result {
        Ok(Some((session, serialized))) => OAuthOutcome::Ok(session, serialized),
        Ok(None) => OAuthOutcome::Cancelled,
        Err(err) => OAuthOutcome::Err(err),
    }
}

struct FeedEntry {
    user_uri: String,
    entity_uri: String,
    context_uri: String,
    is_playing: bool,
    timestamp_ms: u64,
}

async fn resolve_feed_entry(
    session: &Session,
    meta: &Arc<Mutex<MetaCache>>,
    entry: FeedEntry,
) -> Value {
    let (profile, track, playlist_name) = futures_util::join!(
        resolve_profile(session, meta, &entry.user_uri),
        resolve_track(session, meta, &entry.entity_uri),
        resolve_playlist_name(session, meta, &entry.context_uri)
    );

    let mut context_name = playlist_name;
    let resolved_context_uri = if entry.context_uri.is_empty() && !track.album_id.is_empty() {
        format!("spotify:album:{}", track.album_id)
    } else {
        entry.context_uri.clone()
    };

    if context_name.is_empty() && !track.album.is_empty() {
        context_name = track.album.clone();
    }

    let track_name = if track.name.is_empty() {
        entry.entity_uri.clone()
    } else {
        track.name.clone()
    };

    json!({
        "timestamp": entry.timestamp_ms,
        "isPlaying": entry.is_playing,
        "user": {
            "uri": entry.user_uri,
            "name": profile.name,
            "imageUrl": profile.image_url
        },
        "track": {
            "uri": entry.entity_uri,
            "name": track_name,
            "imageUrl": track.image_url,
            "artist": { "name": track.artist, "id": track.artist_id },
            "album": { "name": track.album, "id": track.album_id },
            "context": { "name": context_name, "uri": resolved_context_uri }
        }
    })
}

fn fetch_listening_activity(
    runtime: &Runtime,
    session: Session,
    meta: Arc<Mutex<MetaCache>>,
    sub: Arc<Mutex<SubscriptionState>>,
    should_subscribe: bool,
) -> Result<String, String> {
    run_on_worker(runtime, async move {
        let body = br#"{"unused":true,"resultLimit":100}"#;
        let bytes = post_spclient_json(&session, FEED_URL, body)
            .await
            .map_err(|err| format!("Failed to fetch listening activity: {err}"))?;

        let root: Value = serde_json::from_slice(&bytes)
            .map_err(|err| format!("Invalid listening activity JSON: {err}"))?;

        let entities = root
            .get("entities")
            .and_then(|v| v.as_array())
            .ok_or_else(|| "Missing entities array in listening activity feed".to_string())?;

        let mut entries: Vec<FeedEntry> = Vec::with_capacity(entities.len());
        let mut usernames: Vec<String> = Vec::with_capacity(entities.len());

        for wrapper in entities {
            let entity = wrapper
                .get("followEntity")
                .or_else(|| wrapper.get("userEntity"));

            let Some(entity) = entity else {
                continue;
            };

            let Some(user_uri) = entity.get("uri").and_then(|v| v.as_str()) else {
                continue;
            };

            if let Some(uname) = user_uri.strip_prefix("spotify:user:") {
                if !usernames.iter().any(|u| u == uname) {
                    usernames.push(uname.to_string());
                }
            }

            let Some(activity) = entity.get("activity") else {
                continue;
            };

            let Some(entity_uri) = activity.get("entityUri").and_then(|v| v.as_str()) else {
                continue;
            };

            entries.push(FeedEntry {
                user_uri: user_uri.to_string(),
                entity_uri: entity_uri.to_string(),
                context_uri: activity
                    .get("contextUri")
                    .and_then(|v| v.as_str())
                    .unwrap_or("")
                    .to_string(),
                is_playing: activity
                    .get("isPlaying")
                    .and_then(|v| v.as_bool())
                    .unwrap_or(false),
                timestamp_ms: parse_iso_timestamp_ms(activity.get("timestamp")),
            });
        }

        let mut user_uris: Vec<String> = entries.iter().map(|e| e.user_uri.clone()).collect();
        user_uris.sort();
        user_uris.dedup();
        resolve_feed_profiles(&session, &meta, &user_uris).await;

        // NOTE: buffered keeps the feed order while resolving tracks and playlists in parallel.
        let session_ref = &session;
        let meta_ref = &meta;
        let friends_out: Vec<Value> = stream::iter(entries)
            .map(|entry| resolve_feed_entry(session_ref, meta_ref, entry))
            .buffered(RESOLVE_CONCURRENCY)
            .collect()
            .await;

        if should_subscribe {
            usernames.sort();
            spawn_subscription_sync(&session, &sub, usernames);
        }

        if let Ok(guard) = sub.lock() {
            guard.dirty.store(false, Ordering::Release);
        }
        DIRTY.store(false, Ordering::Release);

        Ok(json!({ "friends": friends_out }).to_string())
    })
}

#[no_mangle]
pub extern "C" fn spotify_bridge_cleanup_legacy_dir(dir: *const c_char) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if let Some(path_str) = cstr_to_string(dir) {
            let path = PathBuf::from(path_str);
            if path.is_dir() {
                let _ = std::fs::remove_dir_all(&path);
            }
        }
    }));
}

#[no_mangle]
pub extern "C" fn spotify_bridge_set_profile_cache_dir(dir: *const c_char) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        let path = cstr_to_string(dir).filter(|p| !p.is_empty()).map(PathBuf::from);

        playlist_mosaic::set_cache_dir(path.clone());

        if let Ok(mut guard) = PROFILE_DIR.lock() {
            *guard = path;
        }
    }));
}

#[no_mangle]
pub extern "C" fn spotify_bridge_set_open_url(callback: Option<OpenUrlCallback>) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if let Ok(mut guard) = OPEN_URL_CB.lock() {
            *guard = callback;
        }
    }));
}

pub(crate) fn notify_core() {
    let callback = state().ok().and_then(|mutex| {
        mutex
            .lock()
            .ok()
            .and_then(|guard| guard.sub.lock().ok().and_then(|sub| sub.notify))
    });

    if let Some(notify) = callback {
        notify();
    }
}

#[no_mangle]
pub extern "C" fn spotify_bridge_set_notify(callback: Option<NotifyCallback>) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if let Ok(mutex) = state() {
            if let Ok(guard) = mutex.lock() {
                if let Ok(mut sub) = guard.sub.lock() {
                    sub.notify = callback;
                }
            }
        }
    }));
}

#[no_mangle]
pub extern "C" fn spotify_bridge_has_update() -> c_int {
    i32::from(DIRTY.load(Ordering::Acquire))
}

#[no_mangle]
pub extern "C" fn spotify_bridge_is_connected() -> c_int {
    i32::from(CONNECTED.load(Ordering::Acquire))
}

#[no_mangle]
pub extern "C" fn spotify_bridge_connect_stored(
    creds_json: *const c_char,
    error_out: *mut c_char,
    error_capacity: usize,
) -> c_int {
    let result = catch_unwind(AssertUnwindSafe(|| {
        let Some(creds) = cstr_to_string(creds_json) else {
            write_c_buffer(error_out, error_capacity, "Missing saved credentials");
            return -2;
        };

        let mutex = match state() {
            Ok(m) => m,
            Err(err) => {
                write_c_buffer(error_out, error_capacity, &err);
                return -1;
            }
        };

        let mut guard = match mutex.lock() {
            Ok(g) => g,
            Err(_) => {
                write_c_buffer(error_out, error_capacity, "Spotify bridge lock poisoned");
                return -1;
            }
        };

        // NOTE: The startup warm-up and the first fetch can race here; reuse the session.
        if guard.session.is_some() {
            CONNECTED.store(true, Ordering::Release);
            return 0;
        }

        match connect_stored(&guard.runtime, creds) {
            Ok(session) => {
                guard.session = Some(session);
                CONNECTED.store(true, Ordering::Release);
                0
            }
            Err(err) => {
                CONNECTED.store(false, Ordering::Release);
                write_c_buffer(error_out, error_capacity, &err);
                -2
            }
        }
    }));

    match result {
        Ok(code) => code,
        Err(payload) => {
            let msg = format_panic_payload(payload);
            write_c_buffer(error_out, error_capacity, &msg);
            -1
        }
    }
}

#[no_mangle]
pub extern "C" fn spotify_bridge_cancel_login() {
    LOGIN_CANCELLED.store(true, Ordering::Release);
    login_notify().notify_waiters();
}

#[no_mangle]
pub extern "C" fn spotify_bridge_login(
    creds_out: *mut *mut c_char,
    error_out: *mut c_char,
    error_capacity: usize,
) -> c_int {
    let result = catch_unwind(AssertUnwindSafe(|| {
        if !creds_out.is_null() {
            unsafe {
                *creds_out = std::ptr::null_mut();
            }
        }

        let mutex = match state() {
            Ok(m) => m,
            Err(err) => {
                write_c_buffer(error_out, error_capacity, &err);
                return -1;
            }
        };

        let runtime = match mutex.lock() {
            Ok(g) => g.runtime.clone(),
            Err(_) => {
                write_c_buffer(error_out, error_capacity, "Spotify bridge lock poisoned");
                return -1;
            }
        };

        match connect_oauth(&runtime) {
            OAuthOutcome::Ok(session, creds_json) => {
                if let Ok(mut guard) = mutex.lock() {
                    guard.session = Some(session);
                }

                CONNECTED.store(true, Ordering::Release);

                if !creds_out.is_null() {
                    if let Ok(cstring) = CString::new(creds_json) {
                        unsafe {
                            *creds_out = cstring.into_raw();
                        }
                    }
                }

                0
            }
            OAuthOutcome::Cancelled => -2,
            OAuthOutcome::Err(err) => {
                write_c_buffer(error_out, error_capacity, &err);
                -1
            }
        }
    }));

    match result {
        Ok(code) => code,
        Err(payload) => {
            let msg = format_panic_payload(payload);
            write_c_buffer(error_out, error_capacity, &msg);
            -1
        }
    }
}

#[no_mangle]
pub extern "C" fn spotify_bridge_fetch(
    json_out: *mut *mut c_char,
    error_out: *mut c_char,
    error_capacity: usize,
) -> c_int {
    let result = catch_unwind(AssertUnwindSafe(|| {
        if json_out.is_null() {
            write_c_buffer(error_out, error_capacity, "Invalid output pointer");
            return -1;
        }

        unsafe {
            *json_out = std::ptr::null_mut();
        }

        let mutex = match state() {
            Ok(m) => m,
            Err(err) => {
                write_c_buffer(error_out, error_capacity, &err);
                return -1;
            }
        };

        let mut guard = match mutex.lock() {
            Ok(g) => g,
            Err(_) => {
                write_c_buffer(error_out, error_capacity, "Spotify bridge lock poisoned");
                return -1;
            }
        };

        let Some(session) = guard.session.clone() else {
            CONNECTED.store(false, Ordering::Release);
            write_c_buffer(error_out, error_capacity, "Not connected to Listening Activity");
            return -2;
        };

        let meta = guard.meta.clone();
        let sub = guard.sub.clone();
        let fetched = fetch_listening_activity(&guard.runtime, session, meta, sub, true);

        match fetched {
            Ok(json) => match CString::new(json) {
                Ok(cstring) => {
                    unsafe {
                        *json_out = cstring.into_raw();
                    }
                    0
                }
                Err(_) => {
                    write_c_buffer(error_out, error_capacity, "Response contained NUL byte");
                    -1
                }
            },
            Err(err) => {
                guard.session = None;
                CONNECTED.store(false, Ordering::Release);
                write_c_buffer(error_out, error_capacity, &err);
                -1
            }
        }
    }));

    match result {
        Ok(code) => code,
        Err(payload) => {
            let msg = format_panic_payload(payload);
            write_c_buffer(error_out, error_capacity, &msg);
            -1
        }
    }
}

#[no_mangle]
pub extern "C" fn spotify_bridge_unsubscribe() -> c_int {
    let result = catch_unwind(AssertUnwindSafe(|| {
        let Ok(mutex) = state() else {
            return -1;
        };

        let Ok(guard) = mutex.lock() else {
            return -1;
        };

        let Some(session) = guard.session.clone() else {
            return 0;
        };

        let sub = guard.sub.clone();
        let _ = run_on_worker(&guard.runtime, async move {
            unsubscribe_active(&session, &sub).await;
            Ok(())
        });

        0
    }));

    result.unwrap_or(-1)
}

#[no_mangle]
pub extern "C" fn spotify_bridge_logout() -> c_int {
    let result = catch_unwind(AssertUnwindSafe(|| {
        let Ok(mutex) = state() else {
            return -1;
        };

        let Ok(mut guard) = mutex.lock() else {
            return -1;
        };

        CONNECTED.store(false, Ordering::Release);
        DIRTY.store(false, Ordering::Release);
        clear_token_cache();
        tracks::clear_cache();
        playlist_mosaic::clear_cache();

        if let Some(session) = guard.session.take() {
            let sub = guard.sub.clone();
            let _ = run_on_worker(&guard.runtime, async move {
                unsubscribe_active(&session, &sub).await;
                session.shutdown();
                Ok(())
            });
        }

        if let Ok(mut meta) = guard.meta.lock() {
            *meta = MetaCache::new();
        }

        if let Some(dir) = profile_dir() {
            profile_cache::remove(&dir);
        }

        if let Ok(mut sub) = guard.sub.lock() {
            let cb = sub.notify;
            let generation = sub.generation + 1;
            jam_feed::disconnected();
            *sub = SubscriptionState::new();
            sub.notify = cb;
            sub.generation = generation;
        }

        0
    }));

    result.unwrap_or(-1)
}

#[no_mangle]
pub extern "C" fn spotify_bridge_free_string(ptr: *mut c_char) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if !ptr.is_null() {
            unsafe {
                let _ = CString::from_raw(ptr);
            }
        }
    }));
}
