# PSOUE4

Windows C++ source for three Pro Soccer Online community projects. The player DLL handles game-side integration, the VDS DLL runs in match server processes, and the backend manages lobbies and ranked matchmaking.

## Projects

| Project | Role | Release x64 output |
| --- | --- | --- |
| [pso1-player](pso1-player/) | Game client integration, guest sign-in, lobby browser and ranked UI | `pso1-onlinedll.dll` |
| [pso1-vds](pso1-vds/) | Match server integration, room state and ranked results | `pso1-onlinedll.dll` |
| [pso1-backend](pso1-backend/) | HTTP service, room allocation, matchmaking and leaderboards | `pso1-online.exe` |

The two DLLs share a build filename. Keep them in separate folders. The deployment names are `profapi.dll` for the player DLL, `pso-dynamic-vds.dll` for the VDS DLL and `pso-dynamic-backend.exe` for the backend.

## Build from source

1. Install Visual Studio 2026 with **Desktop development with C++**, the MSVC **v145** toolset and Windows SDK **10.0**.
2. Open the solution for the component you want to build.
   - [Player solution](pso1-player/pso1-onlinedll.slnx)
   - [VDS solution](pso1-vds/pso1-onlinedll.slnx)
   - [Backend solution](pso1-backend/pso1-online.slnx)
3. Select **Release** and **x64** and choose **Build Solution**.
4. Find the output under `x64/Release` in the corresponding solution directory.

## Runtime

The backend listens on Windows loopback at `127.0.0.1:1338`. Match servers use UDP ports `7777–7800`. Running a deployment also requires a compatible game installation, a configured HTTPS reverse proxy and the server's private runtime configuration. Review the existing service URLs and Windows paths in the source when setting up a separate deployment. Keep the player, VDS and backend protocol versions in sync.

The game client, game assets and private server data are supplied separately. The updater lives in the [PSOLauncher repository](https://github.com/skyzehook/PSOLauncher).

## Credits

Generated Unreal Engine bindings retain their [Dumper-7 attribution](https://github.com/Encryqed/Dumper-7).
