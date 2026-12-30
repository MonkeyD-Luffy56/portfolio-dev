# DeskMascot

A desk-pet robot face for the Arduino UNO R4 WiFi with a GC9A01 1.28" round screen and the Digital & Analog IO board.

- `DeskMascotBLE.ino` - Bluetooth version with the green IO board, controlled from the phone page
- `DeskMascotTwin.ino` - two round screens (one big eye each), no green board; everything comes from the phone. Both screens share SCK D13, MOSI D11, DC D9, RST D8; CS is D10 (left) and D7 (right)
- `DeskMascotTFT.ino` - standalone Wi-Fi clock version (set your Wi-Fi name and password in the sketch)

Phone remote: open https://tanmay-shivsharan.vercel.app/mascot-remote.html in the Bluefy browser on iPhone (or Chrome on Android) and tap Connect.

Libraries: Adafruit GC9A01A, Adafruit GFX, ArduinoBLE.

## Juniper (ClaudeVoice on the PC)

`DeskMascotTwin.ino` also listens on its USB cable. Plug the board into the PC that runs ClaudeVoice and its eyes follow her: thinking (eyes up and away, thought dots), talking (eyes bounce with her voice), listening, asleep, her moods, and her replies typed as subtitles. The phone page keeps working over Bluetooth at the same time and shows "Juniper linked".

- Same one-line commands as Bluetooth, plus `J` + a letter for her: `t` thinking, `s0`-`s9` talking, `n` listening, `z` asleep, `i` none of those; `h` happy, `e` excited, `c` curious, `w` surprised, `q` confused, `v` love, `f` nervous, `d` dizzy; `J?` asks who it is (the board answers `DESKMASCOT JUNIPER 2`), `Jk` + 6 digits shows the chat code, `J0` means she's closing.
- Juniper only writes to a UNO R4 WiFi that answers `J?` that way, and lets go of the port while the Arduino IDE compiles or uploads. Close the IDE's Serial Monitor while she's linked.
- Her ways are in the eyes even without her: springy eyes that overshoot a little and settle, a pixel glint that follows the look, tiny quick darts, a squash on every blink, the eye on the side she looks at a bit bigger; happy is closed ^ ^ arches with pink cheeks; sad droops at the outer corners; annoyed slants down to the nose; a wink when you pet it; curious looks round between moods, excited when you come back to the camera.
- While Juniper walks or climbs on the PC screen the eyes follow her (`L` lines).
- New moods for the phone: `M7` curious, `M8` thinking, `M9` excited, `M10` sad, `M11` annoyed. Her `Ju` sad and `Ja` annoyed too. The status line has a sixth number: 1 while Juniper is linked.

## Videos, web pages, your cursor and Juniper (from ClaudeVoice)

- **Your cursor:** ClaudeVoice's `tools/desk-display/install.ps1` adds a virtual monitor (the signed [Virtual Display Driver](https://github.com/VirtualDrivers/Virtual-Display-Driver)), 480×240, beside your screen: the two round screens side by side. Move the cursor past the edge of your screen and the board draws it over its eyes. Nothing else of Windows shows there; a window that lands on it is moved back.
- **Web pages:** links Juniper opens go to a small browser on the **left screen** (its own Chrome profile, laid out like a phone, 320 CSS pixels wide drawn at 240), while both eyes move, small, to the **right screen**, with Juniper walking along its bottom between them. Click, scroll and type on it with your own cursor; Alt+Left goes back. "Close the tab" closes it, "put it on my screen" moves it to your PC. Private-looking pages (passwords, banks, payments, codes) are blacked out.
- **Juniper:** now and then she walks off the side of your PC screen and around on its two screens, drawn by the board itself over the eyes (the eyes stay where they are). Drag her from the PC screen and drop her onto them, or pick her up there and carry her back.
- **Videos:** "play *name* on the desk mascot": same picture on both eyes, sound on the PC.
- **Speed:** about 34 fps (up to 40) on the eyes: shapes are filled a row at a time, each 32-pixel piece of a row only goes to the screen if it changed, and the SPI unit sends 32-bit words without reading back. The frame-rate line in the Serial Monitor shows where the time goes (`d` ms a frame, `p` of it sending). ClaudeVoice asks for a faster cable (2,000,000, then 1,000,000, then 460,800 baud) and the board goes back to 115,200 by itself if that doesn't work. A web page sends only the parts that change; the cursor and Juniper cost a few bytes a move.

Commands from ClaudeVoice: `Q<w>,<h>,<colours>` + palette + colour numbers (her pose), `O<screen>,<x>,<y>,<scale>,<flip>` / `O-` (where she is), `H<screen>,<x>,<y>` / `H-` (the cursor), `Zt1` / `Zt0` (page mode on/off; then `Z1,...` patches for the left screen), `U<baud>` (faster cable), and `Z<screens>,<x left>,<x right>,<y>,<w>,<h>,<format>,<scale>,<clear>` + pixels for videos (answered `z` once drawn).

## Chatbot (Claude, as Juniper)

The phone page's chat box goes to Claude, not Gemini: phone → Bluetooth → board → USB → ClaudeVoice, which asks Claude (on your own Claude plan, no API key) and sends the reply back the same way. It's typed on the eyes and read out on the phone.

- It needs the board plugged into the PC with ClaudeVoice running (the page says "Juniper linked").
- The first time, tap **Show code**: a 6-digit code appears on the eyes (first 3 digits left, last 3 right) for 30 seconds. Type it in once; the phone keeps it. ClaudeVoice keeps the code in `desk_code.txt` (delete that file for a new code). Five wrong codes lock the chat for ten minutes.
- Anything Juniper would need your yes for gets a no from the desk chat: ask on the PC or in the phone app for those.
- Lines: `A` + code, `B` + up to 19 bytes of text, `E` send, `G` show the code (the board passes these on as `P` + the line). Replies come back on characteristic `…0005` (notify): `0` start, `+` + a piece, `1` end of a message, `2` done, `!code` / `!locked` / `!busy` / `!wait` / `!pc` refused.

`api/chat.js` (Gemini) is still there for the native apps' chat.

## Wi-Fi (optional)

The UNO R4 WiFi can't use Wi-Fi and Bluetooth at the same time, so it picks one by itself (`USE_WIFI 2`, the default):

- It starts on Bluetooth, so the phone page works, and stays there while ClaudeVoice is on the USB cable or a phone is connected (cable + Bluetooth gives you both).
- After 20 s with neither (on a power bank, say) it restarts on Wi-Fi and ClaudeVoice finds it there. If ClaudeVoice turns up on the cable later, it goes back to Bluetooth.
- If the network isn't there, it goes back to Bluetooth and waits 5 minutes before trying again. Unplugged and plugged back in, it always starts on Bluetooth.
- `USE_WIFI 1` keeps it on Wi-Fi, `USE_WIFI 0` on Bluetooth.

1. Copy `arduino_secrets.example.h` to `arduino_secrets.h` next to the sketch and fill in the network name and password. It's in `.gitignore`: never commit it. A Windows Mobile Hotspot must be set to the 2.4 GHz band (Settings → Network & internet → Mobile hotspot → Properties → Edit).
2. Upload. At start the eyes show the board's address (`192.168` | `.137.23`).
3. ClaudeVoice finds it by itself on this PC's Mobile Hotspot (Windows Settings → Network → Mobile hotspot: addresses `192.168.137.x`). On another network, set `CLAUDE_VOICE_DESK_MASCOT_HOST` to the address shown.

College Wi-Fi usually won't work: networks that ask for a username as well as a password (WPA2-Enterprise, eduroam) aren't supported by the board's Wi-Fi chip, and networks with a login web page (captive portal) can't be signed in from it. Use a phone hotspot, or the laptop's Mobile Hotspot sharing the college connection, instead. Some colleges also block devices from seeing each other on their network, which a hotspot avoids.

Same lines as the cable, on TCP port 8766.

## Phone apps

- `android/` - native Kotlin app (Bluetooth, tilt/shake, mic, camera face-follow, chat, photo crop). Build with Android Studio or `gradle assembleRelease`.
- `ios/` - native SwiftUI app for iPhone. Needs a Mac with Xcode; see `ios/README.md`.
- The web remote (`/mascot-remote.html`) still works in Bluefy on iPhone and Chrome on Android.
