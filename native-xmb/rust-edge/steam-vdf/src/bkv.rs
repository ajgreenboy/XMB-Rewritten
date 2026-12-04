#![forbid(unsafe_code)]

//! Safe Rust parser for Valve binary KeyValues (`UserGameStats*.bin`), Phase 10 of `audit/RUST-HARDENING.md`.
//!
//! Format: `<type u8> <key cstring> <value>`, little-endian scalars:
//! - `0x00`: Block (children until `0x08` or `0x0b`; top level may omit final marker)
//! - `0x01`: String (NUL-terminated UTF-8)
//! - `0x02`: Int32 (`i32` LE)
//! - `0x03`: Float32 (`u32` LE raw IEEE-754 bits)
//! - `0x07`: UInt64 (`u64` LE)
//! - `0x0a`: Int64 (`i64` LE)

pub const MAX_KV_DEPTH: usize = 32;
pub const MAX_KV_NODES: usize = 200_000;

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum KvValue {
    Block(Vec<KvNode>),
    String(String),
    Int32(i32),
    Float32Bits(u32),
    UInt64(u64),
    Int64(i64),
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct KvNode {
    pub key: String,
    pub value: KvValue,
}

struct Reader<'a> {
    bytes: &'a [u8],
    at: usize,
    nodes: usize,
}

impl<'a> Reader<'a> {
    fn cstring(&mut self) -> Result<String, String> {
        let Some(rel_end) = self.bytes[self.at..].iter().position(|&b| b == 0) else {
            return Err(format!("unterminated string at {}", self.at));
        };
        let end = self.at + rel_end;
        let text = String::from_utf8_lossy(&self.bytes[self.at..end]).into_owned();
        self.at = end + 1;
        Ok(text)
    }

    fn take<const N: usize>(&mut self) -> Result<[u8; N], String> {
        if self.bytes.len().saturating_sub(self.at) < N {
            return Err(format!("value overruns the file at {}", self.at));
        }
        let mut buf = [0u8; N];
        buf.copy_from_slice(&self.bytes[self.at..self.at + N]);
        self.at += N;
        Ok(buf)
    }

    fn block(&mut self, depth: usize, top_level: bool) -> Result<Vec<KvNode>, String> {
        if depth > MAX_KV_DEPTH {
            return Err(format!("nesting deeper than {MAX_KV_DEPTH}"));
        }
        let mut into = Vec::new();
        while self.at < self.bytes.len() {
            let ty = self.bytes[self.at];
            self.at += 1;
            if ty == 0x08 || ty == 0x0b {
                return Ok(into);
            }
            self.nodes += 1;
            if self.nodes > MAX_KV_NODES {
                return Err(format!("more than {MAX_KV_NODES} entries"));
            }
            let key = self.cstring()?;
            let value = match ty {
                0x00 => KvValue::Block(self.block(depth + 1, false)?),
                0x01 => KvValue::String(self.cstring()?),
                0x02 => KvValue::Int32(i32::from_le_bytes(self.take::<4>()?)),
                0x03 => KvValue::Float32Bits(u32::from_le_bytes(self.take::<4>()?)),
                0x07 => KvValue::UInt64(u64::from_le_bytes(self.take::<8>()?)),
                0x0a => KvValue::Int64(i64::from_le_bytes(self.take::<8>()?)),
                other => return Err(format!("unknown value type {other} at {}", self.at - 1)),
            };
            into.push(KvNode { key, value });
        }
        if !top_level {
            return Err("unterminated block".to_string());
        }
        Ok(into)
    }
}

/// Parses Valve binary KeyValues bytes into top-level `KvNode` entries.
pub fn parse_binary(bytes: &[u8]) -> Result<Vec<KvNode>, String> {
    if bytes.is_empty() {
        return Err("empty".to_string());
    }
    let mut reader = Reader {
        bytes,
        at: 0,
        nodes: 0,
    };
    reader.block(0, true)
}

fn push_len_bytes(out: &mut Vec<u8>, bytes: &[u8]) {
    let len = u32::try_from(bytes.len()).unwrap_or(u32::MAX);
    out.extend_from_slice(&len.to_le_bytes());
    out.extend_from_slice(&bytes[..len as usize]);
}

fn encode_node(out: &mut Vec<u8>, node: &KvNode) {
    let kind: u8 = match &node.value {
        KvValue::Block(_) => 0,
        KvValue::String(_) => 1,
        KvValue::Int32(_) => 2,
        KvValue::Float32Bits(_) => 3,
        KvValue::UInt64(_) => 4,
        KvValue::Int64(_) => 5,
    };
    out.push(kind);
    push_len_bytes(out, node.key.as_bytes());
    match &node.value {
        KvValue::Block(children) => {
            let count = u32::try_from(children.len()).unwrap_or(u32::MAX);
            out.extend_from_slice(&count.to_le_bytes());
            for child in &children[..count as usize] {
                encode_node(out, child);
            }
        }
        KvValue::String(s) => push_len_bytes(out, s.as_bytes()),
        KvValue::Int32(v) => out.extend_from_slice(&v.to_le_bytes()),
        KvValue::Float32Bits(bits) => out.extend_from_slice(&bits.to_le_bytes()),
        KvValue::UInt64(v) => out.extend_from_slice(&v.to_le_bytes()),
        KvValue::Int64(v) => out.extend_from_slice(&v.to_le_bytes()),
    }
}

/// Encodes parsed nodes into the owned C ABI wire buffer consumed by `steam_achievements.cpp`:
/// `[u32 root_count LE][Node...]` where each `Node` is
/// `[u8 kind][u32 key_len LE][key utf8][payload...]`.
pub fn encode_bkv(nodes: &[KvNode]) -> Vec<u8> {
    let mut out = Vec::with_capacity(64 + nodes.len() * 16);
    let count = u32::try_from(nodes.len()).unwrap_or(u32::MAX);
    out.extend_from_slice(&count.to_le_bytes());
    for node in &nodes[..count as usize] {
        encode_node(&mut out, node);
    }
    out
}

#[cfg(test)]
mod tests {
    use super::*;

    fn push_cstr(buf: &mut Vec<u8>, s: &str) {
        buf.extend_from_slice(s.as_bytes());
        buf.push(0);
    }

    #[test]
    fn parses_all_six_types_and_end_markers() {
        let mut raw = Vec::new();
        raw.push(0x00);
        push_cstr(&mut raw, "root");
        raw.push(0x01);
        push_cstr(&mut raw, "name");
        push_cstr(&mut raw, "Spacewar");
        raw.push(0x02);
        push_cstr(&mut raw, "i32");
        raw.extend_from_slice(&(-42i32).to_le_bytes());
        raw.push(0x03);
        push_cstr(&mut raw, "f32");
        raw.extend_from_slice(&3.5f32.to_bits().to_le_bytes());
        raw.push(0x07);
        push_cstr(&mut raw, "u64");
        raw.extend_from_slice(&0x1122_3344_5566_7788u64.to_le_bytes());
        raw.push(0x0a);
        push_cstr(&mut raw, "i64");
        raw.extend_from_slice(&(-999_999_999_999i64).to_le_bytes());
        raw.push(0x0b); // alternative block end

        let parsed = parse_binary(&raw).expect("valid bkv");
        assert_eq!(parsed.len(), 1);
        assert_eq!(parsed[0].key, "root");
        let KvValue::Block(ref ch) = parsed[0].value else {
            panic!("expected block");
        };
        assert_eq!(ch.len(), 5);
        assert_eq!(ch[0].value, KvValue::String("Spacewar".into()));
        assert_eq!(ch[1].value, KvValue::Int32(-42));
        assert_eq!(ch[2].value, KvValue::Float32Bits(3.5f32.to_bits()));
        assert_eq!(ch[3].value, KvValue::UInt64(0x1122_3344_5566_7788));
        assert_eq!(ch[4].value, KvValue::Int64(-999_999_999_999));
        let wire = encode_bkv(&parsed);
        assert!(wire.len() > 16);
    }

    #[test]
    fn enforces_depth_limits_and_truncation() {
        assert_eq!(parse_binary(&[]).unwrap_err(), "empty");

        let mut deep_ok = Vec::new();
        for _ in 0..MAX_KV_DEPTH {
            deep_ok.push(0x00);
            push_cstr(&mut deep_ok, "d");
        }
        for _ in 0..MAX_KV_DEPTH {
            deep_ok.push(0x08);
        }
        assert!(parse_binary(&deep_ok).is_ok());

        let mut too_deep = Vec::new();
        for _ in 0..=MAX_KV_DEPTH {
            too_deep.push(0x00);
            push_cstr(&mut too_deep, "d");
        }
        assert!(parse_binary(&too_deep)
            .unwrap_err()
            .starts_with("nesting deeper than"));

        let unterminated_nested = vec![0x00, b'a', 0x00];
        assert_eq!(parse_binary(&unterminated_nested).unwrap_err(), "unterminated block");

        let short_i32 = vec![0x02, b'k', 0x00, 0x01, 0x02];
        assert!(parse_binary(&short_i32)
            .unwrap_err()
            .starts_with("value overruns"));

        let bad_type = vec![0x09, b'k', 0x00];
        assert!(parse_binary(&bad_type)
            .unwrap_err()
            .starts_with("unknown value type 9"));
    }
}
