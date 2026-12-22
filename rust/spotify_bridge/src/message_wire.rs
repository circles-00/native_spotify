//! Protobuf field numbers for the private Speechless protocol are documented in docs/protocols/messages.md.
use protobuf::{well_known_types::empty::Empty, Message, UnknownFields, UnknownValueRef};
use serde_json::{json, Value};
use std::collections::HashSet;

pub(super) type Result<T> = std::result::Result<T, &'static str>;
const INVALID: &str = "Unexpected Spotify Messages response.";

#[derive(Default)]
pub(super) struct Fields(UnknownFields);

impl Fields {
    // Empty preserves all wire fields, including repeated fields, without a generated schema.
    pub fn decode(bytes: &[u8]) -> Result<Self> {
        let message = Empty::parse_from_bytes(bytes).map_err(|_| INVALID)?;
        Ok(Self(message.special_fields.unknown_fields().clone()))
    }

    pub fn bytes(&self) -> Vec<u8> {
        self.0.write_to_bytes()
    }

    pub fn number(mut self, tag: u32, value: u64) -> Self {
        self.0.add_varint(tag, value);
        self
    }

    pub fn text(mut self, tag: u32, value: &str) -> Self {
        self.0.add_length_delimited(tag, value.as_bytes().to_vec());
        self
    }

    pub fn wrap(self, tag: u32) -> Self {
        let mut parent = Self::default();
        parent.0.add_length_delimited(tag, self.bytes());
        parent
    }

    pub(super) fn data(&self, tag: u32) -> impl Iterator<Item = &[u8]> {
        self.0.iter().filter_map(move |(id, value)| match value {
            UnknownValueRef::LengthDelimited(bytes) if id == tag => Some(bytes),
            _ => None,
        })
    }

    pub(super) fn num(&self, tag: u32) -> u64 {
        match self.0.get(tag) {
            Some(UnknownValueRef::Varint(v)) => v,
            _ => 0,
        }
    }

    pub(super) fn string(&self, tag: u32) -> &str {
        self.data(tag)
            .next()
            .and_then(|b| std::str::from_utf8(b).ok())
            .unwrap_or("")
    }

    pub fn child(&self, tag: u32) -> Result<Self> {
        Self::decode(self.data(tag).next().unwrap_or_default())
    }

    pub fn id(&self) -> Result<String> {
        let id = self.child(1)?.string(1).to_owned();

        if id.is_empty() {
            return Err(INVALID);
        }

        Ok(id)
    }

    pub fn direct(&self, user: &str) -> Result<Option<String>> {
        for entry in self.data(2) {
            let entry = Self::decode(entry)?;

            if entry.string(1) == user {
                for chat in entry.child(2)?.data(1) {
                    let chat = Self::decode(chat)?;

                    if chat.num(2) == 1 {
                        return chat.id().map(Some);
                    }
                }
            }
        }

        Ok(None)
    }

    fn message(&self, me: &str) -> Result<Option<Value>> {
        let flags = self.child(5)?;
        let payload = self.child(8)?;

        if (2..=5).any(|key| flags.0.get(key).is_some()) || payload.0.get(1).is_none() {
            return Ok(None);
        }

        let content = payload.child(1)?;
        let capture = self.child(6)?;
        let time = capture.child(2)?.child(1)?;
        let author = capture.string(1);
        let uri = [content.child(2)?, content.child(3)?]
            .iter()
            .map(|v| v.string(1))
            .find(|uri| uri.starts_with("spotify:"))
            .unwrap_or("")
            .split('?')
            .next()
            .unwrap_or("")
            .to_owned();

        Ok(Some(json!({
            "id": self.id()?,
            "author": author,
            "mine": author == me,
            "time": time.num(1).saturating_mul(1000).saturating_add(time.num(2) / 1_000_000),
            "text": content.child(1)?.string(1),
            "uri": uri,
            "event": content.0.get(5).is_some()
        })))
    }

    pub fn history(&self, me: &str) -> Result<Vec<Value>> {
        let mut seen = HashSet::new();
        let mut result = Vec::new();

        for node in self.data(2) {
            if let Some(message) = Self::decode(node)?.message(me)? {
                if seen.insert(message["id"].clone()) {
                    result.push(message);
                }
            }
        }

        result.sort_by_key(|m| m["time"].as_u64());
        Ok(result)
    }

    pub fn inbox(&self, me: &str) -> Result<Vec<Value>> {
        let mut seen = HashSet::new();
        let mut result = Vec::new();

        for row in self.data(1).take(50) {
            let row = Self::decode(row)?;
            let chat = row.child(1)?;
            let meta = chat.child(4)?;
            let id = chat.id()?;

            if matches!(meta.num(2), 3..=6)
                || matches!(meta.num(3), 6 | 7)
                || !seen.insert(id.clone())
            {
                continue;
            }

            let group = chat.child(5)?;
            let mut users = Vec::new();

            for member in group.data(2) {
                users.push(Self::decode(member)?.string(1).to_owned());
            }

            if users.is_empty() {
                for raw in chat.child(2)?.data(2) {
                    users.push(std::str::from_utf8(raw).map_err(|_| INVALID)?.to_owned());
                }
            }

            users.retain(|u| !u.is_empty() && u != me);
            result.push(json!({
                "id": id,
                "users": users,
                "name": group.string(1),
                "group": meta.num(5) == 2,
                "request": meta.child(9)?.num(1),
                "unread": chat.child(3)?.num(2) != 1,
                "last": row.child(2)?.message(me)?
            }));
        }

        Ok(result)
    }
}

pub(super) fn contribution(chat: &str, body: &str, share: bool) -> Fields {
    let payload = Fields::default()
        .text(1, body)
        .wrap(if share { 2 } else { 1 });
    payload.wrap(2).text(1, chat).wrap(1).wrap(2).wrap(1)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn wire_formats() {
        let inbox = Fields::default().number(1, 2).number(2, 50);
        assert_eq!(inbox.bytes(), [8, 2, 16, 50]);

        let text = contribution("c", "hi", false);
        let add = text.child(1).unwrap().child(2).unwrap().child(1).unwrap();
        assert_eq!(add.string(1), "c");
        assert_eq!(add.child(2).unwrap().child(1).unwrap().string(1), "hi");
        assert!(Fields::decode(&[10, 4, 1]).is_err());
    }

    #[test]
    fn inbox_and_privacy() {
        let chat = Fields::default().text(1, "chat").wrap(1).wrap(1).wrap(1);
        assert_eq!(chat.inbox("me").unwrap()[0]["id"], "chat");

        let mut node = Fields::default().text(1, "id").wrap(1);
        let body = Fields::default().text(1, "hello 🎧").wrap(1).wrap(1);
        node.0.add_length_delimited(8, body.bytes());
        let mut history = Fields::default();

        for _ in 0..2 {
            history.0.add_length_delimited(2, node.bytes());
        }

        let parsed = history.history("me").unwrap();
        assert_eq!(parsed.len(), 1);
        assert_eq!(parsed[0]["text"], "hello 🎧");

        node.0
            .add_length_delimited(5, Fields::default().number(4, 1).bytes());
        assert!(node.message("me").unwrap().is_none());
        assert!(Fields::default().message("me").unwrap().is_none());
    }
}
