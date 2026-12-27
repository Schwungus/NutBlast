#pragma once

#include <deque>
#include <unordered_set>
#include <vector>

#include <godot_cpp/classes/multiplayer_peer_extension.hpp>

#include <NutBlast.h>

struct Message {
    std::vector<uint8_t> data;
    int channel, from;
};

class NutBlastPeer : public godot::MultiplayerPeerExtension {
    GDCLASS(NutBlastPeer, MultiplayerPeerExtension)

    std::deque<Message> incoming;
    Message current_packet;
    int target_peer, transfer_channel;
    godot::MultiplayerPeer::TransferMode transfer_mode;
    std::unordered_set<NutBlast_PlayerID> last_known_peers;

  protected:
    static void _bind_methods();

  public:
    NutBlastPeer();

    void join(NutBlast_LobbyID lobby_id);
    void host(int max_players, bool listed);
    void idgaf(int max_players, bool listed);

    void _close() override;
    void _disconnect_peer(int p_peer, bool p_force) override;
    void _poll() override;
    godot::MultiplayerPeer::ConnectionStatus _get_connection_status() const override;
    int _get_available_packet_count() const override;
    godot::Error _get_packet(const uint8_t** r_buffer, int32_t* r_buffer_size) override;
    int _get_packet_peer() const override;
    int _get_packet_channel() const override;
    godot::MultiplayerPeer::TransferMode _get_packet_mode() const override;
    int _get_transfer_channel() const override;
    godot::MultiplayerPeer::TransferMode _get_transfer_mode() const override;
    int _get_unique_id() const override;
    bool _is_server() const override;
    int _get_max_packet_size() const override;
    godot::Error _put_packet(const uint8_t* p_buffer, int32_t p_buffer_size) override;
    void _set_target_peer(int p_peer) override;
    void _set_transfer_channel(int p_channel) override;
    void _set_transfer_mode(godot::MultiplayerPeer::TransferMode p_mode) override;
};

class NutBlastSingleton : public godot::Object {
    GDCLASS(NutBlastSingleton, Object)

  protected:
    static void _bind_methods();

  public:
    NutBlastSingleton();
    ~NutBlastSingleton();

    void init(const godot::String& game_id);

    // getters for reexported "constants" (they're actually just read-only properties)
    godot::String get_field_lobby_name() const;
    godot::String get_field_player_name() const;

    bool is_connecting() const;
    bool is_online() const;
    bool is_ready() const;

    int get_player_id() const;
    bool is_relayed(int peer) const;

    int get_master() const;
    bool is_master() const;
};
