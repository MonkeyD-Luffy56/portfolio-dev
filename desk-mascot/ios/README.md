# DeskMascot for iPhone (native SwiftUI app)

A real iPhone app for the DeskMascot desk robot. It uses its own Bluetooth (CoreBluetooth), Apple's
face finder (Vision), the motion sensors (CoreMotion), the mic, a photo cropper, and the chat server
on tanmay-shivsharan.vercel.app. It does the same things as the Android app and the web remote.

## What you need
- A **Mac** with **Xcode 15 or newer** (free from the Mac App Store).
- An **Apple ID**.
  - **Free Apple ID:** the app runs on your phone for **7 days**, then you plug in and press Run again.
  - **Paid Apple Developer account (about ₹8,700 a year):** it lasts a year, and you can share it with TestFlight.
- No Mac? A friend's Mac works. Build it once there, and Xcode installs it onto your phone over the cable.

## Build it (easiest: with XcodeGen)
1. In Terminal: `brew install xcodegen` (install Homebrew first from brew.sh if needed).
2. `cd` into this folder and run `xcodegen`. This creates `DeskMascot.xcodeproj`.
3. Open `DeskMascot.xcodeproj` in Xcode.
4. Click the **DeskMascot** target → **Signing & Capabilities** → choose your **Team** (your Apple ID).
   If Xcode says the bundle ID is taken, change `com.tanmay.deskmascot` to something unique,
   such as `com.yourname.deskmascot`.
5. Plug in your iPhone, pick it at the top of Xcode, and press **Run** (▶).
6. On the iPhone, open Settings → General → VPN & Device Management → trust your Apple ID.
   On iOS 16 and later, also turn on Settings → Privacy & Security → **Developer Mode**.

## Build it without XcodeGen
1. In Xcode: File → New → Project → iOS **App**. Name it `DeskMascot`, Interface **SwiftUI**, Language **Swift**.
2. Delete the `ContentView.swift` and `DeskMascotApp.swift` that Xcode made.
3. Drag every `.swift` file from the `DeskMascot` folder into the project, and tick "Copy items if needed".
4. Replace the project's `Assets.xcassets` with the one here, so you get the app icon.
5. Target → **Info** tab → add these keys, with any short explanation as the value:
   - `Privacy - Bluetooth Always Usage Description`
   - `Privacy - Camera Usage Description`
   - `Privacy - Microphone Usage Description`
   - `Privacy - Motion Usage Description`
6. Target → General → Minimum Deployments → **iOS 16.0**. Then follow steps 4–6 above.

## Files
- `BLE.swift`: Bluetooth link. Every write waits for the board and gives up after 4 s, so it can't freeze.
- `Sensors.swift`: tilt and shake, mic (claps and talking), and camera face-follow.
- `AppModel.swift`: status, commands, chat and photo sending.
- `Views.swift`: the round face preview, the photo cropper and the camera preview.
- `ContentView.swift`: the screen.
