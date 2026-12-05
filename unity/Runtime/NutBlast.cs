// 😋 tasty slop fresh out of the crucible

using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;
using AOT;
using UnityEngine;

#if !NET5_0_OR_GREATER
namespace System.Runtime.CompilerServices
{
    internal static class IsExternalInit { }
}
#endif

namespace NutBlast
{
    public static class Constants
    {
        public const int MaxPlayers = 16;
        public const int MaxFields = 16;
        public const int FieldNameMax = 255;
        public const int FieldValueMax = 1023;

        public const string FieldLobbyName = "NutBlast.lobby.name";
        public const string FieldPlayerName = "NutBlast.player.name";

        public const string ErrorOk = "ok";
        public const string ErrorIceFailed = "humane_disconnection";
        public const string ErrorBinaryUnsupported = "binary_unsupported";
        public const string ErrorBadJson = "bad_json";
        public const string ErrorBadPayload = "bad_payload";
        public const string ErrorRateLimited = "rate_limited";
        public const string ErrorLobbyExists = "lobby_exists";
        public const string ErrorLobbyNotFound = "lobby_not_found";
        public const string ErrorLobbyFull = "lobby_full";
        public const string ErrorKick = "kick";
        public const string ErrorInactiveLobby = "inactive_lobby";
    }

    public record Message(ulong From, byte[] Data);
    public record FieldDiff(string Name, string OldValue, string NewValue);
    public record LobbyField(string Key, string Value);
    public record Reason(bool IsError, string Code, string Message);
    public record HostOptions(int MaxPlayers = 0, bool Unlisted = false);
    public record InitOptions(string GameId, byte MaxChannels = 1);

    public record Lobby(ulong Id, byte Players, byte Capacity, LobbyField[] Metadata)
    {
        public string GetField(string key) =>
            key != null && Metadata != null
                ? Array.Find(Metadata, f => f.Key == key)?.Value
                : null;
    }

    public static class NutBlast
    {
        public static event Action OnArrived;
        public static event Action OnReady;
        public static event Action<Reason> OnDisconnected;
        public static event Action<ulong> OnPlayerJoined;
        public static event Action<ulong, Reason> OnPlayerLeft;
        public static event Action<Lobby[]> OnLobbiesFound;
        public static event Action<ulong> OnMasterChanged;
        public static event Action<ulong, FieldDiff> OnPlayerMetadataChanged;
        public static event Action<FieldDiff> OnLobbyMetadataChanged;

        // Static delegate instances kept alive for GC/IL2CPP.
        private static readonly NutBlastNative.LogCallback LogDelegate = HandleLog;
        private static readonly NutBlastNative.ActionCallback ArrivedDelegate = HandleArrived;
        private static readonly NutBlastNative.ActionCallback ReadyDelegate = HandleReady;
        private static readonly NutBlastNative.ReasonCallback DisconnectedDelegate = HandleDisconnected;
        private static readonly NutBlastNative.PlayerCallback PlayerJoinedDelegate = HandlePlayerJoined;
        private static readonly NutBlastNative.PlayerReasonCallback PlayerLeftDelegate = HandlePlayerLeft;
        private static readonly NutBlastNative.LobbiesFoundCallback LobbiesFoundDelegate = HandleLobbiesFound;
        private static readonly NutBlastNative.PlayerCallback MasterChangedDelegate = HandleMasterChanged;
        private static readonly NutBlastNative.PlayerMetadataCallback PlayerMetadataDelegate = HandlePlayerMetadataChanged;
        private static readonly NutBlastNative.LobbyMetadataCallback LobbyMetadataDelegate = HandleLobbyMetadataChanged;

        private static bool _callbacksRegistered;

        public static void Init(string gameId, byte maxChannels = 1) =>
            Init(new InitOptions(gameId, maxChannels));

        public static void Init(InitOptions opts)
        {
            RegisterCallbacks();
            WithUtf8(opts.GameId, ptr => NutBlastNative.NutBlast_Init(new NutBlastNative.NativeInitOptions
            {
                game_id = ptr,
                max_channels = opts.MaxChannels,
            }));
        }

        public static void Cleanup() => NutBlastNative.NutBlast_Cleanup();

        public static bool IsConnecting => NutBlastNative.NutBlast_IsConnecting();
        public static bool IsOnline => NutBlastNative.NutBlast_IsOnline();
        public static bool IsReady => NutBlastNative.NutBlast_IsReady();
        public static int ServerPing => NutBlastNative.NutBlast_ServerPing();
        public static int PlayerPing(ulong player) => NutBlastNative.NutBlast_PlayerPing(player);

        public static void SetLogLevel(LogLevel level) => NutBlastNative.NutBlast_SetLogLevel(level);
        public static string GetLastError() => PtrToStringUtf8(NutBlastNative.NutBlast_GetLastError());

        public static bool NextMessage(byte channel, out Message message)
        {
            if (!NutBlastNative.NutBlast_NextMessage(channel, out var native))
            {
                message = null;
                return false;
            }

            int len = checked((int)(ulong)native.size);
            var data = new byte[len];
            if (len > 0 && native.data != IntPtr.Zero)
                Marshal.Copy(native.data, data, 0, len);

            message = new Message(native.from, data);
            return true;
        }

        public static bool NextMessage(byte channel, out ulong from, byte[] buffer, out int length)
        {
            if (!NutBlastNative.NutBlast_NextMessage(channel, out var native))
            {
                from = 0;
                length = 0;
                return false;
            }

            from = native.from;
            length = checked((int)(ulong)native.size);
            int toCopy = buffer != null ? Math.Min(length, buffer.Length) : 0;
            if (toCopy > 0 && native.data != IntPtr.Zero)
                Marshal.Copy(native.data, buffer, 0, toCopy);

            return true;
        }

        public static void Send(byte channel, ulong to, byte[] data, bool reliable = true) =>
            Send(channel, to, (data ?? throw new ArgumentNullException(nameof(data))).AsSpan(), reliable);

        public static void Send(byte channel, ulong to, byte[] data, int offset, int count, bool reliable = true) =>
            Send(channel, to, (data ?? throw new ArgumentNullException(nameof(data))).AsSpan(offset, count), reliable);

        public static unsafe void Send(byte channel, ulong to, ReadOnlySpan<byte> data, bool reliable = true)
        {
            fixed (byte* ptr = data)
            {
                NutBlastNative.NutBlast_Send(new NutBlastNative.NativeSendOptions
                {
                    channel = channel,
                    to = to,
                    data = (IntPtr)ptr,
                    size = (UIntPtr)(uint)data.Length,
                    reliable = reliable ? (byte)1 : (byte)0,
                });
            }
        }

        public static void Send(byte channel, ulong to, string utf8Text, bool reliable = true)
        {
            if (utf8Text == null)
                throw new ArgumentNullException(nameof(utf8Text));

            WithUtf8(utf8Text, ptr => NutBlastNative.NutBlast_Send(new NutBlastNative.NativeSendOptions
            {
                channel = channel,
                to = to,
                data = ptr,
                size = UIntPtr.Zero,
                reliable = reliable ? (byte)1 : (byte)0,
            }));
        }

        public static void Update() => NutBlastNative.NutBlast_Update();
        public static void Flush() => NutBlastNative.NutBlast_Flush();

        public static void SetGameID(string gameId) =>
            WithUtf8(gameId, NutBlastNative.NutBlast_SetGameID);

        public static void SetNutBlasterAddress(string address) =>
            WithUtf8(address, NutBlastNative.NutBlast_SetNutBlasterAddress);

        public static void SetMaxPlayers(int maxPlayers) => NutBlastNative.NutBlast_SetMaxPlayers(maxPlayers);
        public static void Join(ulong lobbyId) => NutBlastNative.NutBlast_Join(lobbyId);

        public static void Host(HostOptions opts = null) =>
            NutBlastNative.NutBlast_Host(ToNativeHostOptions(opts));

        public static void FindLobbies(int max = 32) =>
            NutBlastNative.NutBlast_FindLobbies((UIntPtr)checked((uint)max));

        public static void IDGAF(HostOptions opts = null) =>
            NutBlastNative.NutBlast_IDGAF(ToNativeHostOptions(opts));

        public static void Disconnect() => NutBlastNative.NutBlast_Disconnect();
        public static void Kick(ulong player) => NutBlastNative.NutBlast_Kick(player);

        public static bool IsListed
        {
            get => NutBlastNative.NutBlast_IsListed();
            set => NutBlastNative.NutBlast_SetListed(value);
        }

        public static int PlayerCount => NutBlastNative.NutBlast_GetPlayerCount();
        public static int MaxPlayers => NutBlastNative.NutBlast_GetMaxPlayers();
        public static ulong PlayerID => NutBlastNative.NutBlast_GetPlayerID();
        public static ulong LobbyID => NutBlastNative.NutBlast_GetLobbyID();
        public static ulong MasterID => NutBlastNative.NutBlast_GetMasterID();

        public static ulong[] ListPlayers()
        {
            var list = new List<ulong>(Constants.MaxPlayers);
            ListPlayers(list);
            return list.ToArray();
        }

        public static void ListPlayers(List<ulong> results)
        {
            if (results == null)
                throw new ArgumentNullException(nameof(results));

            results.Clear();
            IntPtr ptr = NutBlastNative.NutBlast_ListPlayers();
            if (ptr == IntPtr.Zero)
                return;

            for (int offset = 0; ; offset += sizeof(ulong))
            {
                ulong id = unchecked((ulong)Marshal.ReadInt64(ptr, offset));
                if (id == 0)
                    break;

                results.Add(id);
            }
        }

        public static bool IsPlayerInLobby(ulong player) => NutBlastNative.NutBlast_IsPlayerInLobby(player);
        public static bool IsConnectedToPlayer(ulong player) => NutBlastNative.NutBlast_IsConnectedToPlayer(player);
        public static bool IsPlayerConnectionRelayed(ulong player) => NutBlastNative.NutBlast_IsPlayerConnectionRelayed(player);

        public static string GetPlayerField(ulong player, string name) =>
            WithUtf8(name, ptr => PtrToStringUtf8(NutBlastNative.NutBlast_GetPlayerField(player, ptr)));

        public static void SetPlayerField(string name, string value) =>
            WithUtf8(name, n => WithUtf8(value, v => NutBlastNative.NutBlast_SetPlayerField(n, v)));

        public static string GetLobbyField(string name) =>
            WithUtf8(name, ptr => PtrToStringUtf8(NutBlastNative.NutBlast_GetLobbyField(ptr)));

        public static void SetLobbyField(string name, string value) =>
            WithUtf8(name, n => WithUtf8(value, v => NutBlastNative.NutBlast_SetLobbyField(n, v)));

        public static void PurgeMetadata() => NutBlastNative.NutBlast_PurgeMetadata();
        public static void SetMaster(ulong player) => NutBlastNative.NutBlast_SetMaster(player);

        private static NutBlastNative.NativeHostOptions ToNativeHostOptions(HostOptions opts) =>
            opts == null
                ? default
                : new NutBlastNative.NativeHostOptions
                {
                    max_players = opts.MaxPlayers,
                    unlisted = opts.Unlisted ? (byte)1 : (byte)0,
                };

        private static void RegisterCallbacks()
        {
            if (_callbacksRegistered)
                return;

            _callbacksRegistered = true;
            NutBlastNative.NutBlast_SetLogger(LogDelegate);
            NutBlastNative.NutBlast_OnArrived(ArrivedDelegate);
            NutBlastNative.NutBlast_OnReady(ReadyDelegate);
            NutBlastNative.NutBlast_OnDisconnected(DisconnectedDelegate);
            NutBlastNative.NutBlast_OnPlayerJoined(PlayerJoinedDelegate);
            NutBlastNative.NutBlast_OnPlayerLeft(PlayerLeftDelegate);
            NutBlastNative.NutBlast_OnLobbiesFound(LobbiesFoundDelegate);
            NutBlastNative.NutBlast_OnMasterChanged(MasterChangedDelegate);
            NutBlastNative.NutBlast_OnPlayerMetadataChanged(PlayerMetadataDelegate);
            NutBlastNative.NutBlast_OnLobbyMetadataChanged(LobbyMetadataDelegate);
        }

        [MonoPInvokeCallback(typeof(NutBlastNative.LogCallback))]
        private static void HandleLog(LogLevel level, IntPtr messagePtr)
        {
            string msg = $"[NutBlast] {PtrToStringUtf8(messagePtr)}";
            if (level == LogLevel.Error)
                Debug.LogError(msg);
            else
                Debug.Log(msg);
        }

        [MonoPInvokeCallback(typeof(NutBlastNative.ActionCallback))]
        private static void HandleArrived() => OnArrived?.Invoke();

        [MonoPInvokeCallback(typeof(NutBlastNative.ActionCallback))]
        private static void HandleReady() => OnReady?.Invoke();

        [MonoPInvokeCallback(typeof(NutBlastNative.ReasonCallback))]
        private static void HandleDisconnected(NutBlastNative.NativeReason r) =>
            OnDisconnected?.Invoke(MarshalReason(r));

        [MonoPInvokeCallback(typeof(NutBlastNative.PlayerCallback))]
        private static void HandlePlayerJoined(ulong player) => OnPlayerJoined?.Invoke(player);

        [MonoPInvokeCallback(typeof(NutBlastNative.PlayerReasonCallback))]
        private static void HandlePlayerLeft(ulong player, NutBlastNative.NativeReason r) =>
            OnPlayerLeft?.Invoke(player, MarshalReason(r));

        [MonoPInvokeCallback(typeof(NutBlastNative.LobbiesFoundCallback))]
        private static void HandleLobbiesFound(IntPtr lobbiesPtr, UIntPtr countPtr)
        {
            int count = checked((int)(ulong)countPtr);
            var lobbies = new Lobby[count];
            int lobbyStride = Marshal.SizeOf<NutBlastNative.NativeLobby>();
            int fieldStride = Marshal.SizeOf<NutBlastNative.NativeLobbyField>();

            for (int i = 0; i < count; i++)
            {
                var nl = Marshal.PtrToStructure<NutBlastNative.NativeLobby>(IntPtr.Add(lobbiesPtr, i * lobbyStride));
                int fieldCount = checked((int)(ulong)nl.field_count);
                var fields = new LobbyField[fieldCount];

                for (int j = 0; j < fieldCount; j++)
                {
                    var nf = Marshal.PtrToStructure<NutBlastNative.NativeLobbyField>(IntPtr.Add(nl.metadata, j * fieldStride));
                    fields[j] = new LobbyField(PtrToStringUtf8(nf.key), PtrToStringUtf8(nf.value));
                }

                lobbies[i] = new Lobby(nl.id, nl.players, nl.capacity, fields);
            }

            OnLobbiesFound?.Invoke(lobbies);
        }

        [MonoPInvokeCallback(typeof(NutBlastNative.PlayerCallback))]
        private static void HandleMasterChanged(ulong oldMaster) => OnMasterChanged?.Invoke(oldMaster);

        [MonoPInvokeCallback(typeof(NutBlastNative.PlayerMetadataCallback))]
        private static void HandlePlayerMetadataChanged(ulong player, NutBlastNative.NativeFieldDiff diff) =>
            OnPlayerMetadataChanged?.Invoke(player, MarshalFieldDiff(diff));

        [MonoPInvokeCallback(typeof(NutBlastNative.LobbyMetadataCallback))]
        private static void HandleLobbyMetadataChanged(NutBlastNative.NativeFieldDiff diff) =>
            OnLobbyMetadataChanged?.Invoke(MarshalFieldDiff(diff));

        private static Reason MarshalReason(NutBlastNative.NativeReason r) =>
            new(r.err != 0, PtrToStringUtf8(r.code), PtrToStringUtf8(r.msg));

        private static FieldDiff MarshalFieldDiff(NutBlastNative.NativeFieldDiff d) =>
            new(PtrToStringUtf8(d.name), PtrToStringUtf8(d.old_value), PtrToStringUtf8(d.new_value));

        private static string PtrToStringUtf8(IntPtr ptr)
        {
            if (ptr == IntPtr.Zero)
                return null;

            int len = 0;
            while (Marshal.ReadByte(ptr, len) != 0)
                len++;

            if (len == 0)
                return string.Empty;

            var bytes = new byte[len];
            Marshal.Copy(ptr, bytes, 0, len);
            return Encoding.UTF8.GetString(bytes);
        }

        private static void WithUtf8(string value, Action<IntPtr> action) =>
            WithUtf8<int>(value, ptr => { action(ptr); return 0; });

        private static unsafe T WithUtf8<T>(string value, Func<IntPtr, T> func)
        {
            if (value == null)
                return func(IntPtr.Zero);

            int byteCount = Encoding.UTF8.GetByteCount(value);
            if (byteCount < 512)
            {
                byte* buf = stackalloc byte[byteCount + 1];
                fixed (char* chars = value)
                    Encoding.UTF8.GetBytes(chars, value.Length, buf, byteCount);
                buf[byteCount] = 0;
                return func((IntPtr)buf);
            }

            var rented = new byte[byteCount + 1];
            Encoding.UTF8.GetBytes(value, 0, value.Length, rented, 0);
            rented[byteCount] = 0;
            fixed (byte* buf = rented)
                return func((IntPtr)buf);
        }
    }
}
