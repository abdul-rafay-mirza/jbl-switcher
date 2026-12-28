# JBL Switcher

Switch the sound modes of **JBL Tune 255NC** earbuds from a desktop app or the `jbl` command, on Windows and Linux.

Unofficial project, not affiliated with JBL or Harman.

| Folder | Contents |
| --- | --- |
| `windows/` | Win32 app, `jbl` command and installers (C++) |
| `linux/` | Qt 6 app, `jbl-gui` (C++). The command comes from [jbl-cli](https://github.com/abdul-rafay-mirza/jbl-cli) |

## Screenshot

<p align="center">
  <img src="screenshots/app.png" alt="JBL Switcher app window" width="460">
</p>

## Using it

Open the earbud case, then start **JBL Switcher** and click **ANC**, **Ambient**, **TalkThru** or **Off**.

| Key | Action |
| --- | --- |
| `1` `2` `3` `4` | ANC, Ambient, TalkThru, Off |
| `R` | Refresh status |
| `F11` | Toggle full screen |
| `Esc` | Leave full screen |

Command line, on both systems:

```
jbl connect      # search and connect
jbl status       # connection and current mode
jbl nc           # noise cancelling
jbl aa           # Ambient Aware
jbl tt           # TalkThru
jbl off          # Ambient Sound Control off
jbl disconnect   # disconnect and stop the background process
jbl --help       # help
```

Closing the app disconnects only a connection the app started. A connection you opened with `jbl connect` stays until you run `jbl disconnect`.

## Linux (Arch)

```sh
cd linux
sh install.sh
```

Run it as your normal user. It installs `jbl-cli` from GitHub if missing, then builds `jbl-gui`. You need `base-devel`. If you already have `jbl-cli`, `makepkg -si` is enough.

Run `jbl-gui` or use the application menu. Bluetooth must be running: `sudo systemctl enable --now bluetooth`.

Uninstall with `sudo pacman -Rns jbl-gui`. This also removes `jbl-cli` if it was installed only as a dependency.

## Windows

### Requirements

- 64-bit Windows 10 or 11
- Bluetooth with BLE support
- JBL Tune 255NC earbuds

### Install

Run `jbl-switcher-installer-x86_64.exe` (or the `.msi`). The wizard lets you choose the folder (default `C:\Program Files\JBL Switcher`), add a desktop shortcut and launch the app. Administrator permission is required. The installer is not code-signed, so Windows may warn about an unknown publisher.

To uninstall, go to **Settings → Apps → Installed apps → JBL Switcher**.

### Build from source

Run these inside `windows\`.

You need:

- Visual Studio with **Desktop development with C++** (MSVC and the Windows SDK)
- `make` (for example from w64devkit)
- For the installers: the .NET SDK and WiX 5.0.2

One-time WiX setup:

```bat
dotnet nuget add source https://api.nuget.org/v3/index.json -n nuget.org
dotnet tool install --global wix --version 5.0.2 --allow-roll-forward
wix extension add -g WixToolset.UI.wixext/5.0.2
wix extension add -g WixToolset.BootstrapperApplications.wixext/5.0.2
```

Skip the first command if the NuGet source already exists. Then, from an **x64 Native Tools Command Prompt for VS**:

| Command | Result |
| --- | --- |
| `make` | `out\main.exe` and `out\jbl.exe` |
| `make run` | Build and start the app |
| `make msi` | `out\jbl-switcher-installer-x86_64.msi` |
| `make installer` | The `.msi` and the `.exe` installer |
| `make clean` | Delete `out\` |

### Project files

| File | Purpose |
| --- | --- |
| `main.cpp` | Desktop app |
| `cli.cpp` | `jbl` command and background process |
| `Makefile` | Build rules |
| `installer.wxs` | MSI package and wizard |
| `bundle.wxs` | `.exe` wrapper around the MSI |
| `license.rtf` | Text shown in the wizard |
| `app.ico`, `icon.png`, `earbuds.png` | Icons and product image |

## Troubleshooting

- **Couldn't connect:** open the case and retry. Close the JBL app on your phone or turn its Bluetooth off.
- **Linux, still not found:** run `bluetoothctl disconnect <address>`, then `jbl connect`.
- **Windows, `jbl` can't find the earbuds while the app is open:** close the app first.
- **Windows build, `cl` not recognized:** use the Native Tools Command Prompt.
- **Windows build, `wix` not recognized:** add `%USERPROFILE%\.dotnet\tools` to your PATH.
