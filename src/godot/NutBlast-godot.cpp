#include <gdextension_interface.h>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/mutex.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/defs.hpp>
#include <godot_cpp/godot.hpp>
#include <godot_cpp/variant/string_name.hpp>

#include <NutBlast-godot.hpp>
#include <NutBlast.h>

void NutBlastPeer::idgaf(int max_players, bool unlisted) {
    NutBlast_IDGAF({.max_players = max_players, .unlisted = unlisted});
}

// TODO: implement lobby listing and searching for `host` and `join` to make any sense.

void NutBlastPeer::join(NutBlast_LobbyID lobby_id) {
    NutBlast_Join(lobby_id);
}

void NutBlastPeer::host(int max_players, bool unlisted) {
    NutBlast_Host({.max_players = max_players, .unlisted = unlisted});
}

bool NutBlastSingleton::is_connecting() const {
    return NutBlast_IsConnecting();
}

bool NutBlastSingleton::is_online() const {
    return NutBlast_IsOnline();
}

bool NutBlastSingleton::is_ready() const {
    return NutBlast_IsReady();
}

// BEGIN LLM SLOP
static inline int32_t birth2godot(NutBlast_Nanos birth) {
    uint64_t x = static_cast<uint64_t>(birth);
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    x = x ^ (x >> 31);

    // [2, INT32_MAX] — never 0 (broadcast), never 1 (TARGET_PEER_SERVER)
    return static_cast<int32_t>((x % static_cast<uint64_t>(INT32_MAX - 1)) + 2);
}
// END LLM SLOP

static inline int32_t nb2godot(NutBlast_PlayerID id) {
    return birth2godot(NutBlast_GetPlayerBirth(id));
}

int NutBlastPeer::_get_unique_id() const {
    return nb2godot(NutBlast_GetPlayerID());
}

int NutBlastSingleton::get_player_id() const {
    return nb2godot(NutBlast_GetPlayerID());
}

int NutBlastSingleton::get_master() const {
    return nb2godot(NutBlast_GetMasterID());
}

bool NutBlastSingleton::is_master() const {
    return get_master() == get_player_id();
}

bool NutBlastSingleton::is_relayed(int peer) const {
    for (auto ptr = NutBlast_ListPlayers(); *ptr; ptr++)
        if (nb2godot(*ptr) == peer)
            return NutBlast_IsPlayerConnectionRelayed(*ptr);

    return false;
}

static NutBlastPeer* UNSAFE_PEER = nullptr;

template <auto Reg, auto Fn> static constexpr auto wrap_on() {
    Reg([](auto... args) {
        if (UNSAFE_PEER != nullptr)
            Fn(args...);
    });
}

NutBlastPeer::NutBlastPeer() {}

void NutBlastPeer::_close() {
    UNSAFE_PEER = nullptr;
    NutBlast_Disconnect();
}

void NutBlastPeer::_disconnect_peer(int p_peer, bool) {
    if (p_peer == _get_unique_id())
        _close();
}

void NutBlastPeer::_poll() {
    UNSAFE_PEER = this;

    wrap_on<NutBlast_OnReady, []() {
        UNSAFE_PEER->emit_signal("p2p_ready");
    }>();

    wrap_on<NutBlast_OnPlayerJoined, [](NutBlast_PlayerID id) {
        UNSAFE_PEER->emit_signal("peer_connected", nb2godot(id));
    }>();

    wrap_on<NutBlast_OnPlayerLeft, [](NutBlast_PlayerID id, NutBlast_Reason) {
        UNSAFE_PEER->emit_signal("peer_disconnected", nb2godot(id));
    }>();

    wrap_on<NutBlast_OnMasterChanged, [](NutBlast_PlayerID id) {
        UNSAFE_PEER->emit_signal("master_changed", nb2godot(id));
    }>();

    NutBlast_Update();

    UNSAFE_PEER = nullptr;
    NutBlast_OnMasterChanged(nullptr);
    NutBlast_OnPlayerLeft(nullptr);
    NutBlast_OnPlayerJoined(nullptr);
    NutBlast_OnReady(nullptr);

    for (NutBlast_ChannelID channel = 0; channel < NUTBLAST_MAX_CHANNELS; channel++) {
        NutBlast_Message msg = {0};

        while (NutBlast_NextMessage(channel, &msg)) {
            if (!NutBlast_IsPlayerInLobby(msg.from))
                continue;

            std::vector<uint8_t> data(msg.size);

            for (size_t i = 0; i < msg.size; i++)
                data[i] = msg.data[i];

            incoming.push_back({
                .data = std::move(data),
                .channel = channel,
                .from = nb2godot(msg.from),
            });
        }
    }
}

int NutBlastPeer::_get_available_packet_count() const {
    return static_cast<int>(incoming.size());
}

godot::Error NutBlastPeer::_get_packet(const uint8_t** r_buffer, int32_t* r_buffer_size) {
    if (incoming.empty()) {
        *r_buffer = nullptr;
        *r_buffer_size = 0;
        return godot::ERR_UNAVAILABLE;
    } else {
        current_packet = incoming.front();
        incoming.pop_front();

        *r_buffer = current_packet.data.data();
        *r_buffer_size = static_cast<int32_t>(current_packet.data.size());

        return godot::Error::OK;
    }
}

int NutBlastPeer::_get_packet_peer() const {
    return incoming.empty() ? 0 : incoming.front().from;
}

int NutBlastPeer::_get_packet_channel() const {
    return incoming.empty() ? 0 : incoming.front().channel;
}

godot::Error NutBlastPeer::_put_packet(const uint8_t* p_buffer, int32_t p_buffer_size) {
    // LLM slop note:

    // Resolve target_peer:
    //   TARGET_PEER_BROADCAST (0) -> all connected peers
    //   TARGET_PEER_SERVER    (1) -> the server peer
    //   positive              -> that specific peer
    //   negative              -> all peers except abs(peer)
    //
    // Then call your WebRTC transport:
    //
    // return transport_send(
    //     target_peer,
    //     p_buffer,
    //     static_cast<size_t>(p_buffer_size),
    //     transfer_channel,
    //     transfer_mode
    // );

    if (target_peer == TARGET_PEER_SERVER)
        return godot::ERR_DOES_NOT_EXIST;

    for (const NutBlast_PlayerID* ptr = NutBlast_ListPlayers(); *ptr; ptr++) {
        const auto peer = nb2godot(*ptr);

        if (peer == _get_unique_id())
            continue;

        if (target_peer != TARGET_PEER_BROADCAST) {
            if (target_peer < TARGET_PEER_BROADCAST && peer == -target_peer)
                continue;

            if (target_peer > TARGET_PEER_SERVER && peer != target_peer)
                continue;
        }

        NutBlast_Send({
            .channel = static_cast<NutBlast_ChannelID>(transfer_channel),
            .to = *ptr,
            .data = p_buffer,
            .size = static_cast<size_t>(p_buffer_size),
            .reliable = transfer_mode == TRANSFER_MODE_RELIABLE,
        });
    }

    return godot::OK;
}

void NutBlastPeer::_set_target_peer(int p_peer) {
    target_peer = p_peer;
}

int NutBlastPeer::_get_transfer_channel() const {
    return transfer_channel;
}

godot::MultiplayerPeer::TransferMode NutBlastPeer::_get_transfer_mode() const {
    return transfer_mode;
}

void NutBlastPeer::_set_transfer_channel(int p_channel) {
    if (p_channel >= 0 && p_channel < NUTBLAST_MAX_CHANNELS)
        transfer_channel = p_channel;
    else
        godot::print_error("Invalid transfer channel");
}

void NutBlastPeer::_set_transfer_mode(godot::MultiplayerPeer::TransferMode p_mode) {
    transfer_mode = p_mode;
}

godot::MultiplayerPeer::TransferMode NutBlastPeer::_get_packet_mode() const {
    return transfer_mode;
}

godot::MultiplayerPeer::ConnectionStatus NutBlastPeer::_get_connection_status() const {
    using godot::MultiplayerPeer;

    if (NutBlast_IsReady())
        return ConnectionStatus::CONNECTION_CONNECTED;
    else if (NutBlast_IsOnline() || NutBlast_IsConnecting())
        return ConnectionStatus::CONNECTION_CONNECTING;
    else
        return ConnectionStatus::CONNECTION_DISCONNECTED;
}

bool NutBlastPeer::_is_server() const {
    return false;
}

int NutBlastPeer::_get_max_packet_size() const {
    return NUTBLAST_MAX_MESSAGE_SIZE;
}

void NutBlastSingleton::init(const godot::String& game_id) {
    NutBlast_SetLogLevel(NB_LogInfo);

    NutBlast_SetLogger([](NutBlast_LogLevel level, const char* line) {
        switch (level) {
        case NB_LogError:
            godot::print_error(line);
            break;
        default:
            godot::print_line(line);
            break;
        }
    });

    NutBlast_Init({
        .game_id = game_id.ascii().get_data(),
        .max_channels = NUTBLAST_MAX_CHANNELS,
    });
}

godot::String NutBlastSingleton::get_field_lobby_name() const {
    return NUTBLAST_FIELD_LOBBY_NAME;
}

godot::String NutBlastSingleton::get_field_player_name() const {
    return NUTBLAST_FIELD_PLAYER_NAME;
}

void NutBlastPeer::_bind_methods() {
    using namespace godot;

    ClassDB::add_signal("NutBlastPeer", godot::MethodInfo("p2p_ready"));
    ClassDB::add_signal("NutBlastPeer", godot::MethodInfo("master_changed"));

    ClassDB::bind_method(D_METHOD("join", "lobby_id"), &NutBlastPeer::join);
    ClassDB::bind_method(D_METHOD("host", "max_players", "unlisted"), &NutBlastPeer::host, DEFVAL(false));
    ClassDB::bind_method(D_METHOD("idgaf", "max_players", "unlisted"), &NutBlastPeer::idgaf, DEFVAL(false));
}

void NutBlastSingleton::_bind_methods() {
    using namespace godot;

    ClassDB::bind_method(D_METHOD("init", "game_id"), &NutBlastSingleton::init);

    ClassDB::bind_method(D_METHOD("get_field_lobby_name"), &NutBlastSingleton::get_field_lobby_name);
    ADD_PROPERTY(PropertyInfo(Variant::STRING, "FIELD_LOBBY_NAME"), "", "get_field_lobby_name");

    ClassDB::bind_method(D_METHOD("get_field_player_name"), &NutBlastSingleton::get_field_player_name);
    ADD_PROPERTY(PropertyInfo(Variant::STRING, "FIELD_PLAYER_NAME"), "", "get_field_player_name");

    ClassDB::bind_method(D_METHOD("is_connecting"), &NutBlastSingleton::is_connecting);
    ClassDB::bind_method(D_METHOD("is_online"), &NutBlastSingleton::is_online);
    ClassDB::bind_method(D_METHOD("is_ready"), &NutBlastSingleton::is_ready);

    ClassDB::bind_method(D_METHOD("get_player_id"), &NutBlastSingleton::get_player_id);
    ADD_PROPERTY(PropertyInfo(Variant::INT, "player_id"), "", "get_player_id");

    ClassDB::bind_method(D_METHOD("get_master"), &NutBlastSingleton::get_master);
    ADD_PROPERTY(PropertyInfo(Variant::INT, "master"), "", "get_master");

    ClassDB::bind_method(D_METHOD("is_master"), &NutBlastSingleton::is_master);
    ClassDB::bind_method(D_METHOD("is_relayed", "peer"), &NutBlastSingleton::is_relayed);
}

static NutBlastSingleton* singleton = nullptr;

static void initialize(godot::ModuleInitializationLevel p_level) {
    using namespace godot;

    if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE)
        return;

    ClassDB::register_class<NutBlastPeer>();
    ClassDB::register_class<NutBlastSingleton>();

    if (singleton == nullptr) {
        singleton = memnew(NutBlastSingleton);
        Engine::get_singleton()->register_singleton("NutBlast", singleton);
    }
}

static void terminate(godot::ModuleInitializationLevel p_level) {
    using namespace godot;

    if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE)
        return;

    Engine::get_singleton()->unregister_singleton("NutBlast");

    if (singleton != nullptr) {
        memdelete(singleton);
        singleton = nullptr;
    }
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
