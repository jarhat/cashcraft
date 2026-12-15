use std::ffi::c_ulong;
use std::sync::atomic::{AtomicU64, Ordering::Relaxed};

// Keep the line protocol: a websocket read may split or join any two packets.
// The existing WASM receiver holds 64 KiB, with up to 16 KiB per read.
const PAGE: usize = 16 * 1024;
const HEX: &[u8] = b"0123456789abcdef";
pub const ENABLE: &[u8] = b"VS,1\n";
pub static RAW_BYTES: AtomicU64 = AtomicU64::new(0);
pub static WIRE_BYTES: AtomicU64 = AtomicU64::new(0);

extern "C" {
    fn mz_compress2(
        dst: *mut u8,
        length: *mut c_ulong,
        src: *const u8,
        size: c_ulong,
        level: i32,
    ) -> i32;
}

pub fn encode(mut input: &[u8]) -> Vec<u8> {
    let mut output = Vec::new();
    let mut compressed = [0u8; PAGE];
    while input.len() >= 1024 {
        let Some(end) = input[..input.len().min(PAGE)]
            .iter()
            .rposition(|b| *b == b'\n')
        else {
            break;
        };
        let (page, rest) = input.split_at(end + 1);
        input = rest;
        let mut length = compressed.len() as c_ulong;
        // miniz writes at most `length` bytes and retains neither slice.
        let status = unsafe {
            mz_compress2(
                compressed.as_mut_ptr(),
                &mut length,
                page.as_ptr(),
                page.len() as c_ulong,
                1,
            )
        };
        if status != 0 || length as usize * 2 + 4 >= page.len() {
            output.extend_from_slice(page);
            continue;
        }
        output.extend_from_slice(b"ZC,");
        for &byte in &compressed[..length as usize] {
            output.push(HEX[(byte >> 4) as usize]);
            output.push(HEX[(byte & 15) as usize]);
        }
        output.push(b'\n');
    }
    output.extend_from_slice(input);
    output
}

pub fn account(raw: usize, wire: usize) {
    RAW_BYTES.fetch_add(raw as u64, Relaxed);
    WIRE_BYTES.fetch_add(wire as u64, Relaxed);
}

#[cfg(test)]
mod tests {
    use super::*;
    extern "C" {
        fn mz_uncompress(dst: *mut u8, length: *mut c_ulong, src: *const u8, size: c_ulong) -> i32;
    }

    #[test]
    fn compresses_multiple_pages_without_breaking_lines_or_acknowledgements() {
        let records = "B,0,0,10,20,10,4\n".repeat(2000) + "K,0,0,2010\nR,0,0\nC,0,0\n";
        let encoded = encode(records.as_bytes());
        assert!(encoded.len() < records.len() / 2);
        let mut decoded = Vec::new();
        for line in encoded.split_inclusive(|b| *b == b'\n') {
            if let Some(data) = line.strip_prefix(b"ZC,") {
                let data: Vec<_> = data
                    .chunks_exact(2)
                    .map(|pair| u8::from_str_radix(std::str::from_utf8(pair).unwrap(), 16).unwrap())
                    .collect();
                let mut raw = [0; PAGE];
                let mut length = PAGE as c_ulong;
                assert_eq!(
                    unsafe {
                        mz_uncompress(
                            raw.as_mut_ptr(),
                            &mut length,
                            data.as_ptr(),
                            data.len() as c_ulong,
                        )
                    },
                    0
                );
                assert_eq!(raw[length as usize - 1], b'\n');
                decoded.extend_from_slice(&raw[..length as usize]);
            } else {
                decoded.extend_from_slice(line);
            }
        }
        assert_eq!(decoded, records.as_bytes());
    }
}
