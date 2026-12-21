# AACP Companion

Android 13 or newer. The Java service connects to the original NBT and the local WebView shows both AACP slots.
The USB route requires the helper and the per-car key from #186. Keep the car parked and powered during an update.

1. Install a USB-capable release with the PC installer first. Enable USB debugging, start wired Android Auto and
   approve only your own head unit. Alternatively connect over Wi-Fi or Ethernet.
2. Open the app on a trusted link. The first SSH key is pinned automatically across transports. Compare its
   fingerprint under Settings. A changed key stops the connection. Verify the replacement independently before
   forgetting the pin. The factory login is built in. An override is encrypted with Android Keystore.
3. Download a release or open a Python installer ZIP from Files. Check both versions and the proposed slot.
   Leave the running slot intact for fallback. Only install releases from a source you trust.
4. Keep the cable connected. After the update, restart and check that the expected version boots and becomes proven.

Tap the source on Home or open Settings. Choose Official AACP, JayJay's fork (pre-releases on) or Custom.
A preset saves and checks immediately. Tap Download on Home or choose Other versions… for up to ten recent
releases. You can reinstall or roll back. Companion refuses to overwrite the running slot.

Each install records the repository or local ZIP filename and version in the slot's `source` file.
A version-only match against a cached preset is labelled as an estimate. If the source is unknown or
ambiguous, the slot says “Installed outside Companion”.

The public GitHub check caches the release for four hours and uses ETags. Downloads require a matching checksum. The app accepts asset redirects only
to HTTPS on github.com, release-assets.githubusercontent.com and objects.githubusercontent.com. If a release uses another CDN, use Files instead.
For picked ZIPs, select the matching SHA256SUMS.txt on the review screen to check the archive too.
Payload hashes are always checked. The same publisher supplies both files and releases are unsigned.

More includes switching slots, sharing a diagnostic ZIP, repairing or removing the USB key and uninstalling.
Use the network route for repair, disabling USB or removal. Review logs for private information before sharing.

## Recovery and change history

Before installing, changing the startup slot, restoring or uninstalling, Companion saves a snapshot on
this phone. More → Snapshots shows up to ten snapshots within a 64 MiB total. Restore checks the head
unit and file hashes, saves a new snapshot, then writes and verifies each file before renaming it.
Keep the phone connected and restart afterwards. Passwords and keys are excluded. After an uninstall,
you may need network SSH, the original installer and USB repair to recover credentials and reconnect.
More → Change history shows the latest 500 actions, including interrupted writes.

To replace the build you are running, use More → Replace the running build. Review also offers this
when the other slot is empty or broken. Confirm twice. Companion first selects the other slot or installs
the chosen ZIP there if necessary. Restart and wait for Proven before continuing with the original slot.
If Companion had to install the ZIP in both slots, both will contain the same build. If startup fails,
reconnect and choose Restore snapshot. The head unit must be reachable for a restore.

The diagnostic ZIP follows the upstream installer’s file list and adds `companion.log` with action
times and results. Credential files and detected secrets are excluded. Restart checks the running
slot, selected slot and legacy runtime for `nbt_reset` before offering a manual restart.

## Updating Companion

The published 0.4.0 APK can update 0.3.0 in place. From 0.2.0, Companion checks for its own updates at launch
at most every four hours. Settings lets you disable automatic checks, change the public repository
(default `willytheazn/nbt-aacp`) or check now. This is independent of the AACP ZIP source.
Companion looks for the highest numeric version on the first page of GitHub releases, including pre-releases
such as `companion-test-0.4.0`, with an `AACP-Companion-*.apk` and `SHA256SUMS.txt`.

Tap Update to download. If prompted, allow installs from Companion in Android settings and tap Update again.
The checksum, package name and signing certificates must match and the version code must increase.
Android asks you to confirm installation. Finish any AACP installation first.

## Build and test

Use a JDK 21 or later, Android platform 36 or later, Build Tools 36.0.0, Node.js, Python 3, zip and openssl.
Point ANDROID_JAR at android.jar, BT at the Build Tools directory and SDK at a directory containing
jsch.jar (com.github.mwiede:jsch:2.28.9) and json.jar (org.json:json:20250517, host tests only).
See the companion workflow for dependency URLs. Install playwright-core under SDK and set CHROMIUM to a local browser.

```sh
./build-host.sh
./test-ui.sh
./build-apk.sh
```

The default host suite uses a generated release. Set LOCAL_RELEASE_ZIP to the original v2026.12.14.48
Python release ZIP for a pinned, 28-file golden comparison. For the Linux helper test, set USBLINK_SOURCE
to the root of the #186 checkout and install gcc. SSH_TEST_PYTHON selects a Python with Paramiko 3.x for
the two loopback SSH races. The browser suite writes phone screenshots to build/screens or IMAGES.

The APK stays in `build/`. The build creates `~/.local/share/aacp-companion/test.p12` and a random
`password` file alongside it on first use. For an existing checkout move both files from `build/` first.
Keep both private and backed up outside the repository. Use the same key for every published update.
CI uploads only the test APK. Fresh runners use different keys and cannot update the published build.
See NOTICE for JSch licensing.
