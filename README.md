# PSOUE4

PSOUE4 contains the Windows C++ source for a Pro Soccer Online community server. It includes a player DLL for game-side integration, a VDS DLL for match servers, and an HTTP backend for custom lobbies, ranked matchmaking, and leaderboards.

The repository contains source code and Visual Studio projects. A compatible Pro Soccer Online installation is required to run the player and match server components. Game binaries, content packs, the web admin panel, and private server data are supplied separately.

## Repository layout

| Project | What it does | Build output | Deployment name |
| --- | --- | --- | --- |
| [pso1-player](pso1-player/) | Handles game sign-in, lobby browsing, custom lobby requests, ranked matchmaking UI, and leaderboards | `pso1-onlinedll.dll` | `profapi.dll` |
| [pso1-vds](pso1-vds/) | Runs inside each match server process and reports room state, player activity, and ranked results | `pso1-onlinedll.dll` | `pso-dynamic-vds.dll` |
| [pso1-backend](pso1-backend/) | Runs the HTTP API, allocates match servers, issues room admission tickets, and stores ranked standings | `pso1-online.exe` | `pso-dynamic-backend.exe` |

The player and VDS projects produce DLLs with the same filename. Keep their build outputs separate and rename each DLL according to the table before deployment.

## Requirements

### To build

- Visual Studio 2026 with the **Desktop development with C++** workload
- MSVC **v145** toolset and Windows SDK **10.0**
- The **Release | x64** build configuration

### To run

- A Windows host for the backend and match servers
- A compatible Pro Soccer Online installation. The current source targets **Beta 1.6.4** and DLL protocol **v17**.
- An HTTPS reverse proxy for the public game API
- A reachable server IP and inbound UDP ports **7777–7800** for matches
- Write access to the backend's local data directories and the match log directory

## Build from source

Clone the repository:

```powershell
git clone https://github.com/skyzehook/PSOUE4.git
cd PSOUE4
```

1. Open the [backend solution](pso1-backend/pso1-online.slnx), select **Release | x64**, and choose **Build Solution**.
2. Repeat for the [VDS solution](pso1-vds/pso1-onlinedll.slnx).
3. Repeat for the [player solution](pso1-player/pso1-onlinedll.slnx).
4. Find each build under `x64\Release` inside its corresponding project folder. Use the deployment filenames listed above when copying the files.

The included `SDK` folders contain generated Unreal Engine bindings used by the DLLs. Keep those files in their original locations when building.

## Set up the backend and match server

### 1. Prepare the server files

Install the compatible game build on the Windows host. Identify the full path to `ProSoccerOnline-Win64-Shipping.exe` inside `ProSoccerOnline\Binaries\Win64`.

Copy the backend executable and the VDS DLL into a deployment folder such as `C:\PSO-Relay-Test`:

```text
C:\PSO-Relay-Test\
├── pso-dynamic-backend.exe
├── pso-dynamic-vds.dll
└── admin-private\
```

The backend starts match server processes on demand and loads the VDS DLL from the path passed at startup.

### 2. Start the backend

Open PowerShell on the Windows host. Replace `YOUR_PUBLIC_GAME_IP` with the IP players use to reach the match server, and adjust the game executable path to match your installation.

```powershell
cd C:\PSO-Relay-Test

.\pso-dynamic-backend.exe `
  --direct-ip "YOUR_PUBLIC_GAME_IP" `
  --game "C:\pso1\ProSoccerOnline\Binaries\Win64\ProSoccerOnline-Win64-Shipping.exe" `
  --vds-dll "C:\PSO-Relay-Test\pso-dynamic-vds.dll"
```

The backend runs quietly. In another PowerShell window, check that it is listening:

```powershell
Invoke-RestMethod http://127.0.0.1:1338/health
```

A healthy response includes `status`, `requiredDllBuild`, `roomSlots`, and `gamePorts`. The current defaults are build **17**, **24** room slots, and ports **7777–7800**.

### 3. Configure the public endpoints

| Endpoint | Purpose |
| --- | --- |
| `127.0.0.1:1338` | Local HTTP backend on the Windows host |
| `https://<your-domain>/relay-test/` | Public API prefix for the player DLL |
| `<your-game-ip>:7777–7800/UDP` | Direct match connections |

Configure your HTTPS reverse proxy to forward approved public API requests under `/relay-test/` to the loopback backend, stripping the `/relay-test` prefix and preserving the query string. Set `X-PSO-Client-IP` at the trusted proxy from the actual client address, replacing any incoming value. Keep `/internal/` routes accessible only to local server components.

Allow inbound UDP `7777–7800` in Windows Firewall and in your hosting provider's network controls. The lobby list can load over HTTPS even when match UDP traffic is unreachable.

### 4. Configure the player build for your host

The checked-in player source points to the original `https://ohiohook.cc/relay-test/` deployment. For a separate deployment, review the service URLs in:

- [Player main.cpp](pso1-player/pso1-onlinedll/main.cpp)
- [Player host_network.hpp](pso1-player/pso1-onlinedll/host_network.hpp)
- [Player local_menu_return.hpp](pso1-player/pso1-onlinedll/local_menu_return.hpp)

Update them consistently and rebuild. Some game route replacements have fixed-length limits, so verify login, lobby browsing, creation, and joining after changing the hostname or prefix.

### 5. Install and test the player DLL

1. Close the game.
2. Copy the **player** build output to the compatible test installation as `ProSoccerOnline\Binaries\Win64\profapi.dll`.
3. Start the game and confirm that the main menu loads.
4. Create a custom lobby, then join it from a second client. This tests the HTTP API, room startup, and UDP connectivity.
5. Test ranked matchmaking separately if you plan to run ranked games.

[PSOLauncher](https://github.com/skyzehook/PSOLauncher) is maintained separately. If you distribute the player DLL through that launcher, publish the updated file and regenerate the update manifest.

## How the system works

1. **Sign-in** — The player DLL opens a signed game session. Guest sign-in is available without a browser. Steam profile names can be shown locally while signed-in Steam users still use a guest game session. Account-specific rewards require a valid verified account session.
2. **Lobby creation** — The player requests a custom lobby. The backend allocates a UDP port and starts a match server process with the VDS DLL.
3. **Room publication** — The VDS DLL registers the room and sends heartbeats. Once the room is ready, the backend adds it to the lobby list.
4. **Joining** — The backend issues a room admission ticket for the requesting player. The player then connects directly to the match server over UDP.
5. **Ranked matchmaking** — The backend queues players, creates a match, and sends the team and position assignments to the server. The VDS DLL reports the final result, and the backend applies it to the ranked ledger used by the leaderboard.

## Server data and logs

| Location | Contents |
| --- | --- |
| `C:\PSO-Security\` | Server signing key and moderation data |
| `C:\PSO-Relay-Test\admin-private\` | Private backend state, including the current ranked ledger |
| `pso-dynamic-logs\` next to the configured game EXE | Match server logs and process startup diagnostics |

Keep private server data outside the public web root and source repository. Preserve the server data directories across backend upgrades if you want to keep ranked standings and existing moderation records.

## Troubleshooting

| Symptom | What to check |
| --- | --- |
| `/health` does not respond | Check that the backend is running, the game EXE and VDS DLL paths are valid, and port `1338` is available locally. |
| `client_update_required` | Build and deploy matching player, VDS, and backend protocol versions. |
| Lobby creation returns an authorization error | Check that the proxy preserves the account session header, sets the trusted client IP header, and routes to the correct backend. |
| A lobby appears but joining stalls | Check the advertised game IP, the assigned UDP port, and firewall or provider rules. |
| A lobby closes before the match starts | Check `pso-dynamic-logs` for the room log and startup diagnostic file. |
| Ranked standings do not update | Check the match result and backend heartbeat, then verify that the backend can write the ranked ledger. |

## Credits and license

Generated Unreal Engine bindings retain their [Dumper-7](https://github.com/Encryqed/Dumper-7) attribution. See [LICENSE](LICENSE) for the repository license.
