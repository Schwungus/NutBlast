#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/mutex.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/defs.hpp>
#include <godot_cpp/godot.hpp>

#include <gdextension_interface.h>

#include <NutBlast.h>

#include "NutBlast-godot.hpp"

static void nb_logger(NutBlast_LogLevel level, const char* line) {
    switch (level) {
    case NB_LogError:
        godot::print_error(line);
        break;
    default:
        godot::print_line(line);
        break;
    }
}

// TODO: implement lobby listing and searching for `host` and `join` to make any sense.

godot::Error NutBlastPeer::join(NutBlast_LobbyID lobby_id) {
    NutBlast_Join(lobby_id);
    return godot::Error::OK;
}

godot::Error NutBlastPeer::host(int max_players, bool unlisted) {
    NutBlast_Host({.max_players = max_players, .unlisted = unlisted});
    return godot::Error::OK;
}

godot::Error NutBlastPeer::idgaf(int max_players, bool unlisted) {
    NutBlast_IDGAF({.max_players = max_players, .unlisted = unlisted});
    return godot::Error::OK;
}

bool NutBlastPeer::is_connecting() const {
    return NutBlast_IsConnecting();
}

bool NutBlastPeer::is_online() const {
    return NutBlast_IsOnline();
}

bool NutBlastPeer::is_ready() const {
    return NutBlast_IsReady();
}

NutBlast_PlayerID NutBlastPeer::get_our_id() const {
    return NutBlast_GetPlayerID();
}

NutBlast_PlayerID NutBlastPeer::get_master() const {
    return NutBlast_GetMasterID();
}

bool NutBlastPeer::is_master() const {
    return get_master() == get_our_id();
}

class PeerMap {
    godot::AHashMap<NutBlast_PlayerID, int> peers;
    int peer_counter = 1;

  public:
    NutBlast_PlayerID get(int peer) {
        return peers.get(peer);
    }

    void add(NutBlast_PlayerID id) {
        peers.insert(id, peer_counter++);
    }

    void remove(NutBlast_PlayerID id) {
        peers.erase(id);
    }

    void reset() {
        peers.clear();
        peer_counter = 1;
    }
};

static PeerMap& get_peers() {
    static PeerMap peer_map;
    return peer_map;
}

NutBlastPeer::NutBlastPeer() {}

void NutBlastPeer::_close() {
    NutBlast_Disconnect();
}

void NutBlastPeer::_disconnect_peer(int p_peer, bool p_force) {
    // TODO: implement.
}

void NutBlastPeer::_poll() {
    NutBlast_Update();
}

NutBlastSingleton::NutBlastSingleton() {
    NutBlast_SetLogger(nb_logger);
    NutBlast_SetLogLevel(NB_LogInfo);

    NutBlast_OnPlayerJoined([](NutBlast_PlayerID id) {
        get_peers().add(id);
    });

    NutBlast_OnPlayerLeft([](NutBlast_PlayerID id, NutBlast_Reason) {
        get_peers().remove(id);
    });

    NutBlast_OnDisconnected([](NutBlast_Reason) {
        get_peers().reset();
    });
}

NutBlastSingleton::~NutBlastSingleton() {
    NutBlast_Cleanup();
}

void NutBlastSingleton::init(const godot::String& game_id, int max_channels) {
    NutBlast_Init({
        .game_id = game_id.ascii().get_data(),
        .max_channels = static_cast<NutBlast_ChannelID>(max_channels),
    });
}

void NutBlastPeer::_bind_methods() {
    using namespace godot;

    ClassDB::bind_method(D_METHOD("join", "lobby_id"), &NutBlastPeer::join);
    ClassDB::bind_method(D_METHOD("host", "max_players", "unlisted"), &NutBlastPeer::host);
    ClassDB::bind_method(D_METHOD("idgaf", "max_players", "unlisted"), &NutBlastPeer::idgaf);

    ClassDB::bind_method(D_METHOD("is_connecting"), &NutBlastPeer::is_connecting);
    ClassDB::bind_method(D_METHOD("is_online"), &NutBlastPeer::is_online);
    ClassDB::bind_method(D_METHOD("is_ready"), &NutBlastPeer::is_ready);

    ClassDB::bind_method(D_METHOD("get_our_id"), &NutBlastPeer::get_our_id);
    ClassDB::bind_method(D_METHOD("get_master"), &NutBlastPeer::get_master);

    ClassDB::bind_method(D_METHOD("is_master"), &NutBlastPeer::is_master);
}

void NutBlastSingleton::_bind_methods() {
    using namespace godot;

    ClassDB::bind_method(D_METHOD("init", "game_id", "max_channels"), &NutBlastSingleton::init);
}

static NutBlastSingleton* singleton = nullptr;

static void initialize(godot::ModuleInitializationLevel p_level) {
    using namespace godot;

    if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE)
        return;

    ClassDB::register_class<NutBlastPeer>();

    ClassDB::register_class<NutBlastSingleton>();
    singleton = memnew(NutBlastSingleton);
    Engine::get_singleton()->register_singleton("NutBlast", singleton);
}

static void terminate(godot::ModuleInitializationLevel p_level) {
    using namespace godot;

    if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE)
        return;

    Engine::get_singleton()->unregister_singleton("NutBlast");
    memdelete(singleton);
    singleton = nullptr;
}

extern "C" GDExtensionBool GDE_EXPORT NutBlast_godot_init(GDExtensionInterfaceGetProcAddress p_get_proc_address,
    GDExtensionClassLibraryPtr p_library, GDExtensionInitialization* r_initialization) {
    using namespace godot;

    GDExtensionBinding::InitObject init_obj(p_get_proc_address, p_library, r_initialization);
    init_obj.register_initializer(initialize);
    init_obj.register_terminator(terminate);
    init_obj.set_minimum_library_initialization_level(MODULE_INITIALIZATION_LEVEL_SCENE);

    return init_obj.init();
}
