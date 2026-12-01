<!-- markdownlint-disable MD033 -->

# NutBlast

[header]: include/NutBlast.h
[example]: src/NutBlast-test.c

<img align="right" alt="An explosive peanut sign." width="30%" src=".github/assets/nutblast256.png">

NutBlast is a library that enables **peer-to-peer multiplayer** in **Web** and **Desktop** games by the use of WebRTC and WebSockets. The client library is written in C++, has C bindings, and is proven to work under Windows, Linux, and **HTML5**!

A **free** public signalling server is available for out-of-the-box integration. Just install the client library and play!

The client is [verified to compile under the latest versions of MSVC, GCC, and Emscripten](https://github.com/Schwungus/NutBlast/actions/workflows/verify-this-builds.yml).

(The spiritual successor of the desktop-only [NutPunch](https://github.com/Schwungus/NutPunch).)

## Games powered by NutBlast

- [**Klawiatura**](https://github.com/toggins/Klawiatura) (aka **Mario Together**) - Mario Forever with rollback netcode!
- [**Verlet Swing**](https://verlet.games.nonk.dev) - an experimental rope-swinging racing game with a recent addition of online multiplayer.
- Send a PR to add your game to this list!

## Troubleshooting

If you're having **connectivity issues in a game powered by NutBlast**, please make sure (1) you aren't mangling your traffic (**disable [zapret](https://github.com/bol-van/zapret)**) and (2) **there is a direct route to your computer** from the public network. Using a proxy service for accessing the Web shouldn't interfere as long as **you aren't routing your game through it**.

You can **set up your VPN client to ignore NutBlast-powered games** rather than route them through the target proxy server. For example, in [AmneziaVPN](https://amnezia.org), use the split tunneling feature to **exclude the game's binary from VPN routing**. Just follow this infographic from [**their split-tunneling docs**](https://docs.amnezia.org/documentation/instructions/vpn-split-tunneling#split-tunneling-by-apps-on-windows):

![An infographic telling you to how to enable per-app split-tunnelling.](.github/assets/amnezia.png)

This advice isn't guaranteed to fix your connectivity, but it's a good starting point for figuring out what exactly is wrong with your setup.

## The `v1` guarantee

NutBlast has reached sufficient maturity to solidify its core APIs. No content will be cut, moved, renamed, or added since the `v1` release unless it retains 100% backwards compatibility with preexisting code that is using this client library.

But just to make myself clear: adding brand-new features without relying on existing APIs being changed, or modifying backend code without breaking clients, is normal and to be expected. The latter especially, in the case of adjusting bandwidth limits or proofing against server abuse.

## Introductory lecture

This library implements peer-to-peer networking, where **players directly communicate to each other** instead of completely relying on a server. It's a complex model, and it could be counterproductive to use if you don't know what you're doing.

The current server implementation uses a lobby-based approach, where each lobby supports up to 16 players and is identified by a numeric ID. [The complete example][example] might be overwhelming at first, but make sure to skim through it before you do any heavy networking. Here's the general usage guide for NutBlast:

1. At the start of the program, set your game ID using `NutBlast_SetGameID()`. It is optional, but highly recommended, as it allows distinguishing your game's lobbies from others. A common example of a game ID would be `"GameName v1.0.0"`. Game IDs cannot be longer than 63 characters.
2. Host a lobby with `NutBlast_Host()`, or join an existing one with `NutBlast_Join()`. You cannot have two different lobbies with identical IDs; the lobby's ID identifies it uniquely per game ID.
3. You can optionally set callback functions using `NutBlast_OnConnected()`, `NutBlast_OnDisconnected()`, `NutBlast_OnPlayerJoined()`, `NutBlast_OnPlayerLeft()` and `NutBlast_OnLobbiesFound()` to implement custom behavior.
4. Call `NutBlast_Update()` each frame. This will also automatically connect to other players using trickle ICE.
5. Run the game logic.
6. Keep in sync with other players:
    1. Send messages with `NutBlast_SendTo()` or `NutBlast_SendReliablyTo()` (for reliable delivery).
    2. Retrieve incoming messages with `NutBlast_NextMessage()`.
    3. Set/retrieve lobby or player metadata with `NutBlast_Set*Field()`/`NutBlast_Get*Field()`.
7. Repeat steps 4 through 6 throughout the networking session.
8. Use `NutBlast_Disconnect()` to leave the lobby, or `NutBlast_Cleanup()` at the end of your program to perform final cleanup. (The latter disconnects you from the lobby as well.) You're all set!

An important aspect of NutBlast's networking is the ability to set lobby/player metadata in a simplified key-value-store fashion. Player metadata can include e.g. the player's username, their character - anything in a null-terminated string, mapped to another null-terminated string key. The same applies to lobby metadata: this could be the name of the level to play on, the difficulty level, rules to alter the game's behavior, etc.

> [!NOTE]
> Lobby and player names are optional metadata fields, but if you're getting/setting them, **use `NUTBLAST_FIELD_LOBBY_NAME`/`NUTBLAST_FIELD_PLAYER_NAME` macros for the field key to universally identify lobbies and players between different programs**.

For the lobby and each player, the current limit to how many fields they can hold is 16.

Call `NutBlast_Set*Field(...)`/`NutBlast_Get*Field(...)` to set/get key-value pairs; replace the asterisk with either `Player` or `Lobby`. Setting metadata only does anything if you're "in charge" of the metadata object: either you're the lobby's master and want to set the lobby's metadata, or you're trying to set your own metadata as a player.

## Installation

If you're using CMake, you can include this library in your project by adding the following to your `CMakeLists.txt`:

```cmake
include(FetchContent)

FetchContent_Declare(NutBlast
    GIT_REPOSITORY https://github.com/Schwungus/NutBlast.git
    GIT_TAG v1) # you can use a specific git commit hash here too
FetchContent_MakeAvailable(NutBlast)

add_executable(MyGame main.c) # your game's CMake target goes here
target_link_libraries(MyGame PRIVATE NutBlast)
```

## Basic usage

Simply `#include` the library's [main header, `NutBlast.h`][header], in your program:

```c
#include <stdlib.h> // for EXIT_SUCCESS

#include <NutBlast.h>

int main(int argc, char* argv[]) {
    (void)argc, (void)argv;

    NutBlast_Init((NutBlast_InitOptions){.game_id = "My Cool Game"});

    if (/* hosting */)
        NutBlast_Host((NutBlast_HostOptions){0});
    else
        NutBlast_Join(1337); // put a lobby ID from `NutBlast_FindLobbies` here

    for (;;) { // in your game's mainloop:
        NutBlast_Update();
        NutBlast_SleepMS(1000 / 60);
    }

    NutBlast_Cleanup();

    return EXIT_SUCCESS;
}
```

If you ever get stuck, make sure to [RTFM](#introductory-lecture), and take another look at the [example code][example]. Don't forget to skim through [the main header][header] to find cool functions to use.

## Due credit

- The client library is heavily based on [`libdatachannel`](https://github.com/paullouisageneau/libdatachannel) & [`datachannel-wasm`](https://github.com/paullouisageneau/datachannel-wasm).
- [`nlohmann/json`](https://github.com/nlohmann/json) is simply awesome.

:heavy_check_mark: NutBlast is [Schwungus](https://github.com/Schwungus)-certified.

## Random notes

1. You can connect to a locally running instance of the NutBlaster by setting the NutBlaster address to [ws://localhost:36900](ws://localhost:36900). You can also set the `NUTBLAST_DEV_LOCALHOST` CMake variable to `ON` in your `CMakeCache.txt`; after rebuild, it'll replace the default NutBlaster address with the localhost one.
2. If you're having trouble connecting to your friends or experiencing severe lag due to relaying, you can use a "classic VPN" like [Hamachi](https://vpn.net), [ZeroTier One](https://www.zerotier.com/one) (works on Linux!), or [Radmin VPN](https://www.radmin-vpn.com). Make sure everyone is in the same network, and join the lobby as usual: the library will pick up your VPN interface automagically and advertise it to other peers.
3. TODO: document NutBlaster self-hosting & usage.
