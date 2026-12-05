// mostly ai-generated ☹️ but sanity-checked by nonk 😕 fuck nonk

use std::env;
use std::path::PathBuf;

fn main() {
    let target_os = env::var("CARGO_CFG_TARGET_OS").unwrap();
    let target_env = env::var("CARGO_CFG_TARGET_ENV").unwrap();

    let mut cmake_cfg = cmake::Config::new("..");
    cmake_cfg.define("NUTBLAST_BUILD_TEST", "OFF");

    if target_os == "emscripten" {
        let emsdk = env::var("EMSDK")
            .expect("EMSDK environment variable must be set when targeting emscripten");
        let toolchain = PathBuf::from(&emsdk)
            .join("upstream/emscripten/cmake/Modules/Platform/Emscripten.cmake");
        cmake_cfg.define("CMAKE_TOOLCHAIN_FILE", toolchain);
    }

    let out_dir = PathBuf::from(env::var("OUT_DIR").unwrap());
    let fc_cache = out_dir
        .ancestors()
        .nth(3)
        .map(|target_dir| target_dir.join("nutblast-fetchcontent-cache"))
        .unwrap_or_else(|| out_dir.join("nutblast-fetchcontent-cache"));

    cmake_cfg.define("FETCHCONTENT_BASE_DIR", &fc_cache);

    let dst = cmake_cfg.build();

    let lib_dir = dst.join("lib");
    println!("cargo:rustc-link-search=native={}", lib_dir.display());
    println!("cargo:rustc-link-lib=static=NutBlast");

    for entry in std::fs::read_dir(&lib_dir).unwrap().flatten() {
        let path = entry.path();

        if path.extension().and_then(|s| s.to_str()) == Some("a")
            || path.extension().and_then(|s| s.to_str()) == Some("lib")
        {
            let stem = path.file_stem().unwrap().to_str().unwrap();
            let name = stem.strip_prefix("lib").unwrap_or(stem);

            if name != "NutBlast" && !name.ends_with(".dll") {
                println!("cargo:rustc-link-lib=static={}", name);
            }
        }
    }

    match target_os.as_str() {
        "linux" => println!("cargo:rustc-link-lib=dylib=stdc++"),
        "windows" if target_env == "gnu" => {
            println!("cargo:rustc-link-lib=dylib=stdc++");
        }
        "emscripten" => {
            println!("cargo:rustc-link-lib=c++");
        }
        _ => {}
    }

    println!("cargo:rerun-if-changed=../include/NutBlast.h");
    println!("cargo:rerun-if-changed=../CMakeLists.txt");

    let mut builder = bindgen::Builder::default()
        .header("../include/NutBlast.h")
        .clang_arg(format!("-I{}/include", dst.display()))
        .clang_arg("-I../include")
        .allowlist_function("NutBlast_.*")
        .allowlist_type("NutBlast_.*")
        .allowlist_var("NUTBLAST_.*")
        .parse_callbacks(Box::new(bindgen::CargoCallbacks::new()));

    if target_os == "emscripten" {
        let emsdk = env::var("EMSDK").unwrap();
        let sysroot = PathBuf::from(&emsdk).join("upstream/emscripten/cache/sysroot");
        builder = builder
            .clang_arg("--target=wasm32-unknown-emscripten")
            .clang_arg(format!("--sysroot={}", sysroot.display()))
            .clang_arg("-fvisibility=default");
    }

    let bindings = builder.generate().expect("Unable to generate bindings");

    let out_path = PathBuf::from(env::var("OUT_DIR").unwrap());
    bindings
        .write_to_file(out_path.join("bindings.rs"))
        .expect("Couldn't write bindings!");
}
