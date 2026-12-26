// SPDX-License-Identifier: GPL-3.0-or-later
//! The game's packets go up to about 1400 bytes; a datagram on the way often
//! has room for 1160 or so. Bigger ones travel as two pieces. As Jim Smith has
//! it (native/link/src/pieces.rs).

use bytes::{BufMut, Bytes, BytesMut};

const HEADER: usize = 2; // packet number, which piece
const WHOLE: u8 = 0;
const FIRST: u8 = 1;
const SECOND: u8 = 2;
/// Halves waiting for their other half; the oldest go first.
const WAITING: usize = 32;

#[derive(Default)]
pub struct Splitter {
    next: u8,
}

impl Splitter {
    /// `packet` as one or two datagrams of at most `room` bytes. Empty if it
    /// doesn't fit in two: it's lost, as any packet may be.
    pub fn split(&mut self, packet: &[u8], room: usize) -> Vec<Bytes> {
        let room = room.saturating_sub(HEADER);
        let number = self.next;
        self.next = self.next.wrapping_add(1);
        if packet.len() <= room {
            return vec![piece(number, WHOLE, packet)];
        }
        if packet.len() > room * 2 {
            return Vec::new();
        }
        let (first, second) = packet.split_at(packet.len().div_ceil(2));
        vec![piece(number, FIRST, first), piece(number, SECOND, second)]
    }
}

fn piece(number: u8, which: u8, data: &[u8]) -> Bytes {
    let mut out = BytesMut::with_capacity(HEADER + data.len());
    out.put_u8(number);
    out.put_u8(which);
    out.put_slice(data);
    out.freeze()
}

#[derive(Default)]
pub struct Joiner {
    waiting: std::collections::VecDeque<(u8, u8, Bytes)>,
}

impl Joiner {
    /// The packet this datagram completes, if it does. Anything malformed is
    /// ignored: it comes from the network.
    pub fn join(&mut self, datagram: Bytes) -> Option<Bytes> {
        if datagram.len() < HEADER {
            return None;
        }
        let (number, which) = (datagram[0], datagram[1]);
        let data = datagram.slice(HEADER..);
        match which {
            WHOLE => Some(data),
            FIRST | SECOND => {
                let other = FIRST + SECOND - which;
                let found = self.waiting.iter().position(|w| w.0 == number && w.1 == other);
                let Some((_, _, half)) = found.and_then(|at| self.waiting.remove(at)) else {
                    if self.waiting.len() == WAITING {
                        self.waiting.pop_front();
                    }
                    self.waiting.push_back((number, which, data));
                    return None;
                };
                let (first, second) = if which == SECOND { (half, data) } else { (data, half) };
                let mut whole = BytesMut::with_capacity(first.len() + second.len());
                whole.put(first);
                whole.put(second);
                Some(whole.freeze())
            }
            _ => None,
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn packet(length: usize) -> Vec<u8> {
        (0..length).map(|i| i as u8).collect()
    }

    #[test]
    fn a_small_packet_travels_whole() {
        let sent = Splitter::default().split(&packet(500), 1162);
        assert_eq!(sent.len(), 1);
        assert_eq!(Joiner::default().join(sent[0].clone()).unwrap(), packet(500));
    }

    #[test]
    fn a_big_one_comes_back_together_in_either_order() {
        let sent = Splitter::default().split(&packet(1400), 1162);
        assert_eq!(sent.len(), 2);
        assert!(sent.iter().all(|d| d.len() <= 1162));
        for order in [[0, 1], [1, 0]] {
            let mut joiner = Joiner::default();
            assert_eq!(joiner.join(sent[order[0]].clone()), None);
            assert_eq!(joiner.join(sent[order[1]].clone()).unwrap(), packet(1400));
        }
    }

    #[test]
    fn halves_of_different_packets_never_mix() {
        let mut splitter = Splitter::default();
        let one = splitter.split(&packet(1400), 1162);
        let two = splitter.split(&packet(1300), 1162);
        let mut joiner = Joiner::default();
        assert_eq!(joiner.join(one[0].clone()), None);
        assert_eq!(joiner.join(two[1].clone()), None);
        assert_eq!(joiner.join(two[0].clone()).unwrap(), packet(1300));
    }

    #[test]
    fn lost_halves_do_not_pile_up() {
        let mut splitter = Splitter::default();
        let mut joiner = Joiner::default();
        for _ in 0..1000 {
            joiner.join(splitter.split(&packet(1400), 1162)[0].clone());
        }
        assert_eq!(joiner.waiting.len(), WAITING);
    }

    #[test]
    fn what_is_too_big_or_malformed_is_dropped() {
        assert!(Splitter::default().split(&packet(3000), 1162).is_empty());
        for bad in [&b""[..], &b"\x01"[..], &b"\x01\x07abc"[..]] {
            assert_eq!(Joiner::default().join(Bytes::copy_from_slice(bad)), None);
        }
    }
}
