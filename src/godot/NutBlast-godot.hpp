#include <godot_cpp/classes/multiplayer_peer_extension.hpp>

class NutBlastPeer : public godot::MultiplayerPeerExtension {
    GDCLASS(NutBlastPeer, godot::MultiplayerPeerExtension)

  protected:
    static void _bind_methods();

#if 0
  public:
    godot::Error create_server(int port, int max_clients);
    godot::Error create_client(const godot::String& url, int port);

    void _close() override;
    void _disconnect_peer(int p_peer, bool p_force) override;
    int _get_available_packet_count() const override;
    godot::Error _get_packet(const uint8_t** r_buffer, int32_t* r_buffer_size) override;
    int _get_packet_peer() const override;
    int _get_packet_channel() const override;
    godot::MultiplayerPeer::TransferMode _get_packet_mode() const override;
    int _get_transfer_channel() const override;
    godot::MultiplayerPeer::TransferMode _get_transfer_mode() const override;
    int _get_unique_id() const override;
    bool _is_server() const override;
    godot::MultiplayerPeer::ConnectionStatus _get_connection_status() const override;
    int _get_max_packet_size() const override;
    void _poll() override;
    godot::Error _put_packet(const uint8_t* p_buffer, int32_t p_buffer_size) override;
    void _set_target_peer(int p_peer) override;
    void _set_transfer_channel(int p_channel) override;
    void _set_transfer_mode(godot::MultiplayerPeer::TransferMode p_mode) override;
#endif
};

class NutBlastSingleton : public godot::Object {
    GDCLASS(NutBlastSingleton, godot::Object)

  protected:
    static void _bind_methods();

  public:
    NutBlastSingleton();
    ~NutBlastSingleton();

    void init(const godot::String&, int);
};
