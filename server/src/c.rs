#[allow(non_upper_case_globals, non_camel_case_types, dead_code)]
mod internal {
    include!(concat!(env!("OUT_DIR"), "/c.rs"));
}

pub const MAX_PLAYERS: usize = internal::NUTBLAST_MAX_PLAYERS as _;
pub const MAX_FIELDS: usize = internal::NUTBLAST_MAX_FIELDS as _;
pub const FIELD_NAME_MAX: usize = internal::NUTBLAST_FIELD_NAME_MAX as _;
pub const FIELD_VALUE_MAX: usize = internal::NUTBLAST_FIELD_VALUE_MAX as _;
