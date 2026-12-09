# Universal Smart Access Control System (ESP8266 NodeMCU)

Standalone access controller: own Wi-Fi AP + local web dashboard, IR remote keypad (password + OTP), Servo **or** Solenoid lock, 16x2 I2C LCD, buzzer. No cloud, no internet.

> **Status:** written carefully but **not compiled or tested on hardware in this session**. Expect to fix a small compile/library-version issue or two. Test on the bench with the lock *not* installed in a door first.
> **Not for high-security deployment** without tamper protection, independent emergency/mechanical override, and proper security testing.

## Files
| File | Purpose |
|---|---|
| `SmartAccess.ino` | Firmware (all modules: AP, web, auth, OTP, IR, servo, solenoid, LCD, buzzer, timing, config, logger) |
| `types.h` | Config / OTP / log structs |
| `index_html.h` | Dashboard (HTML+CSS+JS) in PROGMEM (~14 KB flash, no filesystem needed) |

Keep all three in a folder named `SmartAccess`.

## Pre-code analysis (what drove the design)
- **RAM ~40 KB usable**: no ArduinoJson, JSON built with `snprintf` into one shared buffer; OTP + logs live in RAM only.
- **Flash**: dashboard ~14 KB, firmware well under 400 KB. Fits easily on 4 MB.
- **No RTC** on ESP8266: all times are relative to uptime. The dashboard converts to your phone's clock for display.
- **Boot-strap pins**: GPIO0/2/15 avoided for outputs. GPIO16 (D0) used for buzzer (no PWM/interrupt needed).
- **Servo + IR libs** both use timers; works in practice, but if servo jitters see Troubleshooting.
- **Web server** is the synchronous `ESP8266WebServer` (small, stable). Everything else is `millis()` based, no long `delay()`.

## Libraries (Arduino IDE)
- Board package: **esp8266 by ESP8266 Community, 3.x** (Boards Manager). Board: *NodeMCU 1.0 (ESP-12E Module)*, CPU 80 MHz.
- **IRremoteESP8266** (David Conran) - Library Manager.
- **LiquidCrystal I2C** by *Frank de Brabander* - Library Manager.
- Built into the core: `Servo`, `ESP8266WiFi`, `ESP8266WebServer`, `DNSServer`, `EEPROM`, `Wire`, BearSSL (SHA-256).

## GPIO map
| Function | NodeMCU pin | GPIO | Notes |
|---|---|---|---|
| IR receiver OUT | D5 | 14 | VS1838B/TSOP style, powered from 3.3 V |
| Servo signal | D6 | 12 | Servo power from **external 5 V**, not NodeMCU |
| Solenoid driver gate | D7 | 13 | Logic-level N-MOSFET gate via 100 Ω, **10 kΩ gate-to-GND pulldown** |
| Buzzer | D0 | 16 | Active buzzer through NPN (BC547/2N2222) + 1 kΩ base, 10 kΩ base pulldown |
| LCD SDA | D2 | 4 | I2C, address 0x27 or 0x3F (auto-detected) |
| LCD SCL | D1 | 5 | LCD module usually needs 5 V on VCC |
| Factory reset | D3 (FLASH) | 0 | Built-in FLASH button, hold 8 s *while running* |

Avoided: D3/GPIO0, D4/GPIO2, D8/GPIO15 (boot straps), D9/D10 (UART), SD pins.

## Wiring
**Power (important)**
- Servo: external **5 V, 2 A+** supply. Servo GND **must be joined** to NodeMCU GND (common ground). Add a 470-1000 µF capacitor across servo 5 V/GND.
- Solenoid: its own supply (typically **12 V**, check your coil). Never from NodeMCU pins or the 3.3 V regulator.
- NodeMCU: USB 5 V or `VIN` from a clean 5 V supply. All grounds common.

**Solenoid driver**
```
+12V ──┬── Solenoid ──┬── MOSFET Drain (IRLZ44N / logic-level, 3.3 V gate OK)
       │              │
       └─ 1N4007 ─────┘  (diode cathode to +12V, anode to Drain = flyback)
D7 ── 100Ω ── Gate ──┬── 10kΩ ── GND
                     Source ── GND (common with NodeMCU)
```
**Buzzer**: D0 → 1 kΩ → NPN base (+10 kΩ base→GND); buzzer + to 5 V (or 3.3 V), buzzer − to collector; emitter to GND.
**IR receiver**: VCC→3V3, GND→GND, OUT→D5. **LCD**: VCC→5V(VIN), GND, SDA→D2, SCL→D1.

## Install & flash
1. Install the board package and libraries above.
2. Open `SmartAccess.ino`, select *NodeMCU 1.0 (ESP-12E Module)*, upload speed 115200.
3. Upload. Serial monitor (115200) is optional; the firmware prints nothing sensitive.
4. On boot: solenoid output LOW, servo goes to locked angle (secure state).

## First-time setup (Wi-Fi + master password)
1. Connect phone to Wi-Fi `SmartAccess-XXXXXX`, default password **`SmartAccess`**.
2. Captive portal should pop up; otherwise open **http://192.168.4.1**.
3. Setup screen: choose **master password** (8-32 chars) and a **new access password** (4-8 digits). The default `123456` is rejected.
4. Do this immediately after powering up on site: until setup is done, whoever connects first can claim the device. Afterwards change the Wi-Fi SSID/password in **Device**.
5. Wi-Fi/SSID/passwords changes in Device need the master password and apply after **Restart**.

## IR remote learning
1. Dashboard → **IR Remote**. For each of `0-9, Enter, Clear, Cancel` press **Learn**, then press that button on your remote. LCD shows "IR Learning Mode / Press Remote Key".
2. Duplicate codes are refused ("Key Already Used").
3. Use **Start test mode** to see the hex code and which function it maps to without typing into the password buffer.
4. Re-learn any key any time; codes are saved in flash.
5. Entry: digits, then **Enter**. LCD shows `*` only. Entry clears after 15 s idle. 5 wrong tries = 30 s IR lockout.

## Access password, OTP
- **Access password**: Dashboard → Access. Needs master password every time (session alone is not enough). Length = digits you choose (4-8).
- **OTP**: OTP tab → set length, validity (min/sec), max uses (1 = single-use) → *Save OTP settings* → **Generate OTP**. The code is displayed **once** in the dashboard. Device stores only a salted SHA-256 hash in RAM.
- Enter OTP on the IR remote + Enter. Status: Active / Used / Expired / Revoked. **Revoke** works instantly.
- OTP validity and door-unlock duration are independent (e.g. valid 60 min, door open 30 s, 1 use).

## Testing the lock
**Servo**: Lock tab → mechanism *Servo*, locked 0°, unlocked 90° (adjust to your hinge/latch) → *Save* → *Test unlock*. It should move, hold for the unlock duration (Timing tab), then return. Keep angles at least 10° apart.
**Solenoid**: select *Solenoid*, set activation seconds (max 60) → *Test unlock*. Coil energizes then releases automatically (forced auto-relock protects the coil). Check MOSFET isn't hot; if it is, you need a logic-level part or larger driver.

## Security notes (honest list)
- Passwords are salted SHA-256; admin session token is sent in an `X-Token` header (not a cookie), so classic CSRF doesn't apply. Session idle timeout 5 min; one admin session at a time.
- Web login: 5 failures → 60 s lockout. Master password re-check for password/Wi-Fi/reset operations.
- **HTTP only** (no TLS on a tiny ESP8266): use a strong Wi-Fi password; anyone on the AP who can sniff traffic could capture the session.
- A 4-digit access code over IR is weak against shoulder-surfing and IR sniffing (IR is plain text). OTPs reduce but don't remove that.
- Physical access = factory reset (hold FLASH 8 s) wipes passwords. Put the board inside a tamper-resistant enclosure.
- OTPs and logs are in RAM: a reboot/power loss clears them (by design: no unnecessary storage).
- Keep a mechanical key / emergency release independent of this electronics.

## Troubleshooting
| Symptom | Fix |
|---|---|
| LCD blank | Adjust contrast pot on the I2C backpack; check 5 V; address auto-detects 0x27/0x3F only |
| IR shows nothing | Check OUT→D5 and 3.3 V; use Test mode; some remotes use unsupported/odd protocols, try another remote |
| Same button gives different codes | Remote sends toggle/unknown protocol; use a plain NEC remote |
| Servo jitters/resets ESP | Separate 5 V supply, common GND, add bulk capacitor |
| Solenoid doesn't fire | Wrong MOSFET (not logic-level), no common ground, supply too weak |
| Device resets when solenoid fires | Missing flyback diode or shared supply sagging |
| Can't open 192.168.4.1 | Turn off mobile data, forget/re-join the AP, disable "private DNS" |
| Locked out of dashboard | Wait 60 s. Forgot master password: hold FLASH (D3) 8 s while running = factory reset |
| Compile error | Update ESP8266 core to 3.x; confirm *Frank de Brabander* LiquidCrystal_I2C and IRremoteESP8266 are installed |

## Known limitations / what's different from the brief
- No real-time clock, times are uptime-based (dashboard shows phone-local clock times).
- OTP and activity log are RAM-only by design (lost on reboot).
- OTP settings are edited in the OTP tab; the Timing tab holds door/solenoid durations and shows OTP validity as a summary.
- One admin session at a time.
