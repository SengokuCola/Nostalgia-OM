// Exact port of firmware/frames.py: White frames for the OM-3 Frame Art Effect.

const DC_L_BITS: [u8; 16] = [0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0];
const DC_L_VALS: [u8; 12] = [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11];

const DC_C_BITS: [u8; 16] = [0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0];
const DC_C_VALS: [u8; 12] = [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11];

const AC_L_BITS: [u8; 16] = [0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 0x7d];
const AC_L_VALS: [u8; 162] = [
    0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12, 0x21, 0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07,
    0x22, 0x71, 0x14, 0x32, 0x81, 0x91, 0xa1, 0x08, 0x23, 0x42, 0xb1, 0xc1, 0x15, 0x52, 0xd1, 0xf0,
    0x24, 0x33, 0x62, 0x72, 0x82, 0x09, 0x0a, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x25, 0x26, 0x27, 0x28,
    0x29, 0x2a, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49,
    0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69,
    0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89,
    0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7,
    0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5,
    0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe1, 0xe2,
    0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8,
    0xf9, 0xfa,
];

const AC_C_BITS: [u8; 16] = [0, 2, 1, 2, 4, 4, 3, 4, 7, 5, 4, 4, 0, 1, 2, 0x77];
const AC_C_VALS: [u8; 162] = [
    0x00, 0x01, 0x02, 0x03, 0x11, 0x04, 0x05, 0x21, 0x31, 0x06, 0x12, 0x41, 0x51, 0x07, 0x61, 0x71,
    0x13, 0x22, 0x32, 0x81, 0x08, 0x14, 0x42, 0x91, 0xa1, 0xb1, 0xc1, 0x09, 0x23, 0x33, 0x52, 0xf0,
    0x15, 0x62, 0x72, 0xd1, 0x0a, 0x16, 0x24, 0x34, 0xe1, 0x25, 0xf1, 0x17, 0x18, 0x19, 0x1a, 0x26,
    0x27, 0x28, 0x29, 0x2a, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48,
    0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68,
    0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87,
    0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5,
    0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3,
    0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda,
    0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8,
    0xf9, 0xfa,
];

fn seg(out: &mut Vec<u8>, marker: u8, body: &[u8]) {
    out.push(0xff);
    out.push(marker);
    let len = (2 + body.len()) as u16;
    out.extend_from_slice(&len.to_be_bytes());
    out.extend_from_slice(body);
}

fn codes(bits: &[u8; 16], vals: &[u8]) -> [(u32, u32); 256] {
    let mut table = [(0u32, 0u32); 256];
    let mut code = 0u32;
    let mut k = 0usize;
    for n in 1..=16u32 {
        for _ in 0..bits[(n - 1) as usize] {
            table[vals[k] as usize] = (code, n);
            code += 1;
            k += 1;
        }
        code <<= 1;
    }
    table
}

pub fn header(w: u16, h: u16) -> Vec<u8> {
    let mut out = Vec::with_capacity(640);
    out.extend_from_slice(&[0xff, 0xd8]);
    seg(
        &mut out,
        0xe0,
        b"JFIF\x00\x01\x01\x00\x00\x01\x00\x01\x00\x00",
    );

    let mut q0 = [1u8; 65];
    q0[0] = 0x00;
    seg(&mut out, 0xdb, &q0);

    let mut q1 = [1u8; 65];
    q1[0] = 0x01;
    seg(&mut out, 0xdb, &q1);

    let mut sof = Vec::with_capacity(15);
    sof.push(8);
    sof.extend_from_slice(&h.to_be_bytes());
    sof.extend_from_slice(&w.to_be_bytes());
    sof.push(3);
    sof.extend_from_slice(&[1, 0x21, 0, 2, 0x11, 1, 3, 0x11, 1]);
    seg(&mut out, 0xc0, &sof);

    let mut dht = Vec::with_capacity(180);
    dht.push(0x00);
    dht.extend_from_slice(&DC_L_BITS);
    dht.extend_from_slice(&DC_L_VALS);
    seg(&mut out, 0xc4, &dht);

    dht.clear();
    dht.push(0x10);
    dht.extend_from_slice(&AC_L_BITS);
    dht.extend_from_slice(&AC_L_VALS);
    seg(&mut out, 0xc4, &dht);

    dht.clear();
    dht.push(0x01);
    dht.extend_from_slice(&DC_C_BITS);
    dht.extend_from_slice(&DC_C_VALS);
    seg(&mut out, 0xc4, &dht);

    dht.clear();
    dht.push(0x11);
    dht.extend_from_slice(&AC_C_BITS);
    dht.extend_from_slice(&AC_C_VALS);
    seg(&mut out, 0xc4, &dht);

    seg(&mut out, 0xda, &[3, 1, 0x00, 2, 0x11, 3, 0x11, 0, 63, 0]);
    out
}

pub fn layer(w: u16, h: u16, win: Option<(u32, u32, u32, u32)>) -> Vec<u8> {
    let dcl = codes(&DC_L_BITS, &DC_L_VALS);
    let dcc = codes(&DC_C_BITS, &DC_C_VALS);
    let eob_l = codes(&AC_L_BITS, &AC_L_VALS)[0];
    let eob_c = codes(&AC_C_BITS, &AC_C_VALS)[0];

    let (bx0, bx1, by0, by1) = match win {
        Some((x0, x1, y0, y1)) => (x0.div_ceil(8), x1 / 8, y0.div_ceil(8), y1 / 8),
        None => (0, 0, 0, 0),
    };

    let mut body = Vec::new();
    let mut acc: u32 = 0;
    let mut nb: u32 = 0;

    let mut put = |code: u32, n: u32| {
        acc = (acc << n) | code;
        nb += n;
        while nb >= 8 {
            nb -= 8;
            let b = ((acc >> nb) & 0xff) as u8;
            body.push(b);
            if b == 0xff {
                body.push(0);
            }
        }
        acc &= (1u32 << nb) - 1;
    };

    let mut pred: i32 = 0;
    let my_end = (h as u32).div_ceil(8);
    let mx_end = (w as u32).div_ceil(16);

    for my in 0..my_end {
        for mx in 0..mx_end {
            for bx in [2 * mx, 2 * mx + 1] {
                let dc: i32 = if bx >= bx0 && bx < bx1 && my >= by0 && my < by1 {
                    -1024
                } else {
                    1016
                };
                let v = dc - pred;
                pred = dc;
                if v == 0 {
                    let (c, n) = dcl[0];
                    put(c, n);
                } else {
                    let cat = (32 - v.unsigned_abs().leading_zeros()) as usize;
                    let (c, n) = dcl[cat];
                    put(c, n);
                    let bits = if v > 0 {
                        v as u32
                    } else {
                        (v + (1 << cat) - 1) as u32
                    };
                    put(bits, cat as u32);
                }
                put(eob_l.0, eob_l.1);
            }
            put(dcc[0].0, dcc[0].1);
            put(eob_c.0, eob_c.1);
            put(dcc[0].0, dcc[0].1);
            put(eob_c.0, eob_c.1);
        }
    }

    drop(put);
    if nb > 0 {
        let pad = 8 - nb;
        let b = (((acc << pad) | ((1u32 << pad) - 1)) & 0xff) as u8;
        body.push(b);
        if b == 0xff {
            body.push(0);
        }
    }

    let mut out = header(w, h);
    out.extend_from_slice(&body);
    out.extend_from_slice(&[0xff, 0xd9]);
    out
}

#[cfg(test)]
mod tests {
    use super::*;
    use sha2::{Digest, Sha256};

    #[test]
    fn frame_layer_starts_with_header_and_ends_with_eoi() {
        let jpg = layer(640, 480, Some((18, 621, 14, 466)));
        let hdr = header(640, 480);
        assert!(jpg.starts_with(&hdr));
        assert!(jpg.ends_with(&[0xff, 0xd9]));
        // Must match firmware/frames.py byte-for-byte
        let digest = format!("{:x}", Sha256::digest(&jpg));
        assert_eq!(
            digest,
            "04d3fb9d53631b66d95bfc37113780593b6750343ea565ab607073fa7193fde3"
        );
    }
}
