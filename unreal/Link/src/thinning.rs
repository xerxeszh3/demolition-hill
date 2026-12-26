// SPDX-License-Identifier: GPL-3.0-or-later
//! The free relays slow down a connection that sends too much, and what waits
//! there arrives seconds late. The limit isn't published, but the round trip
//! shows when a queue builds up: then some of the big packets, which are
//! positions that go out of date anyway, are left out until it has drained.
//! As Jim Smith has it (native/link/src/thinning.rs).

use std::time::Duration;

/// Smaller ones (controls, acknowledgements) always go.
const BIG: usize = 200;
/// Extra delay (s) at which packets begin to be left out, and at which the most are.
const SLOW: f64 = 0.03;
const VERY_SLOW: f64 = 0.18;
const MOST: f64 = 0.9;

#[derive(Default)]
pub struct Thinner {
    quickest: Option<f64>,
    owed: f64,
}

impl Thinner {
    /// Whether to send a packet of `length` bytes, given the round trip now.
    pub fn passes(&mut self, length: usize, round_trip: Duration) -> bool {
        let now = round_trip.as_secs_f64();
        let quickest = self.quickest.map_or(now, |q| q.min(now));
        self.quickest = Some(quickest);
        if length < BIG {
            return true;
        }
        let share = ((now - quickest - SLOW) / (VERY_SLOW - SLOW)).clamp(0.0, MOST);
        // Evenly spread, not by chance: no long gaps.
        self.owed += share;
        if self.owed >= 1.0 {
            self.owed -= 1.0;
            return false;
        }
        true
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn sent_of_100(thinner: &mut Thinner, length: usize, ms: u64) -> usize {
        (0..100).filter(|_| thinner.passes(length, Duration::from_millis(ms))).count()
    }

    #[test]
    fn everything_goes_while_the_round_trip_is_steady() {
        let mut thinner = Thinner::default();
        assert_eq!(sent_of_100(&mut thinner, 550, 80), 100);
        assert_eq!(sent_of_100(&mut thinner, 550, 100), 100);
    }

    #[test]
    fn a_growing_queue_thins_big_packets_but_never_small_ones() {
        let mut thinner = Thinner::default();
        thinner.passes(550, Duration::from_millis(80));
        let some = sent_of_100(&mut thinner, 550, 180);
        let few = sent_of_100(&mut thinner, 550, 2000);
        assert!((30..80).contains(&some), "{some}");
        assert!((8..15).contains(&few), "{few}");
        assert_eq!(sent_of_100(&mut thinner, 60, 2000), 100);
    }
}
