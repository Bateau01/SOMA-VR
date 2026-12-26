# SOMA VR on Linux (experimental)

Runs the unmodified Windows release of the mod through Proton on a Linux OpenXR runtime.

## Tested

| | |
|---|---|
| Mod | v1.1.1 |
| Game | GOG 1.61, Windows version (`hpl3vr-store.dll`) |
| Headset and runtime | Quest 3, WiVRn (Flatpak) |
| Proton | Proton - Experimental (11.0 based) |
| GPU | AMD RDNA2, Mesa RADV/radeonsi |
| Desktop | Bazzite, KDE Plasma on Wayland |

The menus and early gameplay work. A full playthrough has not been done. The Steam executable, NVIDIA GPUs and SteamVR have not been tested. The runtime must support `XR_MNDX_egl_enable`, as Monado and WiVRn do.

## Install

You need Proton, `gamescope`, `python3`, a C compiler, `make`, the OpenXR headers, and WiVRn or Monado set as the active OpenXR runtime.

1. Get the **Windows** version of SOMA. Steam installs the native Linux version by default, which the mod cannot use.
2. Start it flat once, finish the first-time setup and quit. This also creates the Proton prefix.

   ```bash
   export SOMA_DIR="/path/to/SOMA"   # the folder containing Soma.exe
   ./soma-vr.sh --flat
   ```

3. Copy the contents of the mod's `runtime` folder over the game folder.
4. Build and install the OpenXR layer:

   ```bash
   make -C xr-wgl-layer install
   ```

5. Connect the headset, then start the game:

   ```bash
   ./soma-vr.sh
   ```

Set `PROTON` to use another Proton build and `SOMA_PREFIX` to use another prefix. Leave the gamescope window open while playing.

## Why it needs this

- **OpenGL sessions.** SOMA is an OpenGL game. Proton's `wineopenxr` only translates Vulkan and Direct3D bindings, so the Win32 OpenGL binding reaches the Linux runtime unchanged and `xrCreateSession` fails with `XR_ERROR_GRAPHICS_DEVICE_INVALID` (-38). `xr-wgl-layer` is a small OpenXR API layer that replaces it with the EGL context Wine is already using. It loads only when `XR_WINE_WGL_LAYER` is set, so other applications are unaffected. The proper long-term fix is OpenGL support in `wineopenxr`.
- **EGL.** Proton uses GLX by default. `WINE_USE_EGL=1` switches it to EGL, which the layer requires.
- **Window size.** The mod needs windows larger than most monitors. Desktop compositors shrink them, which crops the headset image and makes the menu pointer unusable. gamescope provides a 4096x4096 virtual screen.
- **Injection.** Starting SOMA suspended, injecting and resuming hangs under Wine. The script starts SOMA normally and injects as soon as the process appears.

## Troubleshooting

- **Working session:** the terminal shows `[xr-wine-wgl] xrCreateSession: WGL -> EGL ... result 0`, and `hpl3vr.log` contains `NATIVE UI ISLAND PASS`.
- **`XR_ERROR_GRAPHICS_DEVICE_INVALID` in `hpl3vr.log`:** the layer did not load, or there was no EGL context. Run `make -C xr-wgl-layer install` again and check the terminal for `[xr-wine-wgl]` lines.
- **Cropped menu and `NATIVE UI ISLAND REJECT`:** the game is not running in gamescope, or it is fullscreen.
- **The game stays flat:** the mod was injected too late. Quit and start it again.
- `XR_ENABLE_API_LAYERS` cannot be used to enable the layer, because the mod's Windows OpenXR loader reads it too.

To remove the layer, run `make -C xr-wgl-layer uninstall`.
