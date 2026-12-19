# Releasing

Releases are GitHub Releases of https://github.com/lilium360/FZH-Resurrection. Installed launchers
check `https://github.com/lilium360/FZH-Resurrection/releases/latest/download/latest.json` at start
and from About > Check for updates (Tauri updater plugin, `plugins.updater` in
`launcher/src-tauri/tauri.conf.json`). An update is installed only if its signature matches the
public key built into the launcher, and only for the version the signature was made for
(`requireSignedVersion`).

## Signing key (once)

```
cd launcher
npm run tauri signer generate -- -w %USERPROFILE%\.tauri\fzh-resurrection.key
```

- The private key (`fzh-resurrection.key`) and its password stay with the owner, outside the repo
  (a password manager, plus an offline backup). Losing either means installed launchers can never
  update again: players would have to reinstall by hand.
- The public key (`fzh-resurrection.key.pub`) goes, as its text content, into
  `launcher/src-tauri/tauri.conf.json` > `plugins.updater.pubkey`, in place of
  `UPDATER-PUBLIC-KEY-NOT-SET`. Commit that change. While the placeholder is there the launcher
  builds and runs, but updates are off: About shows no update controls and each start logs
  "Updates are off: this build has no update key."

## Shared shader list key (once)

The Cloudflare server signs the shared shader list, and the launcher prepares a list only when its
signature matches the public key built into it (docs/launcher-contract.md, "Shared shader list").
Until that key is set, launchers fetch no shared list and keep the one they ship.

```
cd server\cloudflare
node tools\shader-list-key.mjs
```

It prints two lines and writes nothing to disk:

- `SHADER_LIST_KEY=<secret>`: give the part after `=` to the Worker as a secret, never in a file of
  the repo: `npx wrangler secret put SHADER_LIST_KEY` and paste it. Keep a copy with the owner
  (password manager plus an offline backup). Whoever has it can sign lists every launcher with the
  public key accepts. Losing it means a new pair and a launcher release before lists flow again.
- `public key: RW...`: put it in `launcher/src-tauri/src/sharedlist.rs`, `PUBLIC_KEY`, in place
  of `PUBKEY_PLACEHOLDER` (`SHADER-LIST-PUBLIC-KEY-NOT-SET`), and commit. Launchers built from then
  on check lists with it. A debug build reads `FZH_SHADER_LIST_PUBKEY` instead, for tests with a
  throwaway pair.

Changing the pair: set the new secret, release a launcher with the new public key. The server signs
its current list again with the new key the next time a manifest is asked for, so launchers with
the old key refuse it from then on (they keep the list they have) until they update.

Sending entries is on for cache format 9.10.7 only (the emulator logs it as "Shader cache format
9.10.7"): `UPLOAD_FORMATS` in `sharedlist.rs` lists it, because the emulator writes those files
field by field, with nothing of its memory and no native code (the contract explains it), as it
has since 7.7.4. The formats before 7.7.4 (7.6.3 and older) carry fragments of the emulator's
memory and must never be added there. When the emulator moves to a new cache format, set
`UPLOAD_FORMATS` to it only after checking that `vk_pipeline_serialization.cpp` still writes every
field through `Out` (no struct copied as its bytes, no pointer) and a cache of it was checked the
same way (leak scan, two recordings compared).

## The release script

`tools\release.ps1` does the steps of "Building a release" from 3 on, "latest.json" and, with
`-Publish`, "Publishing". It refuses to run without the update key in `tauri.conf.json`, with
uncommitted changes, with different versions in the three files, or when the tag exists.

```
$env:TAURI_SIGNING_PRIVATE_KEY = "$env:USERPROFILE\.tauri\fzh-resurrection.key"
powershell -ExecutionPolicy Bypass -File tools\release.ps1 -Server <public server address> -NotesFile <notes.txt> -Publish
```

`-NotesFile` is a UTF-8 text file in the format of "Release notes" below; `-Notes "<text>"` gives
the same text on the command line instead. The script writes them, line breaks included, into
`latest.json` and into `release-notes.txt` next to it, which `gh` reads as the body of the GitHub
release (`--notes-file`: notes passed as an argument lose their double quotes).
`tools\release-notes.ps1` holds the reading of the notes and the writing of `latest.json`, so they
can be tried without a build.

The key is `TAURI_SIGNING_PRIVATE_KEY`, else `%USERPROFILE%\.tauri\fzh-resurrection.key`. The
password is `TAURI_SIGNING_PRIVATE_KEY_PASSWORD`, else the one kept in Windows Credential Manager,
else the script asks for it, which keeps it out of the command history. `-StorePassword` asks
for the password once and keeps it in Credential Manager as `FZH Resurrection/update-key`,
readable only by this Windows user; `-ForgetPassword` removes it. Whoever can run programs as
that user can then sign an update: store it only on a PC you trust.

Without `-Publish` the script stops after writing the installer, its `.sig`, `latest.json` and
`release-notes.txt` in `launcher/src-tauri/target/release/bundle/nsis/`.

## Release notes

Sections with a heading line (`New`, `Improvements`, `Fixes`; leave out a section with nothing in
it), each followed by its changes on lines that start with `- `, and a blank line between sections:

```
New
- Players online are shown above the PLAY button.

Fixes
- The nerve gas mine shows its own picture in the loadout.
```

The launcher (About > What's new, and What's new on the update banner) shows each heading as a
small section title over its list. When no line starts with `-` or `*`, every line is one change
of a single list without headings: the format of the releases up to 0.6.1. Launchers up to 0.6.1
show every non-empty line as a list item, headings included. On GitHub the release body shows the
headings as plain lines over their lists.

## Building a release

1. Build the emulator (`emulator/`) in Release; `shadps4.exe` must come from a clean tree, so the
   bundled `commit.txt` has no `-dirty` suffix.
2. Make the shader list (optional). Every player's launcher translates all the game's shaders
   from their own files before the first match with or without it; the list only adds pipeline
   keys (which shaders go together, with which state) to their cache, so those pipelines are
   built before play too. It must be of the cache format of the emulator being released
   (9.10.7 for now; the emulator ignores a list of another format). Play a few matches with that
   emulator on a data folder of its own (or let the warm-up run: `start_shader_warmup`, which the
   launcher's interface no longer offers, or `tools\warmup-cache.ps1`), so that its cache
   `run\user\cache\CUSA11182` is recorded with this emulator, then, with the revision of its
   `Run: Revision` log line:

   ```
   python tools\shader-pack.py build <data>\run\user\cache\CUSA11182 --revision <revision> --out <folder> --no-code
   ```

   and copy `<folder>\<id>.fzhpack` to `launcher\shaders\CUSA11182.fzhpack` (ignored by git), or
   set `FZH_SHADER_LIST` to it. The build bundles it as `shaders\CUSA11182.fzhpack`
   (`bundle-emulator: shader list ...` in its output). Keep the list of the previous release when
   the emulator did not change: a new list is prepared once more on every player's PC. A new
   emulator makes every player's launcher translate the shaders again anyway (about two minutes).
3. Set the same version (SemVer, e.g. `0.2.0`) in `launcher/package.json`,
   `launcher/src-tauri/Cargo.toml` and `launcher/src-tauri/tauri.conf.json`; run `npm install` and
   `cargo check` once so `package-lock.json` and `Cargo.lock` follow. The updater only offers a
   version higher than the installed one.
4. Build, from `launcher/`, in a shell that holds the key (never in a file of the repo; `.env` files
   are not read for these variables):

   ```
   set TAURI_SIGNING_PRIVATE_KEY=%USERPROFILE%\.tauri\fzh-resurrection.key
   set TAURI_SIGNING_PRIVATE_KEY_PASSWORD=<password>
   set FZH_DEFAULT_SERVER=<public server address>
   npm run tauri build
   ```

   `TAURI_SIGNING_PRIVATE_KEY` takes the path of the key file or its content. See
   [building.md](building.md) for `FZH_DEFAULT_SERVER`. When the community server has moved, also
   set `FZH_FORMER_SERVERS` to its former address (`-FormerServers` of the script), so that players
   stay signed in. The installer's source link points at the
   repository; the GPL requires the corresponding source to be offered with the binaries, which the
   tag `v<version>` of the release commit does (Publishing, below), so build from that commit.
5. In `launcher/src-tauri/target/release/bundle/nsis/`:
   - `FZH Resurrection_<version>_x64-setup.exe`: the installer, for new players and for the updater;
   - `FZH Resurrection_<version>_x64-setup.exe.sig`: its signature (one line of base64 text).

   Neither holds game files, accounts or keys. Without `TAURI_SIGNING_PRIVATE_KEY` the build writes
   the installer, then stops with "A public key has been found, but no private key" (exit code 1)
   and no `.sig`. For a local test build without the key, turn the updater artifacts off:
   `npm run tauri build -- --config "{\"bundle\":{\"createUpdaterArtifacts\":false}}"`.

## latest.json

Write it by hand next to the installer:

```json
{
  "version": "0.2.0",
  "notes": "New\n- First change\n\nFixes\n- Second change",
  "pub_date": "2026-12-01T12:00:00Z",
  "platforms": {
    "windows-x86_64": {
      "signature": "<the whole content of the .sig file>",
      "url": "https://github.com/lilium360/FZH-Resurrection/releases/download/v0.2.0/FZH.Resurrection_0.2.0_x64-setup.exe"
    }
  }
}
```

- `version` must equal the version built in; `pub_date` is RFC 3339.
- `notes`: the release notes (above), with `\n` between lines.
- `url` is the download link of the uploaded installer. GitHub replaces the spaces of an uploaded
  file name with dots: copy the link from the published release rather than typing it.
- Every platform listed must be valid; list only `windows-x86_64`.

## Publishing

1. Tag the release commit `v<version>` and push the tag.
2. Create a GitHub Release on that tag (not a draft, not a pre-release: `releases/latest` skips
   both) and upload the installer, its `.sig` and `latest.json`. The launcher does not read the
   `.sig` file (the signature travels inside `latest.json`); it is there for anyone who wants to
   check the installer.
3. Check that `https://github.com/lilium360/FZH-Resurrection/releases/latest/download/latest.json`
   returns the new file.

## Checking an update

On a PC with the previous version installed (from its own installer):

1. Start the launcher. The log shows "Launcher <version> available" and a banner offers the update.
2. About > What's new shows the notes; Download shows the progress, then "Version <version> ready".
3. Restart and update asks for confirmation; the launcher closes, the installer runs without
   questions (`installMode: passive`) and the new version opens. About shows the new version.
4. With the game or the shader warm-up running, Download and Restart and update are refused. A
   download whose signature does not match ends with "Update download failed" and installs nothing.
