# Real Chess 3D: Android app with offline Nearby multiplayer

Same game, packaged as an Android app. Multiplayer uses Google **Nearby Connections**: two phones find each
other over Bluetooth / Wi-Fi with **no internet, no server and no codes**.

- Host: Multiplayer > Create > Create room.
- Guest: Multiplayer > Join. The room appears in the list (name, flag, time control). Tap Join.
- After that, moves, chat, clock, voice chat and the host's room (blinds, TV, remote, phone, lights,
  weather, time of day) go straight from phone to phone. The guest only watches the host's room.

The 3D engine, chess rules, physics, Stockfish engine and flag images are all bundled in `www/lib`,
so the whole app also works with no internet at all.

## Build the APK

You need Node.js 24 or newer (the current LTS; Capacitor 9 requires it) and Android Studio (it brings the Android SDK and JDK).

1. In this folder run: `npm install`
2. Run: `npx cap sync android`
3. Run: `npx cap open android` (opens the project in Android Studio; let Gradle finish syncing)
4. Build > Build Bundle(s) / APK(s) > Build APK(s).
   The file is `android/app/build/outputs/apk/debug/app-debug.apk`; copy it to both phones and install it
   (allow "install unknown apps" when asked).

Or from a terminal: `cd android && ./gradlew assembleDebug`.

Both phones need Google Play services (normal for Android phones) and Bluetooth and Wi-Fi switched on.
Android will ask for "Nearby devices" permission the first time (and Location on Android 12 and older).
Voice chat also asks for the microphone.

## Where things are

- `www/index.html`: the game (edit this, then run `npx cap sync android`).
- `android/app/src/main/java/com/realchess3d/app/NearbyPlugin.java`: the Nearby Connections plugin.
- `android/app/src/main/java/com/realchess3d/app/MainActivity.java`: registers the plugin, keeps the screen on.
- `android/app/build.gradle`: adds `play-services-nearby`. `AndroidManifest.xml`: the permissions.

## Notes

- Nearby Connections works with exactly two players (`P2P_POINT_TO_POINT`).
- Opening `www/index.html` in a normal browser works for single player, but Nearby needs the app.
- For a release build for the Play Store, sign it with your own key (Build > Generate Signed Bundle / APK).
