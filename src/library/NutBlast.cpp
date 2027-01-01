// This is free and unencumbered software released into the public domain.
//
// Anyone is free to copy, modify, publish, use, compile, sell, or
// distribute this software, either in source code form or as a compiled
// binary, for any purpose, commercial or non-commercial, and by any
// means.
//
// In jurisdictions that recognize copyright laws, the author or authors
// of this software dedicate any and all copyright interest in the
// software to the public domain. We make this dedication for the benefit
// of the public at large and to the detriment of our heirs and
// successors. We intend this dedication to be an overt act of
// relinquishment in perpetuity of all present and future rights to this
// software under copyright law.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
// EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
// MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
// IN NO EVENT SHALL THE AUTHORS BE LIABLE FOR ANY CLAIM, DAMAGES OR
// OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
// ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
// OTHER DEALINGS IN THE SOFTWARE.
//
// For more information, please refer to <https://unlicense.org>

#include <array>
#include <chrono>
#include <cstring>
#include <deque>
#include <format>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>

#include <rtc/rtc.hpp>
#include <rtc/websocket.hpp>

#include <nlohmann/json.hpp>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

#if defined(_WIN32)
#include <windows.h>
#elif !defined(__EMSCRIPTEN__)
#include <errno.h>
#endif

#include "NutBlast.h"

extern "C" {
    bool NutBlast_DEBUG_IgnoreSDP = false;
    bool NutBlast_DEBUG_ForceRelay = false;
}

namespace NutBlast {
    template <typename... Args>
    class Callback {
        std::function<void(Args...)> fn = nullptr;

      public:
        Callback() = default;

        Callback& operator=(const decltype(fn)& fn) {
            this->fn = fn;
            return *this;
        }

        void operator()(const Args&... args) {
            if (fn != nullptr)
                fn(args...);
        }
    };
} // namespace NutBlast

#define MakeCb(name, ident, ...)                                                                                       \
    namespace NutBlast {                                                                                               \
        Callback<__VA_ARGS__> ident;                                                                                   \
    }                                                                                                                  \
                                                                                                                       \
    extern "C" void NutBlast_##name(void (*cb)(__VA_ARGS__)) {                                                         \
        NutBlast::ident = cb;                                                                                          \
    }

MakeCb(OnArrived, on_arrived);
MakeCb(OnReady, on_ready);
MakeCb(OnDisconnected, on_disconnected, NutBlast_Reason);
MakeCb(OnPlayerReady, on_player_ready, NutBlast_PlayerID);
MakeCb(OnPlayerJoined, on_player_joined, NutBlast_PlayerID);
MakeCb(OnPlayerLeft, on_player_left, NutBlast_PlayerID, NutBlast_Reason);
MakeCb(OnLobbiesFound, on_lobbies_found, const NutBlast_Lobby*, size_t);
MakeCb(OnMasterChanged, on_master_changed, NutBlast_PlayerID);
MakeCb(OnPlayerMetadataChanged, on_player_meta_changed, NutBlast_PlayerID, NutBlast_FieldDiff);
MakeCb(OnLobbyMetadataChanged, on_lobby_meta_changed, NutBlast_FieldDiff);

namespace NutBlast {
    constexpr const int MAX_RENEGOTIATION_ATTEMPTS = 3;

    using Metadata = std::unordered_map<std::string, std::string>;

    namespace ns {
        constexpr const NutBlast_Nanos second = 1000000000, milli = second / 1000;
    };

    namespace interval {
        constexpr const NutBlast_Nanos ping = ns::second, sdp_timeout = 7 * ns::second;
    };

    template <typename T>
    class Locked {
        std::mutex mutex;
        T value;

      public:
        class LockGuard {
            std::lock_guard<decltype(mutex)> lock;
            T& ref;

          public:
            LockGuard(T& ref, decltype(mutex)& mutex) : ref(ref), lock(mutex) {}

            T& operator*() {
                return ref;
            }

            T* operator->() {
                return &ref;
            }
        };

        Locked() = default;
        Locked(const T& value) : value(value) {}
        ~Locked() = default;

        LockGuard lock() {
            return LockGuard(value, mutex);
        }
    };

    template <typename T>
    T copy_and_clear(T& obj) {
        auto copy = obj;
        obj.clear();
        return copy;
    }

    class Pinger {
        NutBlast_Nanos last_ping = 0, last_roundtrip = 0;

      public:
        int millis() const {
            return (int)last_roundtrip;
        }

        void reset() {
            last_ping = last_roundtrip = 0;
        }

        void ping() {
            last_ping = NutBlast_TimeNS();
        }

        void pong() {
            if (last_ping)
                last_roundtrip = (NutBlast_TimeNS() - last_ping) / (2 * ns::milli);
        }
    };

    class Once {
        bool f_fired = false;

      public:
        bool fired() const {
            return f_fired;
        }

        void reset() {
            f_fired = false;
        }

        explicit operator bool() {
            if (f_fired) {
                return false;
            } else {
                f_fired = true;
                return true;
            }
        }
    };

    struct ByeReason {
        static const ByeReason OK;

        bool err = false;
        std::string code, msg;

        ByeReason(std::string code, std::string msg) : code(std::move(code)), msg(std::move(msg)) {}

        ByeReason(const nlohmann::json& obj)
            : err(obj.at("type") == "violation"), code(obj.at("code")), msg(obj.at("msg")) {}

        operator NutBlast_Reason() const {
            return {.err = err, .code = code.c_str(), .msg = msg.c_str()};
        }
    };

    const ByeReason ByeReason::OK(NUTBLAST_ERROR_OK, "Graceful disconnection");

    struct Player : std::enable_shared_from_this<Player> {
        Once fire_join, fire_ready;

        const NutBlast_PlayerID pid;
        const NutBlast_Nanos birth;

        Pinger pinger;
        Metadata meta;

        std::shared_ptr<rtc::PeerConnection> pc = nullptr;
        std::shared_ptr<rtc::DataChannel> reliable_dc = nullptr, unreliable_dc = nullptr, ping_dc = nullptr;

        NutBlast_Nanos sdp_timeout = 0;
        int renegotiation_attempts = 0;

        Player(NutBlast_PlayerID pid, const Metadata& meta, NutBlast_Nanos birth)
            : pid(pid), meta(meta), birth(birth) {}
        ~Player();

        void renegotiate();

        void reset() {
            pc.reset();
            reliable_dc.reset();
            unreliable_dc.reset();
            ping_dc.reset();
            reset_timeout();
        }

        void reset_timeout() {
            sdp_timeout = NutBlast_TimeNS() + interval::sdp_timeout;
        }

        bool is_offerer() const {
            return NutBlast_GetPlayerID() > pid;
        }

        bool is_ready() const {
            for (const auto& dc : {unreliable_dc, reliable_dc, ping_dc})
                if (dc == nullptr || !dc->isOpen())
                    return false;
            return true;
        }

        void drain_incoming_offers_and_candidates();
    };

    struct Message {
        NutBlast_PlayerID from;
        rtc::binary bytes;

        Message() = default;
        Message(NutBlast_PlayerID from, const rtc::binary& bytes) : from(from), bytes(bytes) {}
    };

    class Ticker {
        const NutBlast_Nanos interval;
        NutBlast_Nanos last_tick = 0;

      public:
        Ticker(NutBlast_Nanos interval) : interval(interval) {}

        explicit operator bool() {
            const auto now = NutBlast_TimeNS();

            if (!last_tick || now - last_tick >= interval) {
                last_tick = now;
                return true;
            }

            return false;
        }
    };

    bool init = false;
    std::optional<std::string> last_error = std::nullopt;

    rtc::Configuration rtc_config;
    std::unordered_map<NutBlast_PlayerID, std::vector<rtc::Candidate>> incoming_candidates;
    std::unordered_map<NutBlast_PlayerID, std::vector<rtc::Description>> incoming_offers;

    std::string our_gid = "";
    NutBlast_PlayerID our_pid = 0;
    NutBlast_LobbyID our_lid = 0;
    std::string server_address;
    ByeReason disconnection_reason = ByeReason::OK;
    int max_players = 0;

    NutBlast_ChannelID max_channels = 1;
    std::array<Locked<std::deque<Message>>, NUTBLAST_MAX_CHANNELS> recv_queues;

    enum class Mode {
        Host,
        Join,
        List,
        IDGAF,
    } mode = Mode::Join;

    bool lobby_listed = true;
    Locked<bool> permission_to_cook = false, time_to_die = false;

    NutBlast_Nanos our_birth = 0;
    std::size_t listing_limit = 0;

    std::unordered_map<NutBlast_PlayerID, std::shared_ptr<Player>> players;
    NutBlast_PlayerID master = 0;

    Pinger server_pinger;
    Once fire_ready, fire_arrived;

    std::shared_ptr<rtc::WebSocket> websocket = nullptr;
    Locked<std::vector<nlohmann::json>> ws_in, ws_out;

    Metadata player_meta, lobby_meta;

    void (*logger)(NutBlast_LogLevel, const char*) = nullptr;
    NutBlast_LogLevel log_level = NB_LogInfo;

    void log_to_stdout(NutBlast_LogLevel level, const char* line) {
        std::fprintf(stdout, "NB[%s] %s\n", NutBlast_LogLevelToString(level), line);
        std::fflush(stdout);
    }

    template <const NutBlast_LogLevel level, typename... Args>
    inline void log(std::format_string<Args...> fmt, Args&&... args) {
        const auto log = (logger == nullptr ? log_to_stdout : logger);

        if constexpr (level == NB_LogError) {
            last_error = std::vformat(fmt.get(), std::make_format_args(args...));
            if (level >= log_level)
                log(level, last_error->c_str());
        } else if (level >= log_level) {
            const auto line = std::vformat(fmt.get(), std::make_format_args(args...));
            log(level, line.c_str());
        }
    }

    template <typename... Args>
    inline void info(std::format_string<Args...> fmt, Args&&... args) {
        log<NB_LogInfo>(fmt, std::forward<Args>(args)...);
    }

    template <typename... Args>
    inline void error(std::format_string<Args...> fmt, Args&&... args) {
        log<NB_LogError>(fmt, std::forward<Args>(args)...);
    }

    template <typename... Args>
    inline void trace(std::format_string<Args...> fmt, Args&&... args) {
        log<NB_LogTrace>(fmt, std::forward<Args>(args)...);
    }

    void send(const nlohmann::json& obj) {
        auto queue = ws_out.lock();
        queue->emplace_back(obj);

        if (websocket && websocket->isOpen()) {
#ifndef __EMSCRIPTEN__
            try {
#endif
                for (const auto& obj : copy_and_clear(*queue))
                    websocket->send(obj.dump());
#ifndef __EMSCRIPTEN__
            } catch (const std::runtime_error&) {
                *time_to_die.lock() = true;
            }
#endif
        }
    }

    bool check_field(const char* Type, const char* key, const char* value) {
        if (!key || !key[0] || std::strlen(key) > NUTBLAST_FIELD_NAME_MAX) {
            NutBlast::error("{} metadata: invalid key size", Type);
            return false;
        }

        if (value && std::strlen(value) > NUTBLAST_FIELD_VALUE_MAX) {
            NutBlast::error("{} metadata: invalid value size", Type);
            return false;
        }

        return true;
    }

    void set_metadata(const char* Type, const char* type, Metadata& meta, const char* key, const char* value) {
        if (value == nullptr) {
            meta.erase(key);

            send({
                {"type", std::string("Erase") + Type + "Meta"},
                {"key", key},
            });
        } else if (meta.size() >= NUTBLAST_MAX_FIELDS && !meta.contains(key)) {
            NutBlast::error("Reached {} {} fields limit", NUTBLAST_MAX_FIELDS, type);
        } else {
            meta.insert_or_assign(key, value);

            send({
                {"type", std::string("Set") + Type + "Meta"},
                {"key", key},
                {"value", value},
            });
        }
    }

    void join(Mode mode) {
        if (NutBlast_IsConnecting()) {
            error("You're already connected!");
            return;
        }

        if (!init) {
            error("You forgot to call `NutBlast_Init()`");
            return;
        }

        NutBlast::mode = mode;
        last_error = std::nullopt;
        our_pid = master = 0;

        ws_in.lock()->clear(), ws_out.lock()->clear();
        incoming_candidates.clear(), incoming_offers.clear();

        *permission_to_cook.lock() = false;
        disconnection_reason = ByeReason::OK;
        server_pinger.reset();

        for (auto& queue : recv_queues)
            queue.lock()->clear();

        websocket = std::make_shared<rtc::WebSocket>(
#ifndef __EMSCRIPTEN__
            rtc::WebSocketConfiguration{
#ifndef _WIN32
                .caCertificatePemFile = "/etc/ssl/certs/ca-certificates.crt",
#endif
            }
#endif
        );

        websocket->onOpen([mode]() {
            switch (mode) {
            case Mode::List:
                send({
                    {"type", "List"},
                    {"gid", our_gid},
                    {"limit", listing_limit},
                });

                break;
            case Mode::Join:
                send({
                    {"type", "Join"},
                    {"gid", our_gid},
                    {"lid", our_lid},
                    {"player_meta", player_meta},
                });

                break;
            case Mode::Host:
            case Mode::IDGAF:
                send({
                    {"type", mode == Mode::Host ? "Host" : "IDGAF"},
                    {"gid", our_gid},
                    {"capacity", max_players},
                    {"listed", lobby_listed},
                    {"player_meta", player_meta},
                    {"lobby_meta", lobby_meta},
                });

                break;
            }
        });

        websocket->onMessage([](const auto& msg) {
            if (!std::holds_alternative<rtc::string>(msg))
                return;

#ifndef __EMSCRIPTEN__
            try {
#endif
                auto obj = nlohmann::json::parse(std::get<std::string>(msg));
                ws_in.lock()->emplace_back(obj);
#ifndef __EMSCRIPTEN__
            } catch (const nlohmann::json::parse_error& err) {
                (void)err;
            }
#endif
        });

        websocket->onClosed([]() {
            *time_to_die.lock() = true;
        });

        websocket->open(server_address);
    }

#ifdef __EMSCRIPTEN__
    struct IdMember {
        typedef int rtc::PeerConnection::* type;
        friend type get(IdMember);
    };

    template <typename Tag, typename Tag::type M>
    struct Rob {
        friend typename Tag::type get(Tag) {
            return M;
        }
    };

    template struct Rob<IdMember, &rtc::PeerConnection::mId>;
#endif

    void handle_offer_or_answer(const nlohmann::json& obj) {
        if (NutBlast_DEBUG_IgnoreSDP)
            return;

        const NutBlast_PlayerID id = obj.at("from");
        const auto& type = obj.at("type") == "Offer" ? "offer" : "answer";

        if (!incoming_offers.contains(id))
            incoming_offers.insert({id, {}});

        incoming_offers.at(id).emplace_back(obj.at("sdp"), type);
    }

    void handle_candidate(const nlohmann::json& obj) {
        if (NutBlast_DEBUG_IgnoreSDP)
            return;

        const NutBlast_PlayerID id = obj.at("from");

        if (!incoming_candidates.contains(id))
            incoming_candidates.insert({id, {}});

#ifndef __EMSCRIPTEN__
        try {
#endif
            auto& queue = incoming_candidates.at(id);
            queue.emplace_back(obj.at("candidate"), obj.at("mid"));
#ifndef __EMSCRIPTEN__
        } catch (const std::invalid_argument&) {
            incoming_candidates.erase(id);
        }
#endif
    }

    struct LobbyInfo {
        std::vector<std::pair<std::string, std::string>> fields;
        std::vector<NutBlast_LobbyField> meta;
    };

    void handle_list(const nlohmann::json& obj) {
        std::vector<NutBlast_Lobby> lobbies;
        std::vector<LobbyInfo> tmp;

        const auto& lobers = obj.at("list");
        tmp.reserve(lobers.size());

        for (const auto& lober : lobers) {
            tmp.emplace_back();

            LobbyInfo& tlob = tmp.back();

            const auto& read_meta = lober.at("meta");
            tlob.fields.reserve(read_meta.size());

            for (const auto& [key, value] : read_meta.items()) {
                tlob.fields.emplace_back(key, value.get<std::string>());

                tlob.meta.push_back({
                    .key = tlob.fields.back().first.c_str(),
                    .value = tlob.fields.back().second.c_str(),
                });
            }

            lobbies.push_back({
                .id = lober.at("lid"),
                .players = lober.at("players"),
                .capacity = lober.at("max"),
                .metadata = tlob.meta.data(),
                .field_count = tlob.meta.size(),
            });
        }

        on_lobbies_found(lobbies.data(), lobbies.size());
    }

    const std::unordered_map<std::string, void (*)(const nlohmann::json&)> response_handlers{
        {"Connected",
            [](const auto& obj) {
                rtc_config = rtc::Configuration();
#ifndef __EMSCRIPTEN__
                rtc_config.enableIceUdpMux = false;

                if (NutBlast_DEBUG_ForceRelay)
                    rtc_config.iceTransportPolicy = rtc::TransportPolicy::Relay;
                else
                    rtc_config.iceTransportPolicy = rtc::TransportPolicy::All;
#endif

                our_pid = obj.at("pid"), our_lid = obj.at("lid"), our_birth = obj.at("birth");
                NutBlast::info("You are ID={}", our_pid);

                NutBlast::info("ICE servers from NutBlaster:");

                for (const auto& obj : obj.at("ice_servers")) {
                    const std::string& url = obj.at("urls");
                    const size_t split = url.find(':');

                    const std::string hostname = url.substr(0, split);
                    const std::string port = url.substr(split + 1);

                    rtc::IceServer ice_server(hostname, port);

                    if (obj.contains("username")) {
                        ice_server.username = obj.at("username");
                        ice_server.password = obj.at("credential");
                    }

                    const std::string& kind = obj.at("kind");

                    if (kind == "Stun")
                        ice_server.type = rtc::IceServer::Type::Stun;
                    else
                        ice_server.type = rtc::IceServer::Type::Turn;

                    if (kind == "TurnUdp")
                        ice_server.relayType = rtc::IceServer::RelayType::TurnUdp;
                    else if (kind == "TurnTcp")
                        ice_server.relayType = rtc::IceServer::RelayType::TurnTcp;
                    else if (kind == "TurnTls")
                        ice_server.relayType = rtc::IceServer::RelayType::TurnTls;

                    NutBlast::info("  {} {}:{}", kind == "Stun" ? "STUN" : "TURN", hostname, port);
                    rtc_config.iceServers.push_back(ice_server);
                }

                *permission_to_cook.lock() = true;
            }},
        {"Disconnected",
            [](const auto& obj) {
                disconnection_reason = obj.at("reason");
                *time_to_die.lock() = true;
            }},
        {"SetListed",
            [](const auto& obj) {
                lobby_listed = obj.at("listed");
            }},
        {"SetCapacity",
            [](const auto& obj) {
                max_players = obj.at("capacity");
            }},
        {"SetPlayerMeta",
            [](const auto& obj) {
                const NutBlast_PlayerID id = obj.at("pid");

                if (!NutBlast_IsPlayerInLobby(id) || id == NutBlast_GetPlayerID())
                    return;

                const auto& player = players.at(id);
                auto& meta = player->meta;

                const std::string &key = obj.at("key"), &new_value = obj.at("value");
                std::optional<std::string> old_value;

                if (meta.contains(key))
                    old_value = meta.at(key);

                if (old_value != new_value) {
                    meta.insert_or_assign(key, new_value);

                    NutBlast_FieldDiff diff = {0};
                    diff.name = key.c_str();
                    diff.old_value = old_value.has_value() ? old_value->c_str() : nullptr;
                    diff.new_value = new_value.c_str();

                    if (player->fire_join.fired())
                        on_player_meta_changed(id, diff);
                }
            }},
        {"ErasePlayerMeta",
            [](const auto& obj) {
                const NutBlast_PlayerID id = obj.at("pid");

                if (!NutBlast_IsPlayerInLobby(id) || id == NutBlast_GetPlayerID())
                    return;

                auto& meta = players.at(id)->meta;
                const std::string& key = obj.at("key");

                if (!meta.contains(key))
                    return;

                NutBlast_FieldDiff diff = {0};
                diff.name = key.c_str();
                diff.old_value = meta.at(key).c_str();
                diff.new_value = nullptr;

                on_player_meta_changed(id, diff);
                meta.erase(key);
            }},
        {"SetLobbyMeta",
            [](const auto& obj) {
                const std::string &key = obj.at("key"), &new_value = obj.at("value");
                std::optional<std::string> old_value;

                if (lobby_meta.contains(key))
                    old_value = lobby_meta.at(key);

                if (old_value != new_value) {
                    lobby_meta.insert_or_assign(key, new_value);

                    NutBlast_FieldDiff diff = {0};
                    diff.name = key.c_str();
                    diff.old_value = old_value.has_value() ? old_value->c_str() : nullptr;
                    diff.new_value = new_value.c_str();

                    on_lobby_meta_changed(diff);
                }
            }},
        {"EraseLobbyMeta",
            [](const auto& obj) {
                const std::string& key = obj.at("key");

                if (!lobby_meta.contains(key))
                    return;

                NutBlast_FieldDiff diff = {0};
                diff.name = key.c_str();
                diff.old_value = lobby_meta.at(key).c_str();
                diff.new_value = nullptr;

                on_lobby_meta_changed(diff);
                lobby_meta.erase(key);
            }},
        {"SetMaster",
            [](const auto& obj) {
                const auto old_master = master;
                master = obj.at("pid");

                if (old_master != master)
                    on_master_changed(old_master);
            }},
        {"Joined",
            [](const auto& obj) {
                const NutBlast_PlayerID id = obj.at("pid");

                const auto player = std::make_shared<Player>(id, obj.at("meta"), obj.at("birth"));
                players.insert({id, player});
                player->renegotiate();

                info("ID={} joined; negotiating P2P", id);
            }},
        {"Left",
            [](const auto& obj) {
                const NutBlast_PlayerID id = obj.at("pid");
                const ByeReason reason = obj.at("reason");

                if (players.contains(id)) {
                    info("ID={} left: '{}' {}", id, reason.code, reason.msg);
                    on_player_left(id, reason);
                    players.erase(id);
                }
            }},
        {"Offer", handle_offer_or_answer},
        {"Answer", handle_offer_or_answer},
        {"Candidate", handle_candidate},
        {"List", handle_list},
        {"Pong",
            [](const auto& obj) {
                server_pinger.pong();

                const std::unordered_set<NutBlast_PlayerID> remaining_players = obj.at("players");

                std::erase_if(players, [&remaining_players](const auto& pair) {
                    const auto id = pair.first;

                    if (remaining_players.contains(id))
                        return false;

                    info("ID={} was severed by the server", id);
                    on_player_left(id, ByeReason::OK);
                    return true;
                });
            }},
    };
} // namespace NutBlast

extern "C" const char* NutBlast_LogLevelToString(NutBlast_LogLevel level) {
    switch (level) {
    case NB_LogTrace:
        return "TRACE";
    case NB_LogInfo:
        return "INFO";
    case NB_LogError:
        return "ERROR";
    }

    return "";
}

extern "C" void NutBlast_Init(NutBlast_InitOptions opts) {
    using namespace NutBlast;

    if (init) {
        error("Don't call `NutBlast_Init()` twice!");
        return;
    }

    if (!opts.game_id) {
        error("`game_id` must be set!");
        return;
    }

    if (opts.max_channels > NUTBLAST_MAX_CHANNELS) {
        error("Expected up to {} channels, got {}", NUTBLAST_MAX_CHANNELS, opts.max_channels);
        return;
    }

    init = true;

#if 0
    rtc::InitLogger(rtc::LogLevel::Verbose);
#endif
    rtc::Preload();

    info(".-------------------------------------------------------------.");
    info("| For troubleshooting multiplayer connectivity, please visit: |");
    info("|    https://github.com/Schwungus/NutBlast#troubleshooting    |");
    info("'-------------------------------------------------------------'");

    if (server_address.empty())
        server_address = NUTBLAST_DEFAULT_SERVER;

    NutBlast_SetGameID(opts.game_id);
    max_channels = opts.max_channels ? opts.max_channels : 1;
}

extern "C" void NutBlast_SetGameID(const char* gid) {
    if (gid) {
        NutBlast::our_gid = gid;
        NutBlast::info("Playing \"{}\"", gid);
    } else {
        NutBlast::error("game ID cannot be null");
    }
}

extern "C" void NutBlast_SetNutBlasterAddress(const char* address) {
    NutBlast::server_address = address ? address : NUTBLAST_DEFAULT_SERVER;
}

extern "C" void NutBlast_SetMaxPlayers(int max) {
    if (max < 2 || max > NUTBLAST_MAX_PLAYERS)
        return;

    NutBlast::max_players = max;

    NutBlast::send({
        {"type", "SetCapacity"},
        {"capacity", NutBlast::max_players},
    });
}

extern "C" void NutBlast_SetListed(bool listed) {
    NutBlast::send({
        {"type", "SetListed"},
        {"listed", listed},
    });
}

extern "C" bool NutBlast_IsListed() {
    return NutBlast::lobby_listed;
}

extern "C" void NutBlast_Disconnect() {
    using namespace NutBlast;

    *time_to_die.lock() = false;
    *permission_to_cook.lock() = false;

    if (websocket) {
        websocket->onOpen(nullptr);
        websocket->onClosed(nullptr);
        websocket->onMessage(nullptr);

#ifndef __EMSCRIPTEN__
        try {
#endif
            websocket->close();
#ifndef __EMSCRIPTEN__
        } catch (const std::runtime_error& err) {
            (void)err;
        }
#endif
    }

    ws_in.lock()->clear();
    ws_out.lock()->clear();
    players.clear();

    incoming_candidates.clear();
    incoming_offers.clear();

    websocket = nullptr;
    fire_ready.reset();
    fire_arrived.reset();

    const auto reason = disconnection_reason;
    disconnection_reason = ByeReason::OK;

    if (init) {
        info("NutBlaster out! {} ({})", reason.msg, reason.code);
        on_disconnected(reason); // TODO: maybe NOT fire this in the lobby-listing mode?
    }

    our_birth = 0;
    listing_limit = 0;
    max_players = 0;

    our_pid = 0;
    master = 0;
    our_lid = 0;

    last_error = std::nullopt;
}

extern "C" void NutBlast_FindLobbies(size_t limit) {
    using namespace NutBlast;

    if (NutBlast_IsConnecting()) {
        error("You're already connected!");
    } else {
        info("Querying lobby list");
        listing_limit = limit;
        join(Mode::List);
    }
}

extern "C" void NutBlast_Join(NutBlast_LobbyID id) {
    using namespace NutBlast;

    if (!id) {
        error("No lobby ID specified!");
    } else {
        info("Trying to join '{}'", id);
        our_lid = id;
        join(Mode::Join);
    }
}

extern "C" void NutBlast_Host(NutBlast_HostOptions opts) {
    using namespace NutBlast;

    if (opts.max_players && (opts.max_players < 2 || opts.max_players > NUTBLAST_MAX_PLAYERS)) {
        error("Max player count specified but not in the range of 2-{}", NUTBLAST_MAX_PLAYERS);
    } else {
        info("Trying to host");
        lobby_listed = !opts.unlisted;
        max_players = opts.max_players ? opts.max_players : NUTBLAST_MAX_PLAYERS;
        join(Mode::Host);
    }
}

extern "C" void NutBlast_IDGAF(NutBlast_HostOptions opts) {
    using namespace NutBlast;

    if (opts.max_players && (opts.max_players < 2 || opts.max_players > NUTBLAST_MAX_PLAYERS)) {
        error("Max player count specified but not in the range of 2-{}", NUTBLAST_MAX_PLAYERS);
    } else {
        info("IDGAF mode");
        lobby_listed = !opts.unlisted;
        max_players = opts.max_players ? opts.max_players : NUTBLAST_MAX_PLAYERS;
        join(Mode::IDGAF);
    }
}

extern "C" int NutBlast_GetPlayerCount() {
    return NutBlast_IsOnline() ? static_cast<int>(1 + NutBlast::players.size()) : 0;
}

extern "C" int NutBlast_GetMaxPlayers() {
    return NutBlast_IsOnline() ? NutBlast::max_players : 0;
}

extern "C" const NutBlast_PlayerID* NutBlast_ListPlayers() {
    static NutBlast_PlayerID buf[NUTBLAST_MAX_PLAYERS + 1] = {0};
    std::size_t i = 0;

    if (NutBlast_GetPlayerID())
        buf[i++] = NutBlast_GetPlayerID();

    for (const auto& [id, player] : NutBlast::players)
        buf[i++] = id;

    buf[i] = 0;

    return buf;
}

extern "C" NutBlast_PlayerID NutBlast_GetPlayerID() {
    return *NutBlast::permission_to_cook.lock() ? NutBlast::our_pid : 0;
}

extern "C" NutBlast_LobbyID NutBlast_GetLobbyID() {
    return NutBlast_IsOnline() ? NutBlast::our_lid : 0;
}

extern "C" NutBlast_PlayerID NutBlast_GetMasterID() {
    return NutBlast_IsOnline() ? NutBlast::master : 0;
}

extern "C" bool NutBlast_IsPlayerInLobby(NutBlast_PlayerID pid) {
    if (!pid || !NutBlast_IsOnline())
        return false;

    if (pid == NutBlast_GetPlayerID())
        return true;

    return NutBlast::players.contains(pid) && NutBlast::players.at(pid);
}

extern "C" bool NutBlast_IsConnectedToPlayer(NutBlast_PlayerID pid) {
    return NutBlast_IsPlayerInLobby(pid) && (pid == NutBlast_GetPlayerID() || NutBlast::players.at(pid)->is_ready());
}

extern "C" void NutBlast_Flush() {
    using namespace NutBlast;

    static NutBlast::Ticker fire_ping(interval::ping);

    if (!NutBlast_IsOnline() || mode == Mode::List)
        return;

    if (fire_ping) {
        for (auto& [id, player] : players) {
            const auto dc = player->ping_dc;

            if (dc && dc->isOpen()) {
                player->pinger.ping();
                dc->send("PING");
            }
        }

        server_pinger.ping();
        send({{"type", "Ping"}});
    }
}

extern "C" void NutBlast_Update() {
    using namespace NutBlast;

    for (const auto& obj : copy_and_clear(*ws_in.lock())) {
#ifndef __EMSCRIPTEN__
        try {
#endif
            const std::string& type = obj.at("type");
            const auto handler = response_handlers.find(type);

            if (handler != response_handlers.end())
                handler->second(obj);
#ifndef __EMSCRIPTEN__
        } catch (const nlohmann::json::out_of_range& e) {
            error("Version mismatch between the NutBlast client library and the server: {}", e.what());
        }
#endif
    }

    if (*time_to_die.lock()) {
        NutBlast_Disconnect();
        return;
    }

    if (*permission_to_cook.lock()) {
        if (fire_arrived)
            on_arrived();

        for (auto& [id, player] : players) {
            if (player->fire_join) {
                for (const auto& [key, value] : player->meta) {
                    NutBlast_FieldDiff diff = {0};
                    diff.name = key.c_str();
                    diff.old_value = nullptr;
                    diff.new_value = value.c_str();
                    on_player_meta_changed(id, diff);
                }

                on_player_joined(id);
            }

            if (player->is_ready() && player->fire_ready) {
                const char* proto = NutBlast_IsPlayerConnectionRelayed(id) ? "TURN" : "STUN";
                info("ID={} connection established! ({})", id, proto);
                on_player_ready(id);
            }

            player->drain_incoming_offers_and_candidates();

            if (NutBlast_TimeNS() >= player->sdp_timeout) {
                if (++player->renegotiation_attempts > MAX_RENEGOTIATION_ATTEMPTS) {
                    // only the newest player should disconnect. had to introduce this check because BOTH players kept
                    // disconnecting each time :wilted_flower:
                    if (our_birth >= player->birth) {
                        const auto code = NUTBLAST_ERROR_ICE_FAILED;
                        const auto msg = std::format("Could not establish a P2P connection with player {}", id);

                        send({
                            {"type", "Leave"},
                            {"code", code},
                            {"msg", msg},
                        });

                        disconnection_reason = ByeReason(code, msg);
                        NutBlast_Disconnect();

                        return;
                    }
                } else {
                    info("Renegotiating with {} ({}/{})", player->pid, player->renegotiation_attempts,
                        MAX_RENEGOTIATION_ATTEMPTS);

                    if (player->is_offerer())
                        player->renegotiate();
                    else
                        player->reset();
                }
            }
        }
    }

    if (NutBlast_IsReady() && fire_ready) {
        info("NutBlast connected and ready!");
        on_ready();
    }

    NutBlast_Flush();
}

extern "C" NutBlast_Nanos NutBlast_TimeNS() {
    const auto elapsed = std::chrono::high_resolution_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count();
}

extern "C" void NutBlast_SetLogger(void (*cb)(NutBlast_LogLevel, const char*)) {
    NutBlast::logger = cb;
}

extern "C" void NutBlast_SetLogLevel(NutBlast_LogLevel level) {
    NutBlast::log_level = level;
}

extern "C" const char* NutBlast_GetLastError() {
    return NutBlast::last_error.has_value() ? NutBlast::last_error->c_str() : nullptr;
}

extern "C" void NutBlast_Kick(NutBlast_PlayerID guy) {
    if (guy != 0 && guy != NutBlast_GetPlayerID()) {
        NutBlast::send({
            {"type", "Kick"},
            {"pid", guy},
        });
    }
}

extern "C" void NutBlast_SetMaster(NutBlast_PlayerID guy) {
    if (guy != 0 && guy != NutBlast_GetPlayerID()) {
        NutBlast::send({
            {"type", "SetMaster"},
            {"pid", guy},
        });
    }
}

extern "C" void NutBlast_Send(NutBlast_SendOptions opts) {
    using namespace NutBlast;

    if (!opts.data) {
        error("Cannot send a null message");
        return;
    }

    if (opts.to == NutBlast_GetPlayerID() || !NutBlast_IsConnectedToPlayer(opts.to))
        return;

    const auto& player = players.at(opts.to);
    const auto& dc = opts.reliable ? player->reliable_dc : player->unreliable_dc;

    if (dc == nullptr)
        return;

    if (!opts.size)
        opts.size = std::strlen(reinterpret_cast<const char*>(opts.data)) + 1;

    if (opts.size > NUTBLAST_MAX_MESSAGE_SIZE) {
        error("Sending message over the size limit ({} > {})", opts.size, NUTBLAST_MAX_MESSAGE_SIZE);
        return;
    }

    rtc::binary buf(1 + opts.size);
    buf[0] = rtc::byte(opts.channel);

    for (std::size_t i = 0; i < opts.size; i++)
        buf[i + 1] = rtc::byte(reinterpret_cast<const std::uint8_t*>(opts.data)[i]);

#ifndef __EMSCRIPTEN__
    try {
#endif
        dc->send(buf);
#ifndef __EMSCRIPTEN__
    } catch (const std::runtime_error& err) {
        (void)err;
    }
#endif
}

extern "C" bool NutBlast_NextMessage(NutBlast_ChannelID chan, NutBlast_Message* out) {
    using namespace NutBlast;

    if (!out) {
        error("NutBlast_NextMessage called with null pointer");
        return false;
    }

    if (chan >= max_channels) {
        error("NutBlast_NextMessage called with channel {} out of {} max channels", chan, NutBlast::max_channels);
        return false;
    }

    auto queue = recv_queues[chan].lock();
    static Message msg; // keeps the buffers valid between calls

    while (!queue->empty()) {
        msg = std::move(queue->front());
        queue->pop_front();

        if (NutBlast_IsPlayerInLobby(msg.from)) {
            out->from = msg.from;
            out->data = (const char*)msg.bytes.data();
            out->size = msg.bytes.size();
            return true;
        }
    }

    return false;
}

extern "C" bool NutBlast_IsConnecting() {
    return NutBlast::websocket != nullptr;
}

extern "C" bool NutBlast_IsOnline() {
    return NutBlast::websocket && NutBlast::websocket->isOpen();
}

extern "C" bool NutBlast_IsReady() {
    using namespace NutBlast;

    if (!NutBlast_IsOnline() || !*permission_to_cook.lock())
        return false;

    for (const auto& [id, player] : players)
        if (!player->is_ready() || !player->fire_ready.fired())
            return false;

    return true;
}

extern "C" bool NutBlast_IsPlayerConnectionRelayed(NutBlast_PlayerID pid) {
    if (!NutBlast_IsPlayerInLobby(pid) || pid == NutBlast_GetPlayerID())
        return false;

    const auto& player = NutBlast::players.at(pid);

#ifdef __EMSCRIPTEN__
    const int id = (*player->pc).*get(NutBlast::IdMember());

    // clang-format off
    // BEGIN LLM SLOP
    return EM_ASM_INT({
        const ctx = globalThis.__dc_rtc;

        if (!ctx)
		    return 0;

        const js = ctx.peerConnectionsMap[$0];

        if (!js || !js.__selectedCandidatePair)
		    return 0;

        const pair = js.__selectedCandidatePair;
  		return (pair.localType === "relay" || pair.remoteType === "relay") ? 1 : 0;
  	}, id) != 0;
    // END LLM SLOP
    // clang-format on
#else
    rtc::Candidate local_c, remote_c;

    if (!player->pc || !player->pc->getSelectedCandidatePair(&local_c, &remote_c))
        return false;

    const auto local = local_c.candidate();
    const auto remote = remote_c.candidate();

    const bool local_is_turn = local.find("typ relay") != std::string::npos;
    const bool remote_is_turn = remote.find("typ relay") != std::string::npos;

    return local_is_turn || remote_is_turn;
#endif
}

extern "C" int NutBlast_ServerPing() {
    return NutBlast_IsOnline() ? NutBlast::server_pinger.millis() : 0;
}

extern "C" int NutBlast_PlayerPing(NutBlast_PlayerID pid) {
    if (NutBlast_IsPlayerInLobby(pid) && pid != NutBlast_GetPlayerID()) {
        const auto& player = NutBlast::players.at(pid);
        return player->is_ready() ? player->pinger.millis() : 0;
    } else {
        return 0;
    }
}

extern "C" void NutBlast_SleepMS(int _ms) {
#if defined(_WIN32)
    Sleep(_ms);
#elif defined(__EMSCRIPTEN__)
    (void)_ms;
#else
    const time_t ms = _ms;

    // Stolen from: <https://stackoverflow.com/a/1157217>
    struct timespec ts = {0};
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (ms % 1000) * NutBlast::ns::milli;
    int res = 0;

    do {
        res = nanosleep(&ts, &ts);
    } while (res && errno == EINTR);
#endif
}

extern "C" void NutBlast_Cleanup() {
    NutBlast_Disconnect();

    if (NutBlast::init)
        rtc::Cleanup().wait();
}

extern "C" NutBlast_Nanos NutBlast_GetPlayerBirth(NutBlast_PlayerID pid) {
    using namespace NutBlast;

    if (!NutBlast_IsOnline())
        return 0;

    if (pid == NutBlast_GetPlayerID())
        return our_birth;

    if (!NutBlast_IsPlayerInLobby(pid))
        return 0;

    return players.at(pid)->birth;
}

extern "C" const char* NutBlast_GetPlayerField(NutBlast_PlayerID pid, const char* name) {
    using namespace NutBlast;

    if (!name)
        return nullptr;

    // could be 0 == 0 btw: `NutBlast_GetPlayerID()` returns 0 until connected to a lobby
    if (pid == NutBlast_GetPlayerID())
        return player_meta.contains(name) ? player_meta.at(name).c_str() : nullptr;

    if (!NutBlast_IsPlayerInLobby(pid))
        return nullptr;

    const auto& player = players.at(pid);
    return player->meta.contains(name) ? player->meta.at(name).c_str() : nullptr;
}

extern "C" void NutBlast_SetPlayerField(const char* key, const char* value) {
    if (NutBlast::check_field("Player", key, value))
        NutBlast::set_metadata("Player", "player", NutBlast::player_meta, key, value);
}

extern "C" const char* NutBlast_GetLobbyField(const char* name) {
    if (!name || !NutBlast_IsOnline())
        return nullptr;

    if (NutBlast::lobby_meta.contains(name))
        return NutBlast::lobby_meta.at(name).c_str();

    return nullptr;
}

extern "C" void NutBlast_SetLobbyField(const char* key, const char* value) {
    const auto master = NutBlast_GetMasterID();

    if (master != NutBlast_GetPlayerID())
        return;

    if (NutBlast::check_field("Lobby", key, value))
        NutBlast::set_metadata("Lobby", "lobby", NutBlast::lobby_meta, key, value);
}

extern "C" void NutBlast_PurgeMetadata() {
    NutBlast::player_meta.clear();
    NutBlast::lobby_meta.clear();
}

NutBlast::Player::~Player() {
    using namespace NutBlast;

    if (ping_dc)
        ping_dc->close();

    if (reliable_dc)
        reliable_dc->close();

    if (unreliable_dc)
        unreliable_dc->close();

    if (pc)
        pc->close();

    reset();

    if (incoming_offers.contains(pid))
        incoming_offers.erase(pid);

    if (incoming_candidates.contains(pid))
        incoming_candidates.erase(pid);
}

void NutBlast::Player::drain_incoming_offers_and_candidates() {
    if (incoming_offers.contains(pid)) {
        const auto type = is_offerer() ? "answer" : "offer";

        for (const auto& offer : copy_and_clear(incoming_offers.at(pid))) {
            if (!is_offerer())
                renegotiate();

            trace("{} from {}: {}", type, pid,
#ifdef __EMSCRIPTEN__
                static_cast<std::string>(offer)
#else
                offer.generateSdp("|")
#endif
            );

            pc->setRemoteDescription(offer);
            trace("{} accepted!", type);
        }
    }

    if (pc && pc->remoteDescription().has_value() && incoming_candidates.contains(pid)) {
        for (const auto& candidate : copy_and_clear(incoming_candidates.at(pid))) {
            trace("candidate from {}: {}", pid, static_cast<std::string>(candidate));

            pc->addRemoteCandidate(candidate);
            trace("candidate accepted!");
        }
    }
}

void NutBlast::Player::renegotiate() {
    const auto id = this->pid;
    reset_timeout();

    pc = std::make_shared<rtc::PeerConnection>(rtc_config);

    pc->onLocalDescription([id, self = weak_from_this()](const auto& desc) {
        if (self.expired())
            return;

        const char* type = nullptr;

        if (desc.typeString() == "offer")
            type = "PassOffer";
        else if (desc.typeString() == "answer")
            type = "PassAnswer";
        else
            return;

        send({
            {"type", type},
            {"to", id},
            {"sdp", (rtc::string)desc},
        });
    });

    pc->onLocalCandidate([id, self = weak_from_this()](const auto& candidate) {
        if (self.expired())
            return;

        send({
            {"type", "PassCandidate"},
            {"to", id},
            {"candidate", (rtc::string)candidate},
            {"mid", candidate.mid()},
        });
    });

    const auto on_msg = [id](const auto& variant) {
        if (!std::holds_alternative<rtc::binary>(variant))
            return;

        const auto& bytes = std::get<rtc::binary>(variant);

        if (bytes.empty())
            return;

        const auto chan = static_cast<NutBlast_ChannelID>(bytes[0]);

        if (chan >= max_channels)
            return;

        rtc::binary buf(bytes.begin() + 1, bytes.end());
        recv_queues[chan].lock()->emplace_back(id, std::move(buf));
    };

    const auto on_ping = [self = weak_from_this()](const auto& msg) {
        if (self.expired() || !std::holds_alternative<rtc::string>(msg))
            return;

        const auto state = self.lock();

        if (state->ping_dc == nullptr)
            return;

        const auto type = std::get<rtc::string>(msg);

        if (type == "PING") {
            state->ping_dc->send("PONG");
        } else if (type == "PONG") {
            state->pinger.pong();
            state->renegotiation_attempts = 0;
            state->reset_timeout();
        }
    };

    if (is_offerer()) {
        unreliable_dc = pc->createDataChannel("unreliable", {
            .reliability = { .unordered = true, .maxRetransmits = 0, },
        });

        unreliable_dc->onMessage(on_msg);

        reliable_dc = pc->createDataChannel("reliable", {
            .reliability = { .unordered = false, .maxRetransmits = std::nullopt, },
        });

        reliable_dc->onMessage(on_msg);

        ping_dc = pc->createDataChannel("ping", {
            .reliability = { .unordered = true, .maxRetransmits = 0, },
        });

        ping_dc->onMessage(on_ping);
    } else {
        pc->onDataChannel([on_msg, on_ping, id, self = weak_from_this()](const auto& dc) {
            if (self.expired())
                return;

            const auto state = self.lock();

            if (dc->label() == "reliable" || dc->label() == "unreliable") {
                const bool reliable = (dc->label() == "reliable");
                (reliable ? state->reliable_dc : state->unreliable_dc) = dc;
                dc->onMessage(on_msg);
            } else {
                state->ping_dc = dc;
                dc->onMessage(on_ping);
            }
        });
    }
}

extern "C" void NutBlast_DEBUG_CloseConnection(NutBlast_PlayerID id) {
    if (NutBlast::players.contains(id))
        NutBlast::players.at(id)->reset();
}
