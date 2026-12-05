// 😋 tasty slop fresh out of the crucible

using System;
using System.Runtime.InteropServices;

namespace NutBlast
{
    public enum LogLevel : int
    {
        Trace = 0,
        Info = 1,
        Error = 2,
    }

    /// <summary>
    /// Low-level P/Invoke bindings matching <c>NutBlast.h</c>.
    /// Prefer using <see cref="NutBlast"/> unless you need direct unmanaged access.
    /// </summary>
    public static class NutBlastNative
    {
#if UNITY_WEBGL && !UNITY_EDITOR
        public const string LibraryName = "__Internal";
#else
        public const string LibraryName = "NutBlast";
#endif

        [StructLayout(LayoutKind.Sequential)]
        public struct NativeMessage
        {
            public IntPtr data;
            public ulong from;
            public UIntPtr size;
        }

        [StructLayout(LayoutKind.Sequential)]
        public struct NativeFieldDiff
        {
            public IntPtr name;
            public IntPtr old_value;
            public IntPtr new_value;
        }

        [StructLayout(LayoutKind.Sequential)]
        public struct NativeLobbyField
        {
            public IntPtr key;
            public IntPtr value;
        }

        [StructLayout(LayoutKind.Sequential)]
        public struct NativeLobby
        {
            public ulong id;
            public byte players;
            public byte capacity;
            public IntPtr metadata;
            public UIntPtr field_count;
        }

        [StructLayout(LayoutKind.Sequential)]
        public struct NativeReason
        {
            public byte err;
            public IntPtr code;
            public IntPtr msg;
        }

        [StructLayout(LayoutKind.Sequential)]
        public struct NativeHostOptions
        {
            public int max_players;
            public byte unlisted;
        }

        [StructLayout(LayoutKind.Sequential)]
        public struct NativeInitOptions
        {
            public IntPtr game_id;
            public byte max_channels;
        }

        [StructLayout(LayoutKind.Sequential)]
        public struct NativeSendOptions
        {
            public byte channel;
            public ulong to;
            public IntPtr data;
            public UIntPtr size;
            public byte reliable;
        }

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void LogCallback(LogLevel level, IntPtr message);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void ActionCallback();

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void ReasonCallback(NativeReason reason);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void PlayerCallback(ulong player);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void PlayerReasonCallback(ulong player, NativeReason reason);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void LobbiesFoundCallback(IntPtr lobbies, UIntPtr count);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void PlayerMetadataCallback(ulong player, NativeFieldDiff diff);

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        public delegate void LobbyMetadataCallback(NativeFieldDiff diff);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern void NutBlast_SetLogger(LogCallback callback);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern void NutBlast_SetLogLevel(LogLevel level);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern IntPtr NutBlast_GetLastError();

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern void NutBlast_Init(NativeInitOptions opts);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern void NutBlast_Cleanup();

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        [return: MarshalAs(UnmanagedType.U1)]
        public static extern bool NutBlast_IsConnecting();

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        [return: MarshalAs(UnmanagedType.U1)]
        public static extern bool NutBlast_IsOnline();

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        [return: MarshalAs(UnmanagedType.U1)]
        public static extern bool NutBlast_IsReady();

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern int NutBlast_ServerPing();

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern int NutBlast_PlayerPing(ulong player);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern void NutBlast_OnArrived(ActionCallback callback);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern void NutBlast_OnReady(ActionCallback callback);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern void NutBlast_OnDisconnected(ReasonCallback callback);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern void NutBlast_OnPlayerJoined(PlayerCallback callback);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern void NutBlast_OnPlayerLeft(PlayerReasonCallback callback);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern void NutBlast_OnLobbiesFound(LobbiesFoundCallback callback);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern void NutBlast_OnMasterChanged(PlayerCallback callback);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern void NutBlast_OnPlayerMetadataChanged(PlayerMetadataCallback callback);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern void NutBlast_OnLobbyMetadataChanged(LobbyMetadataCallback callback);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        [return: MarshalAs(UnmanagedType.U1)]
        public static extern bool NutBlast_NextMessage(byte channel, out NativeMessage message);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern void NutBlast_Send(NativeSendOptions opts);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern void NutBlast_Update();

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern void NutBlast_Flush();

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern void NutBlast_SetGameID(IntPtr gameId);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern void NutBlast_SetNutBlasterAddress(IntPtr address);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern void NutBlast_SetMaxPlayers(int maxPlayers);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern void NutBlast_Join(ulong id);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern void NutBlast_Host(NativeHostOptions opts);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern void NutBlast_FindLobbies(UIntPtr max);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern void NutBlast_IDGAF(NativeHostOptions opts);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern void NutBlast_Disconnect();

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern void NutBlast_Kick(ulong player);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern void NutBlast_SetListed([MarshalAs(UnmanagedType.U1)] bool listed);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        [return: MarshalAs(UnmanagedType.U1)]
        public static extern bool NutBlast_IsListed();

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern int NutBlast_GetPlayerCount();

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern int NutBlast_GetMaxPlayers();

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern ulong NutBlast_GetPlayerID();

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern ulong NutBlast_GetLobbyID();

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern ulong NutBlast_GetMasterID();

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern IntPtr NutBlast_ListPlayers();

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        [return: MarshalAs(UnmanagedType.U1)]
        public static extern bool NutBlast_IsPlayerInLobby(ulong player);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        [return: MarshalAs(UnmanagedType.U1)]
        public static extern bool NutBlast_IsConnectedToPlayer(ulong player);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        [return: MarshalAs(UnmanagedType.U1)]
        public static extern bool NutBlast_IsPlayerConnectionRelayed(ulong player);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern IntPtr NutBlast_GetPlayerField(ulong player, IntPtr name);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern void NutBlast_SetPlayerField(IntPtr name, IntPtr value);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern IntPtr NutBlast_GetLobbyField(IntPtr name);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern void NutBlast_SetLobbyField(IntPtr name, IntPtr value);

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern void NutBlast_PurgeMetadata();

        [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl)]
        public static extern void NutBlast_SetMaster(ulong player);
    }
}
