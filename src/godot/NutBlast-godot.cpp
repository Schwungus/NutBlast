#include <unordered_set>

#include <gdextension_interface.h>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/mutex.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/defs.hpp>
#include <godot_cpp/godot.hpp>
#include <godot_cpp/variant/string_name.hpp>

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

// BEGIN LLM SLOP
static inline int32_t birth2godot(int64_t birth) {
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

NutBlastPeer::NutBlastPeer() {}

void NutBlastPeer::_close() {
    NutBlast_Disconnect();
}

void NutBlastPeer::_disconnect_peer(int p_peer, bool) {
    if (p_peer == _get_unique_id())
        _close();
}

int NutBlastPeer::_get_unique_id() const {
    return nb2godot(NutBlast_GetPlayerID());
}

void NutBlastPeer::_poll() {
    NutBlast_Update();

    for (NutBlast_ChannelID channel = 0; channel < NUTBLAST_MAX_CHANNELS; channel++) {
        NutBlast_Message msg = {0};

        while (NutBlast_NextMessage(channel, &msg)) {
            godot::Vector<uint8_t> data;
            data.reserve(static_cast<decltype(data)::Size>(msg.size));

            for (size_t i = 0; i < msg.size; i++)
                data.append(msg.data[i]);

            incoming.push_back({
                .data = std::move(data),
                .channel = channel,
                .from = nb2godot(msg.from),
            });
        }
    }

    std::unordered_set<NutBlast_PlayerID> current_peers(NUTBLAST_MAX_PLAYERS);

    for (auto ptr = NutBlast_ListPlayers(); *ptr; ptr++)
        current_peers.insert(*ptr);

    for (const auto& id : current_peers)
        if (!last_known_peers.contains(id))
            emit_signal("peer_connected", nb2godot(id));

    for (const auto& id : last_known_peers)
        if (!current_peers.contains(id))
            emit_signal("peer_disconnected", nb2godot(id));

    last_known_peers = std::move(current_peers);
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

        *r_buffer = current_packet.data.ptr();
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

    for (const NutBlast_PlayerID* ptr = NutBlast_ListPlayers(); *ptr; ptr++) {
        const auto id = *ptr;

        if (id == NutBlast_GetPlayerID())
            continue;

        const auto peer = nb2godot(id);
        bool send = false;

        switch (target_peer) {
        case TARGET_PEER_BROADCAST:
            send = true;
            break;
        case TARGET_PEER_SERVER:
            break;
        default:
            send = target_peer < 0 ? peer != -target_peer : peer == target_peer;
        }

        if (!send)
            continue;

        NutBlast_Send({
            .channel = static_cast<NutBlast_ChannelID>(transfer_channel),
            .to = id,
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
    return godot::MultiplayerPeer::TRANSFER_MODE_RELIABLE; // TODO: unstub
}

godot::MultiplayerPeer::ConnectionStatus NutBlastPeer::_get_connection_status() const {
    using godot::MultiplayerPeer;

    // TODO: maybe `is_online()` _is_ the right way to signal `CONNECTION_CONNECTED`? i've no idea if switching to
    // `CONNECTION_CONNECTING` after `CONNECTION_CONNECTED` would break things.

    if (is_ready())
        return ConnectionStatus::CONNECTION_CONNECTED;
    else if (is_online() || is_connecting())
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

NutBlastSingleton::NutBlastSingleton() {
    NutBlast_SetLogger(nb_logger);
    NutBlast_SetLogLevel(NB_LogInfo);
}

NutBlastSingleton::~NutBlastSingleton() {
    NutBlast_Cleanup();
}

void NutBlastSingleton::init(const godot::String& game_id) {
    NutBlast_Init({
        .game_id = game_id.ascii().get_data(),
        .max_channels = NUTBLAST_MAX_CHANNELS,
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

    ClassDB::bind_method(D_METHOD("init", "game_id"), &NutBlastSingleton::init);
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
