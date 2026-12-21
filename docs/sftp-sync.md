# Native SFTP save synchronization (experimental)

## Status and scope

This feature is optional at build time (`DEVILUTIONX_SFTP_SYNC=OFF` by default)
and disabled by default in the game. It uses SSH/SFTP directly from C++, without
a separate synchronization service, external client or changes to the game save
format. **Do not enable it for irreplaceable saves until the platform builds,
automated tests and a two-device test with disposable saves have passed.**

The implementation was developed against DevilutionX `1.6.0-dev`, Git revision
`9c2c93887`. See [Validation](#validation) for test coverage and platform status.

### Architecture and integration plan

| Area | Existing implementation | Integration |
| --- | --- | --- |
| Save paths | `Source/utils/paths.cpp`: SDL preference directory, portable mode with local `diablo.ini`, explicit path overrides | Read the resolved `paths::PrefPath()`, not a guessed OS-specific directory. |
| Characters and stash | `Source/pfile.cpp`, `Source/loadsave.cpp`, MPQ reader/writer. The official Hellfire mod specifies `saveExtension=hsv`. | Capture complete, closed archives; validate expected hero or stash entries before upload and installation. |
| Startup | `Source/menu.cpp`, `mainmenu_select_hero_dialog` | Cancellable synchronization before character enumeration. |
| Settings | `Source/DiabloUI/settingsmenu.cpp` and the existing list, edit and progress dialogs | New Save synchronization category with localized UI strings. |
| Gameplay / exit | `SaveGame`, `pfile_update`, character creation, multiplayer game-loop exit, regular main-menu exit | Capture only after complete character/stash save boundaries. Background transfer, latest pending capture replaces older pending captures. |
| Android | Existing SDL Activity, Gradle and TV launcher; manifest already permits INTERNET | Shared C++ core; Android Keystore credential storage and password-class IME. |
| Networking | Asio for multiplayer TCP, ZeroTier for an alternate provider, libsodium for packet encryption; none is an SFTP implementation | Existing Asio for socket setup; libssh2 for SSH and SFTP; bundled PicoSHA2 for SHA-256. |
| Tests | CMake/CTest and GoogleTest | Backend-independent snapshot tests; optional real SFTP test. |

The save directory is selected by the same code as the game. Normally on Windows
it is the SDL preference path under the user's data directory, on Linux under
the user's XDG data directory, on macOS under Application Support, and on Android
the application's SDL-managed data directory. Portable installations and custom
save paths can differ. The app ID and platform storage permissions also affect
Android save access. Do not copy data based only on these example locations.

## Server requirements

Use an up-to-date SSH server with SFTP (e.g. OpenSSH), sufficient disk space for
multiple complete save generations, and a dedicated directory accessible only
to the synchronization user. It must support creating/removing directories,
reading/writing files, listing directory entries, and renaming a new file within
one filesystem. SFTP calls must not silently overwrite an existing destination
when an ordinary no-overwrite rename is requested. Do not share the directory
with a different synchronization tool or manually upload raw saves there.

### Example: restricted OpenSSH user on Linux

This example requires server administrator access. Adapt names and paths to your
distribution and hosting policy; a managed web host may already offer jailed
SFTP users. Keep an existing administrator session open while testing any SSH
configuration change.

1. Create a dedicated account (for example `dvl-sync`) with no interactive
   shell and a separate chroot. Set a strong unique password using the OS
   account management tool, or install an authorized SSH public key.
2. Keep the chroot and its parent directories owned by root and not writable by
   other users. Create a writable child directory, for example:

   ```sh
   sudo install -d -o root -g root -m 0755 /srv/dvl-sftp
   sudo install -d -o dvl-sync -g dvl-sync -m 0700 /srv/dvl-sftp/sync
   ```

3. In an appropriate OpenSSH server configuration file, append a user-specific
   restriction (do not duplicate the global SFTP subsystem declaration):

   ```text
   Match User dvl-sync
       ChrootDirectory /srv/dvl-sftp
       ForceCommand internal-sftp
       DisableForwarding yes
       PermitTTY no
       X11Forwarding no
   ```

   Use the server's authentication policy for passwords or public keys. If
   specifying an external `AuthorizedKeysFile`, make it readable by sshd and
   restrict write access to the administrator. The chroot must be separate from
   the public web root. See the [OpenSSH sshd_config manual](https://man.openbsd.org/sshd_config)
   for exact server configuration semantics.

4. Validate the server configuration with `sudo sshd -t`, then reload the SSH
   service using your distribution's documented procedure. Verify that the
   account can use SFTP only and sees `/sync` as a writable directory. Do not
   enable interactive shell access or forwarding simply to make synchronization
   work.

### Host key

The game pins a SHA-256 fingerprint of the **server host public key** (not
your user's SSH login key). It stores pins as 64 lowercase hexadecimal
characters and also accepts the standard OpenSSH `SHA256:` base64 fingerprint
in the manual entry field.

If the pin is not yet set, choose **Retrieve server host key** or **Test
connection**. A background operation connects to the configured host and port,
completes only the SSH handshake, and retrieves the public key's fingerprint.
No username, password, private key or save files are sent in this operation.
A dialog displays the endpoint and standard fingerprint. Cancel is selected
by default. The game stores the pin only after deliberate confirmation and
before a separate authenticated connection can start.

Prefer comparing the fingerprint via an independent, already trusted channel.
If you cannot verify it, explicitly trusting the first observed key is
trust on first use (TOFU): it protects subsequent connections against key
changes, but an intercepted first connection could establish a false pin.
For example, on the server, if the negotiated host key is Ed25519:

```sh
awk '{print $2}' /etc/ssh/ssh_host_ed25519_key.pub | base64 -d | sha256sum
```

Use the hexadecimal digest, excluding whitespace and the final filename marker.
If the server negotiates a different host key algorithm, calculate the digest
for that actual public key. SSH negotiation may select an alternate host key
depending on libssh2's crypto backend. Never accept a newly presented key just
because the connection asks for one. The configured fingerprint must match
before any username/password or key-authentication request can be sent. A
changed key fails closed. No retrieved key can automatically replace an
existing pin. Verify legitimate server key rotation independently before
manually updating the host key field; the new pin also creates a new local
baseline namespace. Editing the configured host or port clears the previous
pin and requires explicit setup for the new endpoint. See
[libssh2's host-key API](https://libssh2.org/libssh2_session_hostkey.html).

## Configure in the game

Use **Settings → Save synchronization** in a build compiled with the feature.

1. Enter the SFTP server hostname, port (usually 22), username and server
   directory. New configurations default to `/` (the SFTP account's visible
   root). Keep this default only if that root is the dedicated sync directory;
   otherwise specify a dedicated writable subdirectory, e.g. `/sync`.
   Existing explicitly configured directories are not changed.
2. Choose **Retrieve server host key** or **Test connection**, review the
   displayed fingerprint and explicitly trust it after verification (or enter
   a known fingerprint manually). If using username/password authentication,
   leave the private SSH key file field empty.
3. Enter the password after the endpoint fields and host key. For key
   authentication, enter the path to the device-local private key file and its
   passphrase (if any). Keep the private key in protected OS storage. Path and
   key format support depend on libssh2 and its crypto backend; do not copy
   private keys into the server sync directory. Key-file selection is a text
   field, not a file picker. **Test connection** prompts for the password if
   absent when no private key file is configured. The test checks the pin,
   authentication and directory listing without touching any game save or
   creating a server generation. Success does not prove write permissions.
4. Enable synchronization and select automatic download/upload. Synchronize now
   explicitly performs a full comparison even if automatic synchronization is
   disabled. The status and last-success entries display their details when
   selected.
5. On the first device with the authoritative saves, start with an **empty
   dedicated server directory** and use Synchronize now. With it finished,
   connect a second device using the same server directory, pin and user. If it
   has existing different saves, sync stops instead of overwriting them.

The menu uses the normal list navigation, SDL text input and cancelable progress
dialog. Mouse, keyboard and mapped controller navigation are supported by the
existing UI framework; Android uses its software keyboard including on TV if
the device provides one. A physical keyboard can make long fingerprints and
paths easier to enter. The workflow has been exercised on an Android phone and an Android TV;
not every input-device combination has been tested. Password text is masked
in-game, clipboard copy/cut is suppressed
in that field, and the Android IME is requested to use password input without
suggestions. As with other apps, the OS/input method is part of the trust boundary.

### Credentials and configuration

- Windows: Windows Credential Manager, machine-local generic credential for the
  logged-in user, keyed by the endpoint fingerprint.
- Android API 23+: AES-GCM encrypted values in private app preferences; the AES
  key is held in Android Keystore. If the Keystore is unavailable or the
  encryption fails, the password is session-only. Android 21–22, Linux and macOS
  currently also use session-only passwords/passphrases, with no plaintext disk
  fallback. An unencrypted private key remains a sensitive file under the user's
  control, not a credential stored by this feature.
- The nonsecret connection settings are stored in `.sftp-sync/settings` in the
  resolved local save directory. The credential value is not in this file, in
  `diablo.ini` or in synchronization snapshots. Endpoint changes load a
  credential only for the new endpoint. To clear a stored credential for an
  endpoint, enter an empty password/passphrase while that endpoint is selected.
- The server directory and username are settings, not secrets, but can reveal
  personal information. Do not publish your configuration or state directory.

## Save files and synchronization

The exact allowlist for packed saves is:

| Type | Filename(s), slot 0–98 |
| --- | --- |
| Diablo full | `single_<n>.sv`, `multi_<n>.sv` |
| Hellfire full | `single_<n>.hsv`, `multi_<n>.hsv` |
| Shareware | `spawn_<n>.sv`, `share_<n>.sv` (and corresponding official Hellfire namespace if present) |
| Shared stash | `stash.sv`, `stash.hsv`, `stash_spawn.sv`, `stash_spawn.hsv` |

The packed archive contains its own hero, game/level data, hotkeys and extended
item data as applicable. Stash archives can contain both singleplayer and
multiplayer stash entries. Files are transferred verbatim. MPQ game assets,
`diablo.ini`, arbitrary mod namespaces, demo reference files, temporary files,
logs and credentials are excluded. Unpacked save builds are not supported.

Before character selection, the enabled directions are evaluated in a background
worker. You can cancel or proceed locally after a network failure. During
gameplay the worker only uploads an immutable capture taken on the main thread
after the save writers close; downloads are never applied in an active game.
Completed character creation and the existing complete hero/stash save boundaries
schedule captures. Standalone level-transition/hero-only writes are included
at a later complete save boundary or next menu synchronization. The newest
waiting capture replaces older waiting captures. Regular game/menu exit waits
for outstanding work using a cancelable progress dialog.

If offline or the app is killed, game saves still use the normal local format.
The common baseline (not a timestamp) makes unsynchronized changes detectable
on the next synchronization. A killed app cannot guarantee a final upload;
Android power/lifecycle events can interrupt a transfer. Do not switch to a
second device until the first has completed synchronization if possible.

### Data safety / wire format

The local SHA-256 baseline is stored per server, port, user, directory and pinned
host key in `.sftp-sync/<endpoint-hash>.baseline`. A separate last-success
timestamp is display-only. Without a trusted baseline two different nonempty
collections conflict.

A complete server snapshot is an immutable file named
`snapshot-<16-digit-generation>-<64-hex-SHA256>`. The counter is numeric and
zero-padded, independently of retention. It cannot wrap: publication is
refused at the maximum generation. Each snapshot contains a fixed version
header and, for each allowlisted name, a size, per-file SHA-256 and exact bytes.
It is not a new game-save format; it is only the transport envelope. The whole
collection is treated as one unit because a character and stash may be related.
Temporary files are in `sync-lock/owner-<unique-id>/upload` (older builds used
`sync-lock/upload`). Sync first obtains an exclusive directory lock (`sync-lock`),
creates a unique owner subdirectory, verifies the latest committed generation,
writes temporarily, reads back the uploaded bytes, and then renames to a new
generation without replacing old generations. A transfer interruption cannot
publish incomplete bytes; previous generations remain untouched until a
successful synchronization permits retention cleanup.

When leaving the running game (including direct Quit Game on desktop and
returning to the main menu on Android), the game waits for the current upload
and the latest queued save set before tearing down its UI. Cancel requests
allow the network worker to finish releasing its lock before the dialog closes.
Once a lock-creation request has been sent, its response is awaited for up to
10 seconds even on cancellation, so an acknowledged lock can be removed safely.
A verified, published upload retains its baseline even when removing the lock
fails; the game reports the lock cleanup failure separately.

An OS force-stop, crash, lost connection or ambiguous SFTP response can still
leave `sync-lock` behind. SFTP alone cannot prove that a different device is no
longer writing, so the game never automatically expires or steals a lock.
Before character selection or during **Synchronize now**, a recognized lock
offers **Retry synchronization**, **Release lock**, and **Cancel**. Close
DevilutionX completely on every other device before selecting Release lock.
The client reconnects to the pinned server and checks that the lock identity
still matches the observed lock. It then moves the lock to a unique
`sync-lock-abandoned-*` directory before attempting to remove only its known
temporary upload and empty directories. Unrecognized or changed locks are
not removed; cleanup failures can leave a nonblocking abandoned directory.
Committed snapshots are never modified by recovery. Owner-specific paths
prevent an older worker using the new implementation from publishing a moved
temporary upload or releasing a different owner's lock. Upgrade all devices
before using lock recovery; an older active client uses a shared temporary path.
Never confirm release when another client may still be running.

If the dialog cannot recognize the lock (e.g. unknown content or server
permissions), close **all** clients, back up the directory, and rename only
`sync-lock` to a unique `sync-lock-abandoned-*` name manually. Leave all
`snapshot-*` files unchanged. Resume on the device with the latest local save.

### Server backup retention

By default, the game keeps the latest **10 complete generations** (the current
generation and nine previous versions). In Settings → Save synchronization,
**Server generations to keep** accepts 2–100, or 0 for unlimited history.
Older configurations without this setting adopt the default; changing the
limit does not change the credential or conflict baseline identity. Each
device applies its own configured limit, so use the same value on all devices
sharing a server directory. A device with a lower limit can remove backups
that another device would otherwise have kept.

Cleanup runs under the same exclusive server lock after a successful upload,
or after an upload-enabled comparison with identical local and server sets.
The latest and one previous committed snapshot are verified before any
removal. Only older, strictly named, hash-verified, decodable snapshots are
removed; the SFTP backend refuses symlinks, directories and arbitrary paths.
The current generation and at least one previous generation are retained.
Neither a failed upload nor a conflict nor a download-only operation prunes
history. Local backups are unaffected. Offline clients retain their baseline
hashes, so an expired server generation does not remove conflict detection.

A cleanup failure does not invalidate a successfully published save. It is
reported separately and retried after a later eligible synchronization.
Unreadable or corrupted backup generations are not removed automatically.
Retention is a generation count, not a byte quota: a new snapshot must fit on
the server before cleanup starts, and interrupted cleanup can temporarily
leave additional generations. Keep independent backups for long-term history.
Verifying the newest and obsolete files before deletion can increase SFTP
traffic. Once a generation ages out it cannot be restored from this server
directory unless independently backed up.

For downloads, all bytes are bounded and checked before installing. Every
original is backed up as a separate file under
`.sftp-sync/backups/<timestamp>-<suffix>/`. Incoming files are staged and
checked in its `incoming` subdirectory. A durable recovery marker in
`.sftp-sync/transaction/` is written before replacing any local saves. The game
uses atomic per-file replacement and attempts file/directory flushes as supported
by the OS; the complete multi-file set is not a single filesystem operation.
The marker blocks subsequent character selection if an interruption leaves a
partially installed set. The user must restore the backup before proceeding.

### Local backup retention

The game automatically keeps the latest **three verified, completed local
backup events**, shared between ordinary downloads and explicit conflict choices.
There is no separate configuration or restore menu. Each event resides in
`.sftp-sync/backups/<timestamp>-<suffix>/`. Its root contains the previous
local files; after a conflict choice, the `server/` subdirectory contains the
other complete set. A conflict choice uses one event, not two.

Cleanup only runs after a new backup has been written and verified, and never
while a local recovery transaction is pending. A `.complete` manifest records
the archived file names and SHA-256 hashes. Only matching managed backups can
be removed. Unmarked backups created by older builds (including the old
`conflicts/` directory), partial backups, modified backups and unrelated files
are intentionally never deleted automatically. Cleanup errors may also leave
extra copies. The limit is a count, not a byte quota. Retain independent backups
for long-term recovery. Manual recovery is described below.

A server lock can remain if a client crashes or connection cleanup fails. There
is no unattended lock expiration: another device must never steal a potentially
live writer's lock.

## Conflict management

Automatic overwrites are prevented when:

- both local and remote sets changed relative to the common baseline;
- both devices already contain different saves on initial setup;
- a previously synchronized filename is absent (deletion is not propagated);
- the server generation rolled back or has inconsistent metadata;
- local files changed again while a download was being prepared.

Even changes in different characters stop as a collection-level conflict,
rather than risking duplicated/lost stash items. When both complete sets are
available and their server snapshot is verified, a conflict dialog opens before
character selection or when selecting **Synchronize now**. Cancel is the
default. The dialog displays both timestamps in the device's local timezone:
the latest modification time of the local save files and the modification time
of the verified server snapshot (normally its upload time). These can reflect
a transfer rather than an in-game action, and clocks can differ. If a timestamp
is unavailable, it is shown as unknown. Timestamps are for the user's decision
only; hashes and the exact generation still determine conflicts. The options are:

- **Keep local version:** publish the entire local set as a new generation;
  do not prune any previous server generations in this operation.
- **Use server version:** install the entire verified server set locally. Files
  missing from the selected set are removed from active saves only after the
  complete original set is backed up and a recovery marker is written.
- **Cancel:** change neither set.

Each non-cancel choice between two existing sets automatically verifies and stores the complete local and
server sets in one local backup event as described above. These backups follow
the local three-event limit, independent of server retention. The conflict
action is bound to the exact server generation that was shown; if another
device publishes a generation in the meantime, no version is replaced. The game
never silently merges slots or stash data.

Background uploads never open a replacement dialog during play. If all server
snapshots have disappeared from a previously synchronized directory and valid
local saves remain, before character selection or during **Synchronize now**
the game offers a separate confirmation to **Upload local saves**. Cancel is
the default. Choose this only on the device with the most up-to-date saves.
The entire local set, including the stash, is published without modifying local
saves. The generation number advances past the device's last recorded server
generation instead of restarting at one. If another device has repopulated
the directory by the time the lock is reacquired, the upload is refused and
a new synchronization is required. An explicit restoration can make other
devices with divergent or more recent baselines report their own conflict.
Invalid/corrupt snapshots, unreadable directories and an empty local set are
not treated as an empty server eligible for restoration. Follow manual recovery
for those exceptional cases.

For exceptional conflicts that cannot be handled by the dialog:

1. Stop play and synchronization on **all** devices. Make independent copies of
   every local save directory and retain all server generations.
2. Compare the complete local and server sets. Extract a server generation using
   the recovery tool below. Decide which set is authoritative; where necessary
   keep both as complete backups rather than manually mixing character slots and
   stash files.
3. If keeping the server set, while the game is closed on the other device
   archive its local allowlisted files separately and copy the verified complete
   server set in their place. If needed, archive that endpoint's local baseline
   (not the actual saves), so the next sync can establish a fresh baseline.
4. If keeping the local set instead, the safest route is a **new empty dedicated
   server subdirectory**, with the original generations retained. Upload the
   chosen complete set there, and configure other devices only after backing
   them up. This avoids destructive remote history edits.

A deliberate game-side deletion is not synchronized automatically. If both
nonempty sets can be verified, the explicit conflict choices above can select
a set that omits an archived save. A completely empty local collection still
requires the explicit fresh-directory procedure once all devices' saves are
independently backed up.

## Recovery

### Local installation interrupted

1. Close the game on all devices. Do not continue playing a partially replaced
   collection, and do not manually delete the recovery marker first.
2. Copy the full local save directory and `.sftp-sync` to a separate safe place.
3. Read `.sftp-sync/transaction/backup.txt` to identify the original backup
   directory in `.sftp-sync/backups`. If the marker was created without the
   reference, investigate the most recent backup folders rather than guessing.
4. Compare the original backup's allowlisted files with those currently present.
   Move the currently installed allowlisted files to a separate archive
   directory, and restore the **complete original set** from the backup root
   (not `incoming`). New files introduced by the failed installation should
   not remain in the restored set. Check the original set on a disposable copy.
5. Only once restored and backed up, move the `transaction` directory out of
   `.sftp-sync`. The next synchronization will compare the restored files with
   the baseline. Do not erase the only copy of a save.

### Restore from server history

Download a chosen committed `snapshot-...` file from the server with an
administrator's normal file transfer mechanism. The optional offline recovery
script uses Python 3 to verify the generation's hash and all individual save
hashes, then extract **only** allowlisted saves to a new output directory:

```sh
python tools/extract_sftp_snapshot.py /path/to/snapshot-0000000000000001-<hash> /path/to/new-recovery-directory
```

Replace the example placeholder with the actual filename. The recovery script
refuses an existing output directory and never writes to the game saves by
itself. Verify the extracted set using a test installation before following
the explicit local/server conflict-resolution procedure above. Do not rename
a historical generation to a newer generation: its name and hash are part of
the protocol. Keep independent server backups outside the writable SFTP account.

## Build and installation

See [building.md](building.md) for the project's usual dependencies and
platform instructions. Build requires CMake >= 3.22, a suitable C++23 compiler,
the platform-specific existing DevilutionX dependencies, libssh2 >= 1.10
(prefer a maintained release with OpenSSL or another supported crypto backend)
and the existing Asio dependency. Use SDL2/SDL3, packed saves and network support.

### Windows x64

Install Visual Studio 2022 with Desktop development with C++, Windows SDK,
CMake, Ninja, Git and vcpkg. In the x64 developer prompt set `VCPKG_ROOT` to
the vcpkg checkout used for the manifest, then:

```powershell
cmake --preset msvc-x64-Release -DDEVILUTIONX_SFTP_SYNC=ON -DDISCORD_INTEGRATION=OFF -DUSE_GETTEXT_FROM_VCPKG=ON
cmake --build --preset msvc-x64-Release
ctest --test-dir build/msvc-x64-Release --output-on-failure -C Release
```

The manifest enables the `sftp-sync` dependency feature and libssh2's OpenSSL
backend. Run the resulting game executable from the build directory with its
usual runtime libraries and assets. Use a separate test preference/save path
or a disposable portable directory; do not launch first tests against your
existing Windows saves. A build without this feature is unchanged:
`-DDEVILUTIONX_SFTP_SYNC=OFF`.

### Android ARM64 / ARM32 / Android TV

Use Android Studio (or JDK 17+ and the Gradle wrapper), SDK platform 35,
NDK `29.0.14206865`, CMake 3.31 or newer and the other standard dependencies.
Cross-compile/install libssh2 and its crypto dependencies for `arm64-v8a`
with the same NDK/minimum API, preferably static libraries with PIC. Point
CMake at the Android package prefix, never at the Windows/Linux desktop
library. For instance, a suitable vcpkg `arm64-android` installation containing
libssh2 and OpenSSL can be used if built with the required NDK/API. Exact
cross-package discovery is toolchain-dependent and has not been validated.

From `android-project`, build the debug variant using the feature-specific
Gradle properties (Windows PowerShell example):

```powershell
.\gradlew.bat :app:assembleDebug -PSFTP_SYNC "-PSFTP_CMAKE_PREFIX_PATH=C:/path/to/arm64-android/prefix"
```

The flag selects ARM64 by default and disables native tests for the APK.
For 32-bit Android TV devices, specify `-PSFTP_ANDROID_ABI=armeabi-v7a` and
the corresponding ARM32 libssh2/OpenSSL dependency prefix. Use the same
debug signing key for updates of an existing debug installation.
The regular debug
APK package ID ends in `.dev` and is a separate application from the official
release. This is preferred for test saves and Android TV testing. Install the
debug APK with Android Studio or ADB on an authorized device; the existing
Leanback launcher configuration is retained. The official release and a
self-signed release generally cannot update one another when signing keys
differ. **Do not uninstall the official app to bypass a signature mismatch.**
First export/backup its saves using supported Android/device mechanisms and
test the separate debug installation. Both variants currently use the same
Android TV launcher banner; check the app name (`DevilutionX (Dev)`) or
package ID to distinguish them. Importing game MPQs copies them into the app
directory, so ensure enough free space and verify successful startup before
removing the separate downloaded source files. Android app signing and package-specific
storage are not handled by SFTP sync itself.

### Linux / macOS

Use the usual build instructions and an installed libssh2 development package
(or a CMake/vcpkg package) for that platform. For example:

```sh
cmake -S . -B build/sftp -DCMAKE_BUILD_TYPE=Release -DDEVILUTIONX_SFTP_SYNC=ON
cmake --build build/sftp --parallel
ctest --test-dir build/sftp --output-on-failure
```

Other platforms, SDL1, `NONET` and `UNPACKED_SAVES` are explicitly unavailable
with the feature enabled. Distributors enabling the feature must include the
applicable libssh2 and crypto-backend notices with their packages.

## Validation

The unit and integration test sources are `test/save_sync_test.cpp` and
`test/save_sync_sftp_test.cpp`. They use simulated saves in an in-memory
backend and disposable temporary directories, not actual player saves.

Coverage includes first upload/download, Diablo and Hellfire save namespaces,
shared-stash consistency, offline retry, lock contention and recovery,
interrupted/corrupted transfers, cancellation, hash and generation validation,
conflict choices and stale decisions, server restoration, retention limits,
local recovery markers and backup protection. The mock backend tests error
propagation; the real SFTP fixture exercises libssh2 and OpenSSH.

The local integration test is opt-in. It requires a loopback host, a disposable
username starting with `dvl-test`, and an empty disposable remote directory
whose final component starts with `devilutionx-sftp-test-`:

- `DVL_SFTP_TEST_ALLOW_WRITE=yes`
- `DVL_SFTP_TEST_HOST` (127.0.0.1, ::1 or localhost), `DVL_SFTP_TEST_PORT`
- `DVL_SFTP_TEST_USER`, `DVL_SFTP_TEST_DIRECTORY`, `DVL_SFTP_TEST_HOST_KEY`,
  `DVL_SFTP_TEST_PASSWORD` (disposable credentials only)
- Optional `DVL_SFTP_TEST_PRIVATE_KEY` for an authorized disposable client key.

Run `ctest -R SaveSyncSftp --output-on-failure` in an SFTP-enabled build.
The real-server case is skipped if it is not explicitly enabled. The additional
Linux CI job builds with SFTP enabled, runs the normal CTest cases, and invokes
`test/run_sftp_integration_test.sh` separately for the integration test. This
creates a disposable, loopback-only OpenSSH server and test account, then
removes them. It must run only on a disposable Linux CI runner, test VM or
container with OpenSSH installed, never on a production server. The existing
regular CI jobs continue to build without the feature enabled.

For an isolated Linux test system with the enabled build already compiled:

```sh
sudo bash test/run_sftp_integration_test.sh "$PWD/build/sftp/save_sync_sftp_test"
```

Final development verification on 2026-12-21, using isolated local build and
test environments after PR-preparation and formatting changes:

| Configuration | Result |
| --- | --- |
| Formatting and translation validation | Clang-format 18 and the existing translation validator passed. |
| Linux x64, feature-enabled full build | 770 CTest cases passed, zero failures or skips. |
| Linux x64, feature-disabled full build | 736 CTest cases passed, zero failures or skips. |
| Linux x64, feature-enabled quick suite | 30 simulated/local tests + 4 SFTP tests passed, including the disposable OpenSSH fixture; none skipped. |
| Windows x64, MinGW cross-build | Final ZIP built successfully. Manual synchronization, saving, orderly exit and conflict choice were tested during development. |
| Android ARM64, debug APK | Final APK built successfully; signature and ABI verified. An earlier build was tested on a phone. |
| Android ARM32, debug APK on Android 11 TV | Final APK built successfully; signature and ABI verified. An earlier build was tested on an Android 11 TV. |
| Device handoff and recovery | The tester reported successful play and automatic save handoff between TV, phone and PC, in-game abandoned-lock recovery and empty-server restoration. |

The full and quick feature-enabled runs include the generation-boundary regression
tests and real password/private-key authentication against disposable OpenSSH.
No production credentials or actual player saves were used in automated tests.
Android debug packaging reported non-fatal metadata signature warnings and, for
the arm32-only debug APK, a 64-bit distribution warning; v1 and v2 signature
verification succeeded for both ABIs. The final cross-built packages have not
been separately retested on devices after the PR-preparation edits.

Linux/macOS desktop gameplay, SDL3 with SFTP enabled, release-signed Android
builds, Windows MSVC/vcpkg, encrypted private-key passphrases and all
controller/touch configurations remain unverified. Upstream CI has not yet run
on this branch; the native CI fixture is separate from the local test setup
used for the recorded results.

For device testing, use independent backups and disposable characters. Include
an item transfer between the shared stash and a character, differing initial
save sets, offline play, app force-stop, explicit lock recovery and a subsequent
sync on a second device. Do not rely on production saves for crash tests.

## Troubleshooting and known limitations

| Status or problem | Safest next step |
| --- | --- |
| Host key mismatch | Verify the server's actual host public key independently. Do not disable verification. |
| Authentication failed | Check username, password/key path, passphrase and server policy. Set endpoint details before password. |
| Connection or transfer failed | Check hostname/port, SFTP access and firewall. Continue offline if needed. |
| Locked or not writable | Check permissions. For a recognized lock use **Retry synchronization** or, only after closing all other clients, **Release lock**. For an unrecognized lock follow the manual procedure above. |
| SFTP lock could not be released | A connection or server error interrupted lock cleanup. If the upload was already verified and published, its local baseline is retained. Close all clients before recovering an abandoned lock as described above. |
| Hash integrity failure | Retain all generations; inspect storage/disk errors and use a verified previous generation. |
| Local data error | Check access, free disk space, valid packed MPQ archives, or leftover `.new` state files. Never delete saves to fix this. |
| Recovery required | Follow the local recovery procedure before character selection. |
| Conflicting files or deletion | Both copies remain protected. Follow explicit conflict management. |
| No password persisted | Secure credential storage may be unavailable; re-enter it for this session. |
| Server backup cleanup incomplete | The save sync may have succeeded. Check write/delete permissions, disk errors, or corrupted older snapshots; cleanup is retried on a later eligible successful synchronization. |
| Slow sync | Changed generations are transferred as complete snapshots, not deltas. Backup verification can add transfer traffic when the retention limit is reached. Unchanged, already verified generations normally require only a metadata check. |

The worker uses a 10-second connection setup deadline and a 120-second operation
deadline, with cooperative cancellation and a short cleanup attempt; platform
DNS resolution and OS shutdown can outlast the nominal timeout. Local capture,
hashing/verification for installation and disk replacement involve bounded
local disk/CPU work; very large save collections may briefly affect frame times
or consume substantial memory. Each archive is capped at 64 MiB and each
snapshot at 256 MiB. No automatic compression or delta transfer. Server
retention bounds the normal generation count, not the byte usage, and local
retention keeps three verified events (unmanaged or failed backups can remain).
To avoid redundant transfers, a client can reuse the hashes of its last
verified generation when the server still lists exactly that immutable,
SHA-256-addressed snapshot. The remote file must be regular and have a valid
size, which must also match the expected size when the local collection is
unchanged. This is not a continuous server-side integrity scan: same-name,
same-size corruption may not be noticed until that generation is actually read.
All downloads for installation, explicit conflict resolutions, temporary
uploads and snapshots examined for backup deletion are still hash-verified.
Use independent backups and monitor server
disk usage. The protocol coordinates
clients using this feature on different devices; running multiple game processes
against the same local save directory is unsupported. Remote history provides
logical versioning, not a substitute for independent backups or protection
against a compromised server/admin. Sudden hardware/power failure durability
depends on the server and local filesystem.

Automatic recovery/rollback, Linux/macOS secret stores, a private-key file
picker, robust background Android lifecycle
integration, hardened resource limits and a validated release build are future
work. The implemented safety fallback is to stop rather than guess which
version to overwrite.
