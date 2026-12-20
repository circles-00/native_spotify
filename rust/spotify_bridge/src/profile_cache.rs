//! Disk cache for friend profile names and avatars shown in Listening Activity.
//!
//! The file is owned by one bridge account: loading it for a different account
//! yields an empty cache. Entries expire after `PROFILE_TTL_SECS`, after which
//! the profile is requested again.

use std::collections::HashMap;
use std::path::{Path, PathBuf};
use std::time::{SystemTime, UNIX_EPOCH};

use serde_json::{json, Value};

pub(crate) const PROFILE_TTL_SECS: u64 = 7 * 24 * 60 * 60;
const IMAGE_EXPIRY_MARGIN_SECS: u64 = 60 * 60;
pub(crate) const PROFILE_CACHE_FILE: &str = "friend_profiles.json";
const PROFILE_CACHE_VERSION: u64 = 1;
const PROFILE_CACHE_LIMIT: usize = 2000;

#[derive(Clone, Debug, PartialEq)]
pub(crate) struct ProfileMeta {
    pub(crate) name: String,
    pub(crate) image_url: String,
    pub(crate) fetched_at: u64,
}

impl ProfileMeta {
    /// Fresh until the TTL passes or, for a signed avatar link, shortly before it expires.
    pub(crate) fn fresh(&self, now: u64) -> bool {
        if now < self.fetched_at || now - self.fetched_at >= PROFILE_TTL_SECS {
            return false;
        }

        match image_url_expiry(&self.image_url) {
            Some(expires_at) => now.saturating_add(IMAGE_EXPIRY_MARGIN_SECS) < expires_at,
            None => true,
        }
    }
}

/// Expiry of a signed Facebook CDN avatar link, in Unix seconds: `oe` (hex) on
/// fbcdn.net links, `ext` (decimal) on fbsbx.com platform links.
pub(crate) fn image_url_expiry(url: &str) -> Option<u64> {
    let (_, query) = url.split_once('?')?;

    for pair in query.split('&') {
        let Some((key, value)) = pair.split_once('=') else {
            continue;
        };

        if key == "oe" {
            if let Ok(expiry) = u64::from_str_radix(value, 16) {
                return Some(expiry);
            }
        }

        if key == "ext" {
            if let Ok(expiry) = value.parse::<u64>() {
                return Some(expiry);
            }
        }
    }

    None
}

pub(crate) fn now_secs() -> u64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_secs())
        .unwrap_or(0)
}

pub(crate) fn cache_path(dir: &Path) -> PathBuf {
    dir.join(PROFILE_CACHE_FILE)
}

pub(crate) fn parse(text: &str, owner: &str, now: u64) -> HashMap<String, ProfileMeta> {
    let mut profiles = HashMap::new();

    let Ok(root) = serde_json::from_str::<Value>(text) else {
        return profiles;
    };

    let version = root.get("version").and_then(|v| v.as_u64()).unwrap_or(0);
    let stored_owner = root.get("owner").and_then(|v| v.as_str()).unwrap_or("");

    if version != PROFILE_CACHE_VERSION || owner.is_empty() || stored_owner != owner {
        return profiles;
    }

    let Some(entries) = root.get("profiles").and_then(|v| v.as_object()) else {
        return profiles;
    };

    for (uri, entry) in entries {
        if !uri.starts_with("spotify:user:") {
            continue;
        }

        let name = entry.get("name").and_then(|v| v.as_str()).unwrap_or("");
        let image_url = entry.get("image").and_then(|v| v.as_str()).unwrap_or("");
        let fetched_at = entry.get("fetched").and_then(|v| v.as_u64()).unwrap_or(0);

        if name.is_empty() {
            continue;
        }

        let meta = ProfileMeta {
            name: name.to_string(),
            image_url: image_url.to_string(),
            fetched_at,
        };

        // NOTE: Expired entries are dropped on load so the file cannot grow without bound.
        if !meta.fresh(now) {
            continue;
        }

        profiles.insert(uri.clone(), meta);
    }

    profiles
}

pub(crate) fn serialize(profiles: &HashMap<String, ProfileMeta>, owner: &str) -> String {
    let mut newest: Vec<(&String, &ProfileMeta)> = profiles.iter().collect();
    newest.sort_by(|a, b| b.1.fetched_at.cmp(&a.1.fetched_at).then_with(|| a.0.cmp(b.0)));
    newest.truncate(PROFILE_CACHE_LIMIT);

    let mut entries = serde_json::Map::new();

    for (uri, meta) in newest {
        entries.insert(
            uri.clone(),
            json!({
                "name": meta.name,
                "image": meta.image_url,
                "fetched": meta.fetched_at
            }),
        );
    }

    json!({
        "version": PROFILE_CACHE_VERSION,
        "owner": owner,
        "profiles": Value::Object(entries)
    })
    .to_string()
}

pub(crate) fn load(dir: &Path, owner: &str) -> HashMap<String, ProfileMeta> {
    match std::fs::read_to_string(cache_path(dir)) {
        Ok(text) => parse(&text, owner, now_secs()),
        Err(_) => HashMap::new(),
    }
}

/// Writes the cache atomically: a temp file next to it, then a rename over the original.
pub(crate) fn save(dir: &Path, profiles: &HashMap<String, ProfileMeta>, owner: &str) -> bool {
    if owner.is_empty() || std::fs::create_dir_all(dir).is_err() {
        return false;
    }

    let path = cache_path(dir);
    let temp = dir.join(format!("{PROFILE_CACHE_FILE}.tmp"));

    if std::fs::write(&temp, serialize(profiles, owner)).is_err() {
        let _ = std::fs::remove_file(&temp);
        return false;
    }

    if std::fs::rename(&temp, &path).is_err() {
        let _ = std::fs::remove_file(&temp);
        return false;
    }

    true
}

pub(crate) fn remove(dir: &Path) {
    let _ = std::fs::remove_file(cache_path(dir));
}

#[cfg(test)]
mod tests {
    use super::*;

    fn meta(name: &str, fetched_at: u64) -> ProfileMeta {
        ProfileMeta {
            name: name.to_string(),
            image_url: format!("https://i.scdn.co/image/{name}"),
            fetched_at,
        }
    }

    #[test]
    fn round_trip_keeps_fresh_entries() {
        let now = 1_000_000;
        let mut profiles = HashMap::new();
        profiles.insert("spotify:user:alice".to_string(), meta("Alice", now - 10));

        let text = serialize(&profiles, "me");
        let parsed = parse(&text, "me", now);

        assert_eq!(parsed, profiles);
    }

    #[test]
    fn expired_entries_are_dropped() {
        let now = 10_000_000;
        let mut profiles = HashMap::new();
        profiles.insert("spotify:user:old".to_string(), meta("Old", now - PROFILE_TTL_SECS));
        profiles.insert("spotify:user:new".to_string(), meta("New", now - PROFILE_TTL_SECS + 1));

        let parsed = parse(&serialize(&profiles, "me"), "me", now);

        assert!(!parsed.contains_key("spotify:user:old"));
        assert!(parsed.contains_key("spotify:user:new"));
    }

    #[test]
    fn signed_avatar_expiry_caps_freshness() {
        let fetched = 0x6B00_0000;
        let mut entry = meta("Fb", fetched);
        entry.image_url = "https://scontent-x.xx.fbcdn.net/v/a.jpg?stp=dst-jpg&oe=6B2D4978&oh=00".to_string();

        assert_eq!(image_url_expiry(&entry.image_url), Some(0x6B2D_4978));
        assert!(entry.fresh(fetched + 10));
        assert!(!entry.fresh(0x6B2D_4978 - IMAGE_EXPIRY_MARGIN_SECS));

        entry.image_url = "https://platform-lookaside.fbsbx.com/platform/profilepic/?asid=1&ext=1800000000&hash=x".to_string();
        assert_eq!(image_url_expiry(&entry.image_url), Some(1_800_000_000));

        entry.image_url = "https://i.scdn.co/image/ab67".to_string();
        assert_eq!(image_url_expiry(&entry.image_url), None);
        assert!(entry.fresh(fetched + PROFILE_TTL_SECS - 1));
    }

    #[test]
    fn future_timestamps_are_not_fresh() {
        assert!(!meta("Skew", 500).fresh(100));
    }

    #[test]
    fn other_owner_or_garbage_yields_empty() {
        let mut profiles = HashMap::new();
        profiles.insert("spotify:user:alice".to_string(), meta("Alice", 100));
        let text = serialize(&profiles, "me");

        assert!(parse(&text, "someone_else", 100).is_empty());
        assert!(parse(&text, "", 100).is_empty());
        assert!(parse("not json", "me", 100).is_empty());
        assert!(parse(r#"{"version":99,"owner":"me","profiles":{}}"#, "me", 100).is_empty());
    }

    #[test]
    fn invalid_entries_are_skipped() {
        let text = r#"{"version":1,"owner":"me","profiles":{
            "spotify:track:x":{"name":"Track","image":"","fetched":100},
            "spotify:user:noname":{"name":"","image":"","fetched":100},
            "spotify:user:ok":{"name":"Ok","fetched":100}
        }}"#;

        let parsed = parse(text, "me", 100);

        assert_eq!(parsed.len(), 1);
        assert_eq!(parsed["spotify:user:ok"].image_url, "");
    }

    #[test]
    fn save_and_load_are_atomic_round_trip() {
        let dir = std::env::temp_dir().join(format!("spotify_bridge_profile_test_{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);

        let mut profiles = HashMap::new();
        profiles.insert("spotify:user:bob".to_string(), meta("Bob", now_secs()));

        assert!(save(&dir, &profiles, "me"));
        assert!(!dir.join(format!("{PROFILE_CACHE_FILE}.tmp")).exists());
        assert_eq!(load(&dir, "me"), profiles);

        remove(&dir);
        assert!(load(&dir, "me").is_empty());

        let _ = std::fs::remove_dir_all(&dir);
    }
}
