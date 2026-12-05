use super as nutblast;

#[test]
fn basic() {
    let _ = nutblast::init(nutblast::InitOptions {
        game_id: String::from("NutBlast Test (Rust)"),
        max_channels: 1,
    });

    // nutblast::idgaf(nutblast::HostOptions::default());
    nutblast::update();

    nutblast::cleanup();
}
