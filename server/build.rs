use std::env;
use std::path::PathBuf;

fn main() {
    let out_path = PathBuf::from(env::var("OUT_DIR").unwrap());
    bindgen::Builder::default()
        .header("../include/NutBlast.h")
        .ignore_functions()
        .ignore_methods()
        .generate()
        .expect("Unable to generate bindings")
        .write_to_file(out_path.join("c.rs"))
        .expect("Couldn't write bindings!");
}
