//! Packed sections: a section's palette numbers as the list of numbers it uses, then runs of equal numbers in the
//! section's order (x fastest, then z, then y), all as variable-length integers. Generated land is layered, so a
//! solid section packs to a few bytes and a surface section to a few hundred, under the 992 bytes above which
//! SpacetimeDB stores a value as a separate file in every snapshot.
//!
//! The format: one byte, [`FORMAT`]; the palette's length; each palette number; then pairs of run length (at least
//! 1) and palette index until the runs cover every block.

use std::fmt;

/// The first byte of every packing. A new layout gets a new number, so old packings stay readable.
pub const FORMAT: u8 = 1;

/// Why bytes are not a packing of the expected number of blocks.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct PackError(String);

impl fmt::Display for PackError {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        formatter.write_str(&self.0)
    }
}

impl std::error::Error for PackError {}

fn error(message: impl Into<String>) -> PackError {
    PackError(message.into())
}

/// Packs palette numbers. The palette lists numbers in the order they first appear.
pub fn pack(blocks: &[u16]) -> Vec<u8> {
    let mut palette: Vec<u16> = Vec::new();
    let mut runs: Vec<(u32, u32)> = Vec::new();
    for &block in blocks {
        let index = match palette.iter().position(|&entry| entry == block) {
            Some(index) => index,
            None => {
                palette.push(block);
                palette.len() - 1
            }
        } as u32;
        match runs.last_mut() {
            Some((length, last)) if *last == index => *length += 1,
            _ => runs.push((1, index)),
        }
    }
    let mut out = vec![FORMAT];
    write_varint(&mut out, palette.len() as u32);
    for &entry in &palette {
        write_varint(&mut out, u32::from(entry));
    }
    for (length, index) in runs {
        write_varint(&mut out, length);
        write_varint(&mut out, index);
    }
    out
}

/// Unpacks exactly `len` palette numbers, refusing bytes that are not such a packing: another format, a cut or
/// overlong run, a palette index past the palette, or bytes left over.
pub fn unpack(packed: &[u8], len: usize) -> Result<Vec<u16>, PackError> {
    let mut reader = Reader::open(packed)?;
    let mut blocks = Vec::with_capacity(len);
    while blocks.len() < len {
        if reader.at_end() {
            return Err(error(format!("the runs cover {} of {len} blocks", blocks.len())));
        }
        let (length, block) = reader.run()?;
        if length > len - blocks.len() {
            return Err(error(format!("runs cover more than {len} blocks")));
        }
        blocks.resize(blocks.len() + length, block);
    }
    if !reader.at_end() {
        return Err(error(format!("bytes left after {len} blocks")));
    }
    Ok(blocks)
}

/// The palette number at `index`, walking the runs without unpacking; `None` past the last run or when the bytes are
/// not a packing.
pub fn get(packed: &[u8], index: usize) -> Option<u16> {
    let mut reader = Reader::open(packed).ok()?;
    let mut start = 0usize;
    loop {
        let (length, block) = reader.run().ok()?;
        start = start.checked_add(length)?;
        if index < start {
            return Some(block);
        }
    }
}

struct Reader<'a> {
    bytes: &'a [u8],
    at: usize,
    palette: Vec<u16>,
}

impl<'a> Reader<'a> {
    fn open(bytes: &'a [u8]) -> Result<Self, PackError> {
        match bytes.first() {
            Some(&FORMAT) => {}
            Some(other) => return Err(error(format!("packing format {other} is not {FORMAT}"))),
            None => return Err(error("no bytes")),
        }
        let mut reader = Self { bytes, at: 1, palette: Vec::new() };
        let count = reader.varint()? as usize;
        if count > bytes.len() {
            return Err(error(format!("a palette of {count} numbers cannot fit in {} bytes", bytes.len())));
        }
        for _ in 0..count {
            let number = reader.varint()?;
            reader.palette.push(u16::try_from(number).map_err(|_| error(format!("palette number {number} is too big")))?);
        }
        Ok(reader)
    }

    fn run(&mut self) -> Result<(usize, u16), PackError> {
        let length = self.varint()?;
        if length == 0 {
            return Err(error("a run of no blocks"));
        }
        let index = self.varint()? as usize;
        let block = *self.palette.get(index).ok_or_else(|| error(format!("palette index {index} is past the palette")))?;
        Ok((length as usize, block))
    }

    fn varint(&mut self) -> Result<u32, PackError> {
        let mut value = 0u64;
        for shift in [0, 7, 14, 21, 28] {
            let byte = *self.bytes.get(self.at).ok_or_else(|| error("the bytes end inside a number"))?;
            self.at += 1;
            value |= u64::from(byte & 0x7f) << shift;
            if byte & 0x80 == 0 {
                return u32::try_from(value).map_err(|_| error("a number past 32 bits"));
            }
        }
        Err(error("a number past 32 bits"))
    }

    fn at_end(&self) -> bool {
        self.at == self.bytes.len()
    }
}

fn write_varint(out: &mut Vec<u8>, mut value: u32) {
    while value >= 0x80 {
        out.push((value as u8) | 0x80);
        value >>= 7;
    }
    out.push(value as u8);
}
