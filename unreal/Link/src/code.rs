// SPDX-License-Identifier: GPL-3.0-or-later
//! The code friends type. It's all they need: both sides work out the host's
//! key from it, so no server has to keep a list of games. As Jim Smith has it
//! (native/link/src/code.rs), but with a salt of our own: a code of his game
//! leads nowhere in this one.

use argon2::{Algorithm, Argon2, Params, Version};

/// No vowels, so no words by accident; nothing easily misread (0/O, 1/I/L).
const LETTERS: &[u8; 28] = b"23456789BCDFGHJKMNPQRSTVWXYZ";
/// 28^10 is about 48 bits, and each guess costs a slow hash.
pub const LENGTH: usize = 10;
const SALT: &[u8] = b"demo-hill/unreal/code/1";

/// A new random code, or None if the system has no randomness to give.
pub fn generate() -> Option<String> {
    let mut code = String::with_capacity(LENGTH);
    while code.len() < LENGTH {
        let mut byte = [0u8; 1];
        getrandom::fill(&mut byte).ok()?;
        // 252 is the largest multiple of 28 in a byte: past it would favour
        // the first letters.
        if byte[0] < 252 {
            code.push(LETTERS[byte[0] as usize % LETTERS.len()] as char);
        }
    }
    Some(code)
}

/// The bare code from what somebody typed, or None if it can't be one.
pub fn clean(typed: &str) -> Option<String> {
    let mut code = String::with_capacity(LENGTH);
    for letter in typed.chars() {
        if letter.is_whitespace() || letter == '-' {
            continue;
        }
        let letter = letter.to_ascii_uppercase();
        if code.len() == LENGTH || !letter.is_ascii() || !LETTERS.contains(&(letter as u8)) {
            return None;
        }
        code.push(letter);
    }
    (code.len() == LENGTH).then_some(code)
}

/// The host's secret key. Slow on purpose (64 MiB, 3 passes).
pub fn key(code: &str) -> Option<[u8; 32]> {
    let mut key = [0u8; 32];
    let params = Params::new(64 * 1024, 3, 1, Some(key.len())).ok()?;
    Argon2::new(Algorithm::Argon2id, Version::V0x13, params)
        .hash_password_into(code.as_bytes(), SALT, &mut key)
        .ok()?;
    Some(key)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_new_code_is_accepted_as_typed() {
        let code = generate().unwrap();
        assert_eq!(clean(&code), Some(code.clone()));
        assert_ne!(generate(), Some(code));
    }

    #[test]
    fn dashes_spaces_and_small_letters_are_fine() {
        assert_eq!(clean(" bcdfg-23456 ").as_deref(), Some("BCDFG23456"));
    }

    #[test]
    fn addresses_and_wrong_lengths_are_not_codes() {
        for typed in ["", "BCDFG2345", "BCDFG234567", "192.168.1.20", "mycomputer", "BCDFG-2345\u{e9}"] {
            assert_eq!(clean(typed), None, "{typed}");
        }
    }

    #[test]
    fn the_same_code_gives_the_same_key_and_another_does_not() {
        assert_eq!(key("BCDFG23456"), key("BCDFG23456"));
        assert_ne!(key("BCDFG23456"), key("BCDFG23457"));
    }
}
