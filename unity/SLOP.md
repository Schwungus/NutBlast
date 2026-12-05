# 😋 tasty slop fresh out of the crucible

Unity Package Manager (UPM) template for [NutBlast](https://github.com/Schwungus/NutBlast), supporting **Desktop** (Windows, Linux, macOS) and **WebGL**.

## Expected Plugin Layout

Populate `Plugins/` in CI with the prebuilt binaries before archiving/publishing:

```
Plugins/
├── Windows/
│   └── x86_64/
│       └── NutBlast.dll
├── Linux/
│   └── x86_64/
│       └── libNutBlast.so
├── macOS/
│   └── libNutBlast.dylib
└── WebGL/
    ├── libNutBlast.a
    └── monke.jspre
```

- Native targets (and the Unity Editor) link against `NutBlast` (`[DllImport("NutBlast")]`).
- WebGL player builds (`UNITY_WEBGL && !UNITY_EDITOR`) link statically via `[DllImport("__Internal")]`.

## Quick Usage

```csharp
using NutBlast;
using UnityEngine;

public class NutBlastExample : MonoBehaviour
{
    private void Start()
    {
        NutBlast.NutBlast.OnReady += () => Debug.Log("NutBlast ready!");
        NutBlast.NutBlast.OnPlayerJoined += id => Debug.Log($"Player joined: {id}");

        NutBlast.NutBlast.Init("MyCoolGame v1.0.0", maxChannels: 2);
        NutBlast.NutBlast.IDGAF();
    }

    private void Update()
    {
        NutBlast.NutBlast.Update();

        while (NutBlast.NutBlast.NextMessage(0, out var msg))
        {
            Debug.Log($"Message from {msg.From}: {msg.Data.Length} bytes");
        }
    }

    private void OnDestroy()
    {
        NutBlast.NutBlast.Cleanup();
    }
}
```
