# Firewall Zero Hour Reborn

A private, personal fork of **[FZH:Resurrection](https://github.com/lilium360/FZH-Resurrection) by lilium360**, the PCVR port of Firewall Zero Hour. All credit for the port goes to lilium360; this copy only adds some extras for a few friends to try, and is not an official release.

Extras in Reborn:
- Graphics: "Lighting and detail" settings (shadows, view distance, ambient occlusion, reflections, detail, texture memory)
- Free left arm: take the hand off the gun, reload by hand off the chest ("Manual reload"), grip lock by double-press
- Grenades thrown from the left hand
- REBORN title picture (optional)

The settings work is being offered back to FZH:Resurrection. Licensed under GPL-2.0-or-later, as the original.

---

<p align="center">
  <img src="docs/images/fzh-banner.jpg" alt="FZH Resurrection">
</p>

<p align="center">
  <a href="https://discord.gg/uuPp7hKHTm"><img src="https://img.shields.io/badge/Join%20the%20Discord-FZH%3A%20Resurrection-5865F2?style=for-the-badge&logo=discord&logoColor=white" alt="Join the Discord"></a>
  <br>Setup help, find players, release news
</p>

# FZH Resurrection

**Firewall Zero Hour (PS4, CUSA11182 v1.83) running on a PC VR headset, with online multiplayer
on a community server or one you host yourself.**

The emulator is a modified [shadPS4](https://github.com/shadps4-emu/shadPS4), built from the
[Farpoint PC VR fork](https://github.com/evertec82/Farpoint), that renders to the headset through
OpenXR. A Windows launcher handles game setup, accounts, friends and updates. The community server
runs on Cloudflare's free plan; private servers (shadNet, a progression backend and a P2P relay)
can be hosted by anyone.

> **No game files are included.** Each player needs their own legally obtained dump of the game.
> This project is not affiliated with or endorsed by First Contact Entertainment or Sony
> Interactive Entertainment. Firewall Zero Hour, PlayStation and PlayStation VR are trademarks of
> their respective owners, named only to identify the game this software runs. All other
> trademarks and copyrights belong to their respective owners.

<p align="center">
  <a href="#how-you-can-help">How you can help</a> ·
  <a href="#status">Status</a> ·
  <a href="#what-you-need">What you need</a> ·
  <a href="#quick-start">Quick start</a> ·
  <a href="#online">Online</a> ·
  <a href="#hosting-a-server">Hosting a server</a> ·
  <a href="#building-from-source">Building from source</a> ·
  <a href="#repository-layout">Repository layout</a> ·
  <a href="#credits-and-licence">Credits</a>
</p>

## How you can help

When two players cannot connect directly, their traffic goes through another player who can reach both of them. Every player's emulator serves as a relay from its P2P port while in a match, and the server keeps the list of available relays. If no reachable player is online, two players behind a strict NAT (Type 3) cannot connect to each other.

The most useful thing you can do is play with an open NAT. The launcher's Advanced screen shows your NAT type in PlayStation wording: Type 1 (open) or Type 2 (moderate) means other players can reach you and your connection can carry traffic for those who cannot connect directly; Type 3 (strict) means you depend on someone else being reachable. Forwarding the game's P2P UDP port on your router is usually enough to become reachable.

For setup help and finding players, join the [Discord server](https://discord.gg/uuPp7hKHTm). For bug reports and suggestions, use [Issues](https://github.com/lilium360/FZH-Resurrection/issues) or [Discussions](https://github.com/lilium360/FZH-Resurrection/discussions).

## Status

This is an early release. Only the European release (CUSA11182) with update 1.83 is supported.
The launcher rejects the USA release (CUSA09831) and other update versions.

## What you need

- Your own, legally obtained dump of Firewall Zero Hour: the base game (CUSA11182) and update
  1.83, as PKG files or an extracted folder. When installing from PKG files the launcher extracts
  the game, which takes about 60.1 GB of disk space.
- A PC VR headset with an OpenXR runtime. The game is played with the Aim controller (emulated on
  the right VR controller) or with a DualShock 4.
- 64-bit Windows.

## Quick start

1. Download the installer from
   [Releases](https://github.com/lilium360/FZH-Resurrection/releases) and run it. No
   administrator rights are needed.
2. The setup assistant asks for your game folder. If you have PKG files, the launcher extracts
   them (about 60.1 GB). Your dump is never modified: the launcher keeps its own files in its
   data folder.
3. Create your account: choose a user name (Online ID) and save the recovery code the launcher
   shows. The code is shown once and cannot be recovered.
4. Play. On the first launch Windows may ask whether the emulator can use networks: choose Allow,
   at least for private networks, so other players can connect to you directly.

The launcher checks for updates when it starts and from About > Check for updates, and installs
them itself. Before the first match the launcher prepares shaders on your PC from your game
dump, using a list it ships with; registered players also contribute and receive a shared list
of entries found by others (shader identifiers and pipeline settings only, no game code or
personal data). An optional warm-up can compile more shaders by running solo training matches
in a window on the monitor, taking 12 to 46 minutes.

## Online

- **Accounts.** You choose a user name (Online ID) and nothing else: no email, no password. The
  launcher shows a recovery code once. That code is the only way to sign in on another PC or after
  reinstalling. It cannot be shown again, reset or changed, and the server never sees it.
- **Friends.** Add friends and accept or decline requests in the launcher, by Online ID.
- **Matches.** Public matchmaking and private lobbies run on the server. Friends are invited from
  inside the headset: the + button in the main menu adds them to your squad, INVITE in the lobby
  invites them to that lobby, and the squad follows its leader into matches.
- **Connections.** Matches run directly between players. When players cannot reach each other,
  their traffic goes through another player who can reach both of them.

Accounts belong to the server they were created on. To play on a different server, turn on
"Use a private server" in the launcher's Advanced screen and enter the address.

## Hosting a server

A private server runs three services: shadNet (the PlayStation Network replacement, handling
accounts, friends and lobbies), a progression backend (player data, avatars, account registration)
and a P2P relay. Anyone can run one, on Linux with Docker or as plain processes. A group of
friends needs little more than one CPU core and 1 GB of memory.
See [docs/self-hosting.md](docs/self-hosting.md).

## Building from source

Requirements and instructions are in [docs/building.md](docs/building.md) and
[emulator/README.md](emulator/README.md). In short: Visual Studio 2022 or later with the C++
tools, LLVM 19 or later, Node.js 20 or later and Rust.

```
git clone --recurse-submodules https://github.com/lilium360/FZH-Resurrection
cd FZH-Resurrection
powershell -ExecutionPolicy Bypass -File emulator\build.ps1 -LlvmDir C:\path\to\LLVM
cd launcher
npm ci
npm run tauri build -- --config "{\"bundle\":{\"createUpdaterArtifacts\":false}}"
```

The installer ends up in `launcher/src-tauri/target/release/bundle/nsis/`. A build without
`FZH_DEFAULT_SERVER` defaults to `127.0.0.1`;
[docs/building.md](docs/building.md) explains how to set a different server, and
[docs/testing.md](docs/testing.md) how to run one locally. The update signature and key are
described in [docs/releasing.md](docs/releasing.md).

## Repository layout

| Folder | Contents |
|---|---|
| `emulator/` | Modified shadPS4: OpenXR rendering, the shadNet network stack, peer-to-peer play with relay fallback, the in-headset invitation banner |
| `launcher/` | Windows launcher (Tauri 2, TypeScript and Rust): game installation and setup, settings, accounts, friends, mods, updates |
| `server/` | Community server (Cloudflare Worker and Durable Object), shadNet build recipe, progression backend, relay, account tool, Docker and bare-metal set-ups |
| `patches/` | Emulator patches for the game executable (update 1.83) |
| `tools/` | Test scripts, scripted inputs, mod file reference implementation |
| `docs/` | [Building](docs/building.md), [self-hosting](docs/self-hosting.md), [testing](docs/testing.md), [releasing](docs/releasing.md), [launcher contract](docs/launcher-contract.md) |

## Credits and licence

The emulator is based on [shadPS4](https://github.com/shadps4-emu/shadPS4), through the
[Farpoint PC VR fork](https://github.com/evertec82/Farpoint) (itself derived from AstroQuest and
shadps4-arm64). Online play uses [shadNet](https://github.com/shadps4-emu/shadNet), built
unmodified by `server/shadnet/`.

FZH Resurrection is licensed under the GNU General Public License, version 2 or (at your option)
any later version ([LICENSE](LICENSE)). Components and their licences are listed in
[THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).
