// boutta fill this in with genai ☹️

#![allow(non_upper_case_globals)]
#![allow(non_camel_case_types)]
#![allow(non_snake_case)]

include!(concat!(env!("OUT_DIR"), "/bindings.rs"));

use std::ffi::{CString, NulError};

#[cfg(test)]
mod tests;

pub const MAX_PLAYERS: usize = NUTBLAST_MAX_PLAYERS as _;
pub const MAX_FIELDS: usize = NUTBLAST_MAX_FIELDS as _;

pub struct PlayerId(pub u64);

pub struct LobbyId(pub u64);

pub struct InitOptions {
    pub game_id: String,
    pub max_channels: usize,
}

#[derive(Default)]
pub struct HostOptions {}

pub fn init(opts: InitOptions) -> Result<(), NulError> {
    let game_id = CString::new(opts.game_id)?;

    unsafe {
        NutBlast_Init(NutBlast_InitOptions {
            game_id: game_id.as_ptr() as *const i8,
            max_channels: opts.max_channels as u8,
        });
    };

    Ok(())
}

pub fn cleanup() {
    unsafe { NutBlast_Cleanup() };
}

pub fn update() {
    unsafe { NutBlast_Update() };
}
