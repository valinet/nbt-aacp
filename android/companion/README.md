# AACP Companion

Android 13 or newer. The Java service connects to the original NBT and the local WebView shows both AACP slots.
The USB route requires the helper and the per-car key from #186. Keep the car parked and powered during an update.

1. Install a USB-capable release with the PC installer first. Enable USB debugging, start wired Android Auto and
   approve only your own head unit. Alternatively connect over Wi-Fi or Ethernet.
2. Open the app on a trusted link. The first SSH key is pinned automatically across transports. Compare its
   fingerprint under Settings. A changed key stops the connection. Verify the replacement independently before
   forgetting the pin. The factory login is built in. An override is encrypted with Android Keystore.
3. Download a newer release or open a Python installer ZIP from Files. Check both versions and the proposed slot.
   Leave the running slot intact for fallback. Only install releases from a source you trust.
4. Keep the cable connected. After the update, restart and check that the expected version boots and becomes proven.

The public GitHub check caches the release for four hours and uses ETags. Settings can change the repository,
include pre-releases or check now. Downloads require a matching checksum. The app accepts asset redirects only
to HTTPS on github.com and objects.githubusercontent.com. If a release uses another CDN, use Files instead.
For picked ZIPs, select the matching SHA256SUMS.txt on the review screen to check the archive too.
Payload hashes are always checked. The same publisher supplies both files and releases are unsigned.

More includes switching slots, sharing a diagnostic ZIP, repairing or removing the USB key and uninstalling.
Use the network route for repair, disabling USB or removal. Review logs for private information before sharing.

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

The APK, random test signing password and test key stay in build/. Keep the key to update a local test install.
CI uploads only the test APK. Release signing is separate. See NOTICE for JSch licensing.
