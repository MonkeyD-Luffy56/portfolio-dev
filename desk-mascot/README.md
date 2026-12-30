# DeskMascot

A desk-pet robot face for the Arduino UNO R4 WiFi with a GC9A01 1.28" round screen and the Digital & Analog IO board.

- `DeskMascotBLE.ino` - Bluetooth version with the green IO board, controlled from the phone page
- `DeskMascotTwin.ino` - two round screens (one big eye each), no green board; everything comes from the phone. Both screens share SCK D13, MOSI D11, DC D9, RST D8; CS is D10 (left) and D7 (right)
- `DeskMascotTFT.ino` - standalone Wi-Fi clock version (set your Wi-Fi name and password in the sketch)

Phone remote: open https://tanmay-shivsharan.vercel.app/mascot-remote.html in the Bluefy browser on iPhone (or Chrome on Android) and tap Connect.

Libraries: Adafruit GC9A01A, Adafruit GFX, ArduinoBLE.

## Juniper (ClaudeVoice on the PC)

`DeskMascotTwin.ino` also listens on its USB cable. Plug the board into the PC that runs ClaudeVoice and its eyes follow her: thinking (eyes up and away, thought dots), talking (eyes bounce with her voice), listening, asleep, her moods, and her replies typed as subtitles. The phone page keeps working over Bluetooth at the same time and shows "Juniper linked".

- Same one-line commands as Bluetooth, plus `J` + a letter for her: `t` thinking, `s0`-`s9` talking, `n` listening, `z` asleep, `i` none of those; `h` happy, `e` excited, `c` curious, `w` surprised, `q` confused, `v` love, `f` nervous, `d` dizzy; `J?` asks who it is (the board answers `DESKMASCOT JUNIPER 1`), `J0` means she's closing.
- Juniper only writes to a UNO R4 WiFi that answers `J?` that way, and lets go of the port while the Arduino IDE compiles or uploads. Close the IDE's Serial Monitor while she's linked.
- Her ways are in the eyes even without her: curious looks round between moods, excited when you come back to the camera, a twinkle when something's exciting.
- New moods for the phone: `M7` curious, `M8` thinking, `M9` excited. The status line has a sixth number: 1 while Juniper is linked.

## Chatbot

The phone page has a chat box. Replies come from Gemini through `api/chat.js` (a Vercel function), show on the round screen and set the mascot's mood.

Setup, once: in Vercel → this project → Settings → Environment Variables add

- `GEMINI_API_KEY` – free key from https://aistudio.google.com/apikey
- `MASCOT_PASS` – any passcode; the phone page asks for it once

then redeploy. The key stays on the server and never reaches the phone.

## Phone apps

- `android/` - native Kotlin app (Bluetooth, tilt/shake, mic, camera face-follow, chat, photo crop). Build with Android Studio or `gradle assembleRelease`.
- `ios/` - native SwiftUI app for iPhone. Needs a Mac with Xcode; see `ios/README.md`.
- The web remote (`/mascot-remote.html`) still works in Bluefy on iPhone and Chrome on Android.
