# ShelfSense - RFID-Powered Smart Library Guidance System

[![Platform](https://img.shields.io/badge/Platform-PlatformIO-orange.svg)](https://platformio.org/)
[![Hardware](https://img.shields.io/badge/Hardware-ESP32--DevKit-blue.svg)](https://www.espressif.com/)
[![Framework](https://img.shields.io/badge/Framework-Arduino-00979D.svg)](https://www.arduino.cc/)
[![Cloud](https://img.shields.io/badge/Cloud-Google%20Cloud%20Firestore-yellow.svg)](https://firebase.google.com/)
[![RTOS](https://img.shields.io/badge/RTOS-FreeRTOS%20Dual--Core-blue.svg)](https://www.freertos.org/)
[![Sensor](https://img.shields.io/badge/Sensor-MFRC522%20RFID-lightblue.svg)](https://www.nxp.com/)
[![Display](https://img.shields.io/badge/Display-16x2%20I2C%20LCD-yellow.svg)](https://en.wikipedia.org/wiki/Liquid-crystal_display)
[![License](https://img.shields.io/badge/License-MIT-green.svg)](LICENSE)

**ShelfSense** is an enterprise-grade, physical library navigation and patron guidance kiosk built on the ESP32. Featuring welcome branding for **ABPS Nandyal**, it pairs dual-state RFID verification with an **offline-first local cache** and **silent background Google Cloud Firestore synchronization**. Patrons authenticate with their student ID card and scan cataloged books to receive immediate visual, acoustic, and animated shelf/rack guidance without encountering network latency.

---

## Table of Contents

- [Architectural Highlights](#architectural-highlights)
- [System Architecture & Workflow](#system-architecture--workflow)
- [Core Features](#core-features)
- [Interactive Serial Commands](#interactive-serial-commands-115200-baud)
- [ESP32 Task Manager (`all` command)](#esp32-task-manager-all-command)
- [On-Demand Time & Calendar (`time now` command)](#on-demand-time--calendar-time-now-command)
- [Commands Audit Trail (`commands-log` collection)](#commands-audit-trail-commands-log-collection)
- [Hardware & Pinout Reference](#hardware--pinout-reference)
  - [1. RC522 RFID Reader (SPI / VSPI)](#1-rc522-rfid-reader-spi--vspi)
  - [2. 16x2 Character LCD (I2C Backpack)](#2-16x2-character-lcd-i2c-backpack)
  - [3. Status Indicators (Buzzer & Dual LEDs)](#3-status-indicators-buzzer--dual-leds)
  - [4. WS2812B Addressable LED Strip (60 LEDs)](#4-ws2812b-addressable-led-strip-60-leds)
  - [4b. Book Presence Limit Switches (`INPUT_PULLUP`)](#4b-book-presence-limit-switches-input_pullup)
  - [ESP32 Hardware Safety Guidelines](#esp32-hardware-safety-guidelines)
- [Operational Behavior & Guidance Choreography](#operational-behavior--guidance-choreography)
- [Cloud & Database Configuration](#cloud--database-configuration)
  - [Firestore Collections](#firestore-collections)
  - [Commands Audit Collection (`commands-log`)](#commands-audit-collection-commands-log)
  - [Offline-First NVS Flash Caching](#offline-first-nvs-flash-caching)
  - [Shelf, Rack & Limit Switch Mapping (`include/shelf_mapping.h`)](#shelf-rack--limit-switch-mapping-includeshelf_mappingh)
- [Local LAN Web Dashboard (`DASHBOARD_PORT = 8080`)](#local-lan-web-dashboard-dashboard_port--8080)
- [Wi-Fi Provisioning & Captive Portal (`ShelfSense-Setup`)](#wi-fi-provisioning--captive-portal-shelfsense-setup)
- [Build, Flash & Memory Configuration](#build-flash--memory-configuration)
- [Serial Monitor Diagnostic Reference](#serial-monitor-diagnostic-reference)
- [Troubleshooting](#troubleshooting)
- [Project Structure](#project-structure)
- [License](#license)

---

## Architectural Highlights

- **Embedded ESP32 Task Manager (`all`)**:
  - Live inspection utility functioning like a professional operating system task manager. Displays dual-core task assignments (Core 0 cloud/storage engine & Core 1 real-time UI engine), live FreeRTOS task status table (`uxTaskGetSystemState`), memory utilization (heap, watermark, max alloc block), and persistent ROM data.
- **Commands Audit Trail to Firestore (`commands-log`)**:
  - Every Serial CLI command execution is automatically synchronized to a dedicated Firestore collection `commands-log`. Each document uses a timestamp ID (`YYYY-MM-DD_HHMMSS`) and records complete pre-execution state (`stateBefore`), Serial Monitor output (`serialOutput`), action summary, and post-execution state (`stateAfter` - e.g. what was done or left after `clr`).
- **On-Demand Time & Calendar (`time now` command)**:
  - Prints full calendar and clock metrics (Day of Week, Date, 24h/12h IST time, UTC+5:30 offset, ISO-8601, Day of Year, and System Uptime) to the Serial Monitor **only when requested** via `time now` (or `time`; the old 30-second automatic broadcast has been removed).
- **Dual-Core FreeRTOS Partitioning & Priority Scheduling**:
  - **Core 1 (Real-Time Hardware Engine - Priority 3 TOP PRIORITY, default 8 KB stack)**: Dedicated to high-frequency SPI RFID polling, 16x2 I2C LCD animations, buzzer tones, dual-LED feedback, debounced book-presence limit switches, the local LAN Web Dashboard server, and serial CLI commands. Scanning evaluates with **instant 0ms zero network latency**. Elevated to **Priority 3** so hardware feedback is never interrupted or delayed by background networking.
  - **Core 0 (Background Cloud Worker - Priority 1 LOW PRIORITY, `12288`-byte stack)**: Runs `FirestoreSyncTask` managing Wi-Fi connectivity, NTP time synchronization, Firebase email/password authentication, periodic 15-second auto-sync diff checks (odd cycles: all 3 collections; even cycles: `student_names` only), and non-blocking transaction dispatching. Operates strictly as a **low-priority background worker** with extended 30-second server response timeouts, `12288`-byte HTTP response buffer, and automatic SSL socket clearing (`fbdo.clear()`) to withstand mobile hotspot latency.
- **Strict Separation of Concerns (Zero Cloud Spam on LCD)**:
  - The 16x2 LCD is reserved for physical patron guidance, Wi-Fi captive portal credential handshakes (`Credentials Recd`, `WiFi Connected!`, `WiFi Conn Failed`), and explicit visual/audio CLI hardware tests (`testled`, `testgreen`, `testred`, `teststrip`, `testbuzzer`). Routine Wi-Fi telemetry, NTP handshakes, and cloud sync payloads stay isolated on the USB Serial Monitor (`115200` baud) and LAN dashboard.
- **Offline-First Roster, Book & Switch Caching (Hot NVS Reload + Safe Pin Override)**:
  - The student roster, book catalog, and switch connections are synchronized from Google Cloud Firestore (`student_names`, `book_names`, and `switches_connection`, paginated at 10 docs/page with hardened `bufferOverflow()`, empty-body, JSON-parse, and partial-parse wipe guards) and cached in ESP32 NVS (`"students"`, `"books"`, `"switches"`), protected by `nvsMutex` across Core 0 and Core 1. There is no hardcoded book catalog fallback.
  - Validates card and book active status locally. Suspended cards or unavailable books (`active: false`) are immediately handled on-device.
  - Automatically diffs against Firestore every **15 seconds** when idle (printing `[ROM-SYNC]` countdown marks at `13, 10, 8, 5, 4, 3, 2, 1`s): **odd cycles** (`1st, 3rd, 5th…`, every 30s) sync all 3 (`student_names` + `book_names` + `switches_connection`); **even cycles** (`2nd, 4th, 6th…`) sync `student_names` **only**. Writes to NVS **only when data actually changes** (zero needless flash wear).
  - Switch configs use [`include/shelf_mapping.h`](include/shelf_mapping.h) as baseline: offline boot compares `.h` vs NVS and keeps NVS if different; online sync accepts valid, safe, unique Firestore pin overrides (releasing moved old GPIOs with `pinMode(oldPin, INPUT)`) and falls back to `.h` pins on missing, unsafe (e.g. `31`), or duplicate pins.
- **WS2812B 3-LED Slot Gradient, Wrong-Shelf Full Alert & Physical Limit Switches**:
  - Drives a 60-LED WS2812B strip on `GPIO 13` divided into four 15-LED rack zones configured in [`include/shelf_mapping.h`](include/shelf_mapping.h): **Shelf 1 (Left)** Rack 1 (`0–14`), Shelf 1 Rack 2 (`15–29`), **Shelf 2 (Right)** Rack 1 (`30–44`), and Shelf 2 Rack 2 (`45–59`). `renderBookSlotWithGradient()` lights the target book's 3 LEDs solid green with a breathing faint-white distance gradient across the active rack (brightness capped at `60/255`).
  - Pressing a **wrong** switch during book return immediately queues `BOOK_WRONG_SHELF` to `library_logs/records/unsuccessful` and triggers a full alert (`BUZZER_PIN` + `RED_LED_PIN` + all 60 LEDs flashing red, alternating with the 3 target green LEDs as a guide, plus `"Book Placed In / Wrong Spot!"` / `"Move To S<S> R<R>#<slot> / SW#<id> Is Wrong!"` on the 16x2 LCD) until the book is placed on the correct target switch (or until the 18s window expires on unwired target racks).
  - Reads 4 `INPUT_PULLUP` limit switch slots (`GPIO 32`, `33`, `14`, `16` — 8 lever switches wired **2-in-series / AND** per slot) with `50 ms` debouncing (`LIMIT_SW_DEBOUNCE_MS`) to track real-time physical book slot occupancy (`LOW` = **both** switches pressed / `PRESENT`, `HIGH` = 0 or 1 pressed / `EMPTY`), mapped via `switches_connection` and [`include/shelf_mapping.h`](include/shelf_mapping.h).
- **Multi-SSID Wi-Fi List & WPA2-Protected Captive Portal (`ShelfSense-Setup`)**:
  - Supports an expandable `WIFI_NETWORKS[]` array in [`include/secrets.h`](include/secrets.h) (6 placeholder slots by default, skipping empty/`YOUR_WIFI_SSID*` entries). On boot, tries distinct NVS `"wifi_cred"` first (clearing stale NVS passwords if `secrets.h` changed for that SSID), scans nearby Wi-Fi networks once so out-of-range SSIDs are skipped fast, connects to in-range entries in list order, and round-robins across all known networks during disconnects and idle portal retries. Applies a 30-second disconnect grace period before launching `ShelfSense-Setup` (`http://192.168.4.1`) with RFC 8910 Option 114 and OS captive-portal probes.
- **Local LAN Web Dashboard (`DASHBOARD_PORT = 8080`)**:
  - Serves an embedded live status dashboard on `http://<ESP32-IP>:8080` and `http://shelfsense.local:8080` (mDNS) whenever connected to Wi-Fi—even without internet access—displaying the mirrored 16x2 LCD, FSM state, RFID reader status, LED/buzzer indicators, all 4 LED strip zones, all 4 limit switch states, memory/NVS queues, and filterable live logs.
- **LCD Backlight Auto-Dim (5-Minute Inactivity)**:
  - Automatically turns off the 16x2 LCD backlight after 5 minutes (`300000 ms`) of inactivity in `WAITING_FOR_STUDENT` and wakes it immediately on card tap without dropping the read.
- **Persistent Offline Log Buffering**:
  - Transactions are dispatched to a FreeRTOS background queue. If Wi-Fi is lost or Firestore is temporarily unreachable, up to 20 transaction events are buffered in persistent ROM (`"off_logs"` namespace) and automatically flushed every 15 seconds upon reconnection.
- **Accurate NTP Timestamping**:
  - System time synchronized with Indian Standard Time (IST: UTC+5:30 / 19800 seconds). Documents in Firestore use clean formatted IDs (`YYYY-MM-DD_HHMMSS`) with automatic same-second suffix deduplication (`_1`, `_2`) combining patron login and book processing into a unified audit trail.
- **Bounded Static Memory Buffers (24/7 Production Stability)**:
  - Fixed `char[]` buffers (`FirestoreLogEvent`, LCD mirror state, `MAX_DASHBOARD_LOGS = 20` circular log buffer copied safely inside `handleDashboardStatus()` under `portENTER_CRITICAL(&dashLogMux)`) and `F(...)` flash strings minimize heap fragmentation during continuous 24/7 kiosk operation.

---

## System Architecture & Workflow

```mermaid
stateDiagram-v2
    [*] --> BootDiagnostics: Power ON / Reset
    BootDiagnostics --> WaitingForStudent: Splash (1.8s) -> Steady LCD: "Please Tap Your Student ID Card"

    state "Core 0 (Background)" as Core0 {
        [*] --> WiFiConnect: Wi-Fi STA
        WiFiConnect --> NTPSync: Sync Clock (IST GMT+5:30)
        NTPSync --> FirebaseAuth: Email/Password Token
        FirebaseAuth --> InitialRosterSync: Fetch Firestore 'student_names' -> Cache to ROM
        InitialRosterSync --> BackgroundLoop: 15s Diff Check (Odd S+B+SW / Even S) & Offline Log Flush
    }

    state "State 0: WAITING_FOR_STUDENT (Core 1)" as WaitingForStudent {
        [*] --> DetectTag0: Card Presented
        DetectTag0 --> CheckRestMode: Check if System in REST Mode
        CheckRestMode --> RestModeAlert: ROM Empty / REST Mode -> Alert LCD
        CheckRestMode --> VerifyROM: Verify against Local ROM Cache
        VerifyROM --> ActiveStudent: Active Student (active=true)
        VerifyROM --> SuspendedStudent: Suspended Student (active=false)
        VerifyROM --> BookEarlyWarn: Scanned Book Tag Early
        VerifyROM --> UnrecognizedAlarm0: Unregistered Tag
    }

    RestModeAlert --> WaitingForStudent: LCD: "ROM Empty / System Rest Mode" (2 Beeps + Red LED)
    SuspendedStudent --> WaitingForStudent: LCD: "Card Suspended / Contact Admin" (2 Beeps + Red LED)
    BookEarlyWarn --> WaitingForStudent: LCD: "Tap Student Tag / First! (NotBook)" -> Log anonymous
    UnrecognizedAlarm0 --> WaitingForStudent: LCD: "Unrecognized ID / Access Denied!" -> Log anonymous

    ActiveStudent --> WaitingForBook: Beep + Green Pulse | LCD: "Hi <Name>" (Scroll) / "Tap Book Tag..." (18s Timer Started)

    state "State 1: WAITING_FOR_BOOK (Core 1)" as WaitingForBook {
        [*] --> DetectTag1: Card Presented or Inactivity
        DetectTag1 --> BookFound: Valid Book Tag
        DetectTag1 --> StudentAgainWarn: Scanned Student Card Again (Timer Renewed +18s)
        DetectTag1 --> UnrecognizedAlarm1: Unregistered Tag (Timer Renewed +18s)
        DetectTag1 --> SessionTimeout: Inactivity >= 18s
    }

    StudentAgainWarn --> WaitingForBook: LCD: "Please Tap Book / Tag (Not Stu ID)" -> Log anonymous
    UnrecognizedAlarm1 --> WaitingForBook: LCD: "Unrecognized ID / Unknown Book Tag" -> Log anonymous
    SessionTimeout --> WaitingForStudent: LCD: "Session Expired / Please Try Again" -> Log anonymous

    BookFound --> ReturnVerify: Beep + Green LED | Resolve Switch(es) from NVS + shelf_mapping.h

    state "Return Placement Verification (18s Window)" as ReturnVerify {
        [*] --> HighlightZone: 3-LED Target Green + Faint-White Breathing Gradient
        HighlightZone --> WaitSwitch: Show "Plz Put Book In / Given Place XXs" & "Shelf:X Rack:Y"
        WaitSwitch --> WrongShelfAlert: Wrong Switch Pressed (LOW)
        WrongShelfAlert --> WrongShelfAlert: Buzzer + Red LED + All-Strip Red Blink + LCD "Wrong Spot!" (Log unsuccessful)
        WrongShelfAlert --> ReturnSuccess: Moved to Target Switch (LOW)
        WaitSwitch --> ReturnSuccess: Target Switch goes ACTIVE (LOW)
        WaitSwitch --> ReturnFailed: 18s Timeout (Switch still EMPTY)
    }

    ReturnSuccess --> PostRoundTrigger: LCD "Book Returned! / Successful!" + Green Buzz -> Log successful
    ReturnFailed --> PostRoundTrigger: Red Slot + LCD "Warning: Book / Not Returned!" -> Log unsuccessful

    PostRoundTrigger --> WaitingForStudent: Auto-Reset & Trigger Immediate Background Cloud Sync
```

---

## Core Features

- **Instant Local Authentication with Cloud Synchronization**:
  - Evaluates RFID cards directly against local NVS flash with **0ms latency**.
  - Background task monitors Firestore for patron modifications, additions, or suspensions.
- **Suspended Student Enforcement**:
  - Automatically identifies cards marked `active: false` in Firestore.
  - Triggers an instant on-device denial sequence (`"Card Suspended / Contact Admin"`, 2 warning beeps + Red LED) without issuing book access.
- **Categorized Cloud Audit Logging (`library_logs/records/{anonymous,successful,unsuccessful}`)**:
  - Verified physical book returns (`BOOK_RETURNED`, noting `"Corrected from wrong SW#<id>..."` if corrected after a wrong-shelf alert, or `BOOK_PROCESSED` on racks without wired switches) write to `library_logs/records/successful`.
  - Wrong-shelf placements (`BOOK_WRONG_SHELF`, dispatched immediately while the alarm stays active until corrected) and 18s placement timeouts (`BOOK_NOT_RETURNED`) write to `library_logs/records/unsuccessful`.
  - Wrong-order scans (`WRONG_TAG_ORDER`), unrecognized tags (`SECURITY_ALERT`), suspended credentials (`CARD_SUSPENDED`/`BOOK_SUSPENDED`), and inactivity timeouts (`SESSION_TIMEOUT`) write to `library_logs/records/anonymous`.
- **Non-Blocking Return & Session Timers (`18s` Scan / `18s` Placement) + Wrong-Shelf Full Alert**:
  - Inactivity during book scanning (`SESSION_TIMEOUT_MS = 18000`) triggers an alert, logs to `anonymous`, and resets to standby; wrong-card retries renew `+18s`.
  - After scanning a valid book (`BOOK_PLACEMENT_TIMEOUT_MS = 18000`), ShelfSense highlights the target book's 3 LEDs solid green with a breathing faint-white distance gradient (`renderBookSlotWithGradient()`), scrolls the title non-blockingly on the 16x2 LCD while cycling `"Plz Put Book In / Given Place XXs"` and `"Shelf:X  Rack:Y / Put Book (XXs)"`, confirms `"Book Returned! / Successful!"` the instant the target switch goes `LOW`, or triggers a Red warning `"Warning: Book / Not Returned!"` if `18s` elapse without placement.
  - If a student presses a **wrong** switch (`EMPTY -> PRESENT`, 50ms debounced), ShelfSense immediately logs `BOOK_WRONG_SHELF` to `library_logs/records/unsuccessful`, alternates the 16x2 LCD between `"Book Placed In / Wrong Spot!"` and `"Move To S<S> R<R>#<slot> / SW#<id> Is Wrong!"`, and pulses `BUZZER_PIN` + `RED_LED_PIN` + all 60 WS2812B LEDs red (showing the 3 target green LEDs in the off gap) continuously until the book is placed in the correct spot (on wired target racks).

---

## Interactive Serial Commands (115200 Baud)

ShelfSense provides a non-blocking interactive command-line interface directly over the USB Serial link (`115200` baud). Commands are organized into **Help & System Diagnostics**, **Hardware & Connectivity Tests**, **Combined (Global) Cache Operations**, **Student-Specific (`*s`)**, **Book-Specific (`*b`)**, and **Wi-Fi & Captive Portal** operations:

> [!IMPORTANT]
> **Automated Cloud Audit Trail**: Every command executed in the Serial CLI is automatically captured with full pre-execution state (`stateBefore`), Serial Monitor output (`serialOutput`), and post-execution state (`stateAfter` - what was done or left) and synced to the Firestore collection `commands-log` with timestamp document IDs (`YYYY-MM-DD_HHMMSS`).

### 0. Help & System Task Manager Commands
| Command | Action & Behavior |
| :--- | :--- |
| `com` | **Command Reference Help**: Lists all available Serial CLI commands and describes each command's function. Logged to Serial & Firestore (`[NO LCD]`). |
| `all` | **ESP32 Task Manager**: Full diagnostic task manager dump showing hardware & chip architecture, Core 0 and Core 1 dual-core workload assignments, live FreeRTOS task status table (`uxTaskGetSystemState`), RAM internal memory utilization (heap, watermark, max block), and persistent ROM data (`students`, `books`, `switches`, `off_logs`). Logged to Serial & Firestore (`[NO LCD]`). |
| `time now` *(alias: `time`)* | **On-Demand Clock & Calendar**: Prints current ESP32 IST clock, calendar, ISO-8601 timestamp, and system uptime to Serial Monitor (`[TIME-NOW]`, `[NO LCD]`). |
| `pending` *(or `pendingtasks`, `tasks`)* | **Pending Background Tasks & Timers**: Displays active session timers, next `15s` auto-sync countdown (`S+B+SW` on odd cycles, `S only` on even cycles), pending cloud sync flags, RAM queues (`firestoreQueue`, `commandLogQueue`, `pendingCommandLogs`), offline ROM buffer count, portal grace status, and live FreeRTOS OS task states (`[NO LCD]`). |
| `pendinglogs` *(or `offlogs`, `queues`)* | **Inspect Pending Upload Logs**: Itemizes every pending entry waiting in NVS `"off_logs"` (target subcollection, `docId`, `eventType`, student, book, shelf/rack) and buffered command retry logs (`[NO LCD]`). |
| `flushpending` *(or `flush`, `runpending`)* | **Flush Pending Queues Now**: Immediately signals Core 0 to drain offline ROM logs, buffered command logs, and pending student/book cloud syncs (`[NO LCD]`). |
| `logsync` *(or `synclogs`, `uploadlogs`)* | **Manual Firebase Log Sync**: Immediately dispatches Core 0 to upload all pending offline NVS (`"off_logs"`) and RAM queued logs to Firebase (`[NO LCD]`). |

### 0b. Hardware & Connectivity Test Commands
Only LED, strip, and buzzer commands show test status on the 16x2 LCD (`[LCD ON]`); all internal/sensor/network tests stay strictly on Serial + Firestore `commands-log` (`[NO LCD]`):

| Command | LCD | Action & Behavior |
| :--- | :--- | :--- |
| `testall` | `[LCD ON]` | **Full Component Test Sequence**: Tests LEDs, buzzer, LED strip, LCD, Serial, RFID reader, limit switches, and internet/Firebase connectivity sequentially. |
| `testled` | `[LCD ON]` | **Dual Status LEDs Test**: Pulses Green and Red status LEDs sequentially (`GPIO 25` & `GPIO 26`). |
| `testgreen` *(or `testled green`)* | `[LCD ON]` | **Green LED Test**: Tests only the Green status LED (`GPIO 25`). |
| `testred` *(or `testled red`)* | `[LCD ON]` | **Red LED Test**: Tests only the Red status LED (`GPIO 26`). |
| `teststrip` | `[LCD ON]` | **WS2812B LED Strip Test**: Runs a calibrated 60-LED color sweep (Red, Green, Blue, White) across all 4 zones at `LED_STRIP_BRIGHTNESS = 60` (`GPIO 13`). |
| `testbuzzer` | `[LCD ON]` | **Active Buzzer Test**: Emits confirmation and alert test tones on `GPIO 27`. |
| `testlcd` | `[NO LCD]` | **I2C LCD Diagnostic**: Verifies I2C LCD address (`0x27`) and controller status without overwriting patron guidance on screen. |
| `testserial` | `[NO LCD]` | **Serial Port Diagnostic**: Verifies `115200` baud UART telemetry output and logging pipeline. |
| `testrfid` | `[NO LCD]` | **RC522 RFID Diagnostic**: Reads and prints the MFRC522 firmware version register and SPI bus health. |
| `testswitches` *(or `testswitch`, `switches`)* | `[NO LCD]` | **Limit Switches Diagnostic**: Prints live GPIO readings, debounced states (`PRESENT` / `EMPTY`), physical `(Shelf, Rack, Slot)` locations, and mapped book titles for `SW#1`–`SW#4`. |
| `testinternet` *(or `testfirebase`)* | `[NO LCD]` | **Internet & Firebase Test**: Verifies Wi-Fi link, NTP clock sync, Firebase auth readiness, and Firestore connectivity. |

### 1. Combined (Global) Cache Commands (All 3: Students + Books + Switches)
| Command | Action & Behavior |
| :--- | :--- |
| `rom` | **Inspect Full ROM**: Dumps all cached student records, book catalog, switch connections (`"switches"`), buffered offline logs, heap RAM, and Wi-Fi link status. |
| `upt` | **Force Cloud Update (All 3)**: Triggers an immediate, on-demand synchronization of `student_names`, `book_names`, and `switches_connection` to ROM and flushes offline logs. Diffs hot-reload directly into NVS without rebooting (writes only what changed). |
| `nvs update` *(alias: `nvsupdate`)* | **Compare & Diff-Sync All 3**: Same as `upt` — compares `student_names`, `book_names`, and `switches_connection` from Firestore against NVS and writes only changed collections (`[NO LCD]`). |
| `clr` | **Clear All ROM & Enter REST Mode**: Erases all cached students, books, switches, and offline logs from NVS flash and sets the system to REST mode. Runs silently in the background without LCD disruption. If a card or book is scanned while in REST mode, the LCD alerts `"ROM Empty / System Rest Mode"`. Logs before state (all data), command run, serial output, and after state (0 left) to Firestore. |
| `clrupt`| **Clear ROM & Fresh Sync All 3**: Clears local ROM and memory, then immediately downloads and caches fresh `student_names`, `book_names`, and `switches_connection` from Firestore without hardware reboot. |

### 2. Student-Specific Commands (`*s`)
| Command | Action & Behavior |
| :--- | :--- |
| `roms` | **Inspect Student ROM**: Dumps only the cached student roster (`[ROM-STUDENTS]`) with `UID`, `Name`, and active/suspended status. |
| `upts` | **Force Student Sync**: Triggers an immediate on-demand synchronization of the Firestore `student_names` collection to ROM. |
| `clrs` | **Clear Student ROM**: Erases the student roster cache (`"students"` namespace) from persistent ROM. Books, switches, and offline logs remain intact. |
| `clrupts`| **Fresh Sync Students**: Clears the student cache and immediately downloads a fresh roster from `student_names` in Firestore without reboot. |

### 3. Book-Specific Commands (`*b`)
| Command | Action & Behavior |
| :--- | :--- |
| `romb` | **Inspect Book ROM**: Dumps only the cached book catalog (`[ROM-BOOKS]`) with `UID`, `Title`, `Shelf`, `Rack`, and status. |
| `uptb` | **Force Book Sync**: Triggers an immediate on-demand synchronization of the Firestore `book_names` collection to ROM. |
| `clrb` | **Clear Book ROM**: Erases the book catalog cache (`"books"` namespace) from persistent ROM. Students, switches, and offline logs remain intact. |
| `clruptb`| **Fresh Sync Books**: Clears the book cache and immediately downloads a fresh book catalog from `book_names` in Firestore without reboot. |

### 4. Switch-Specific Commands (`*sw`)
| Command | Action & Behavior |
| :--- | :--- |
| `romsw` *(aliases: `romswitch`, `romswitches`)* | **Inspect Switch ROM**: Dumps only the cached switch connections (`[ROM-SWITCHES]`) with Doc ID (`SW1`..`SWN`), `GPIO`, pull-up mode, `(Shelf, Rack, Slot)`, optional pinned `bookUID`, and active/disabled status. |
| `uptsw` *(aliases: `uptswitch`, `uptswitches`)* | **Force Switch Sync**: Triggers an immediate on-demand synchronization of the Firestore `switches_connection` collection to ROM. |
| `clrsw` *(aliases: `clrswitch`, `clrswitches`)* | **Clear Switch ROM**: Erases the switch connections cache (`"switches"` namespace) from persistent ROM. Students, books, and offline logs remain intact. |
| `clruptsw` *(aliases: `clruptswitch`, `clruptswitches`)* | **Fresh Sync Switches**: Clears the switch cache and immediately downloads a fresh `switches_connection` config from Firestore without reboot. |

### 5. Wi-Fi & Captive Portal Commands
| Command | Action & Behavior |
| :--- | :--- |
| `wifi` | **Inspect Wi-Fi Status**: Displays current Wi-Fi mode, SSID, IP address, RSSI, and provisioned credentials status in `"wifi_cred"` NVS. |
| `portal` | **Launch Captive Portal**: Starts the WPA2-protected `ShelfSense-Setup` SoftAP captive portal on `http://192.168.4.1` for Wi-Fi provisioning. |
| `clrwifi` | **Erase Saved Wi-Fi**: Clears provisioned Wi-Fi credentials from `"wifi_cred"` NVS and launches the `ShelfSense-Setup` captive portal. |

---

## ESP32 Task Manager (`all` command)

Typing `all` into the Serial Monitor invokes an operating-system-level Task Manager tailored specifically for the dual-core ESP32 architecture:

1. **Section 1: Hardware & System Architecture**:
   - ESP32 Chip Model, Hardware Revision, Number of CPU Cores (2 cores @ 240 MHz).
   - SDK / ESP-IDF Version and total system uptime (days, hours, minutes, seconds).
   - Real-time Wi-Fi connection status, IP address, and signal strength (RSSI dBm).
2. **Section 2: Dual-Core Task Workload Assignments**:
   - **Core 0 (Cloud, Network & Storage Engine)**:
     - Dedicated FreeRTOS background task: `FirestoreSyncTask` (Priority 1, `12288`-byte stack).
     - Services: 15s diff checks (odd cycles: `student_names` + `book_names` + `switches_connection`; even cycles: `student_names` only) with Serial `[ROM-SYNC]` countdown (`13, 10, 8, 5, 4, 3, 2, 1`s), asynchronous Firestore loggers (`library_logs` and `commands-log`), 15s offline ROM log flusher, Wi-Fi auto-reconnect & captive portal supervisor, NTP system clock synchronizer, TCP/IP stack (`wifi`, `tiT`, `sys_evt`).
   - **Core 1 (Real-Time Sensor, Dashboard & Interactive UI Engine)**:
     - Dedicated Arduino task: `loopTask` (Priority 3, default 8 KB stack).
     - Services: RC522 SPI 0ms RFID card polling loop, debounced 4-switch `INPUT_PULLUP` book presence monitoring, LiquidCrystal I2C 16x2 real-time guidance & wrong-spot alert animations, active buzzer, dual-LED & WS2812B 3-LED breathing gradient / full-strip red alert feedback, LAN Web Dashboard HTTP/mDNS server (`DASHBOARD_PORT = 8080`), 18s inactivity watchdog timer, interactive Serial CLI (`time now`, `nvs update`, etc.).
3. **Section 3: FreeRTOS Task Manager Table (Live Tasks)**:
   - Queries `uxTaskGetSystemState()` to display an itemized table of all active tasks:
     ```text
     Idx | Task Name         | Core Affinity | State     | Priority | Min Stack Free
     ----+-------------------+---------------+-----------+----------+---------------
       1 | FirestoreSyncTask | Core 0        | BLOCKED   |    1/1   |    4620 bytes
       2 | loopTask          | Core 1        | RUNNING   |    3/3   |    3450 bytes
       3 | wifi              | Core 0        | BLOCKED   |   23/23  |    3840 bytes
       4 | IDLE0             | Core 0        | READY     |    0/0   |    1024 bytes
       5 | IDLE1             | Core 1        | READY     |    0/0   |    1024 bytes
     ```
4. **Section 4: RAM (Internal Memory) Utilization**:
   - Total Heap Size, Used Heap RAM, Free Heap RAM, and Heap Usage Percentage.
   - Lowest Free Heap Watermark (lowest memory recorded since boot).
   - Maximum Allocatable Contiguous Block (verifies zero memory fragmentation).
   - FreeRTOS message queues waiting in RAM (`firestoreQueue` and `commandLogQueue`).
   - Active in-memory session variables (patron name, UID, login time, and FSM state).
5. **Section 5: ROM (Flash Storage & Persistent NVS Data)**:
   - Total Flash Size (4MB), Flash Speed (80MHz), Flash Mode (DIO/QIO), App Firmware Size, and Free App Space.
   - Itemized dump of cached student records in `"students"` namespace.
   - Itemized dump of cached book records in `"books"` namespace.
   - Itemized dump of buffered offline logs in `"off_logs"` namespace.

---

## On-Demand Time & Calendar (`time now` command)

The old automatic 30-second clock print has been removed to keep the Serial Monitor clean. Type `time now` (or `time`) whenever you want the current ESP32 IST clock, calendar, ISO-8601 timestamp, and uptime (`[NO LCD]`, logged to `commands-log`):

```text
================================================================================
                  ESP32 SYSTEM CLOCK & CALENDAR (TIME NOW)
================================================================================
[TIME-NOW] Wednesday, 23 December 2026 | 20:15:30 IST (08:15:30 PM)
           • ISO-8601      : 2026-12-23T20:15:30+05:30 | Day 357 of year | TZ: IST (UTC+05:30)
           • System Uptime : 0d 0h 5m 30s (330000 ms)
================================================================================
```

---

## Commands Audit Trail (`commands-log` collection)

Whenever any command (`all`, `rom`, `clr`, `upt`, `clrupt`, etc.) is received in the Serial Monitor, ShelfSense performs a complete state evaluation and sends an audit record to Google Cloud Firestore in the collection `"commands-log"`:

### Document Schema
| Field Name | Type | Description |
| :--- | :--- | :--- |
| `docId` | `string` | Timestamp identifier: `YYYY-MM-DD_HHMMSS` (same format as `library_logs`). |
| `command` | `string` | The command executed (e.g. `"clr"`, `"all"`, `"upt"`, `"clrupt"`). |
| `timestamp` | `string` | Full human-readable timestamp (e.g. `"Monday, 09 November 2026 21:35:00"`). |
| `stateBefore` | `string` | Complete snapshot before execution: cached student count & roster, cached book count & catalog, offline logs count, free heap RAM, and system mode. |
| `actionSummary` | `string` | High-level summary of the action performed. |
| `serialOutput` | `string` | Exact messages and diagnostic logs printed to the Serial Monitor. |
| `stateAfter` | `string` | Complete snapshot after execution: what was done or left remaining in ROM/RAM. |
| `executionStatus` | `string` | `"COMPLETED"`, `"TRIGGERED"`, or `"UNKNOWN_COMMAND"`. |
| `systemMode` | `string` | `"REST_MODE"` or `"NORMAL_STANDBY"`. |
| `freeHeapBefore` | `integer` | Free heap memory in bytes before command execution. |
| `freeHeapAfter` | `integer` | Free heap memory in bytes after command execution. |

### Clear Command (`clr`) Before & After Example:
- **`stateBefore`**: `Students (5): [1] 37E09604 ("Pavan", ACTIVE), [2] ... | Books (8): [1] F10F7E05 ("Geronimo Stilton", S2R1, ACTIVE) ... | Offline Logs: 0 | Free Heap: 182410 B | Mode: NORMAL_STANDBY`
- **`command`**: `"clr"`
- **`serialOutput`**: `[ROM-CLEAR] Full Persistent ROM Completely Cleared (Background)! Student roster cache ('students') erased, Book catalog cache ('books') erased, Offline logs buffer ('off_logs') erased, System entered REST MODE, Session credentials reset.`
- **`stateAfter`**: `Students (0): [None] | Books (0): [None] | Offline Logs: 0 | Free Heap: 184512 B | Mode: REST_MODE`
- **Result in Firestore**: Kiosk administrators can inspect exactly what data existed before a wipe, what command ran, what was displayed to the operator, and what remained afterwards.

---

## Hardware & Pinout Reference

### 1. RC522 RFID Reader (SPI / VSPI)

> [!CAUTION]
> **CRITICAL VOLTAGE REQUIREMENT**: Power the RC522 module with **3.3V ONLY**. Connecting VCC to 5V will permanently burn the RC522 RFID chip.

| RC522 Pin | ESP32 GPIO | Pin Type | Notes |
| :--- | :--- | :--- | :--- |
| **VCC** | `3.3V` | Power (Fixed) | Connect to 3.3V rail ONLY |
| **RST** | `GPIO 4` | Digital Output | RC522 Reset (`RST_PIN`) |
| **GND** | `GND` | Ground (Fixed) | Common system ground |
| **IRQ** | *NC* | Not Connected | Unused |
| **MISO** | `GPIO 19` | Hardware SPI | Default VSPI MISO |
| **MOSI** | `GPIO 23` | Hardware SPI | Default VSPI MOSI |
| **SCK** | `GPIO 18` | Hardware SPI | Default VSPI Clock |
| **SDA (SS)**| `GPIO 5` | Digital Output | Hardware SPI Slave Select (`SS_PIN`) |

### 2. 16x2 Character LCD (I2C Backpack)

| LCD Backpack Pin | ESP32 GPIO | Pin Type | Notes |
| :--- | :--- | :--- | :--- |
| **VCC** | `5V / VIN` | Power (Fixed) | 5V required for backlight brightness and contrast |
| **GND** | `GND` | Ground (Fixed) | Common system ground |
| **SDA** | `GPIO 21` | Hardware I2C | Wire Data line |
| **SCL** | `GPIO 22` | Hardware I2C | Wire Clock line |

> [!TIP]
> The default I2C address is usually `0x27` (or `0x3F`). ShelfSense includes an automatic bus scanner at boot. Adjust the blue potentiometer on the backpack module to calibrate display contrast.

### 3. Status Indicators (Buzzer & Dual LEDs)

| Component | Terminal | ESP32 GPIO | Notes |
| :--- | :--- | :--- | :--- |
| **Active Buzzer** | Anode (+) | `GPIO 27` | Configurable (`BUZZER_PIN`) |
| | Cathode (-) | `GND` | Common ground |
| **Red Status LED** | Anode (+) [Long leg] | `GPIO 26` | Configurable (`RED_LED_PIN`), connect via 220Ω resistor |
| | Cathode (-) [Short leg] | `GND` | Common ground |
| **Green Status LED** | Anode (+) [Long leg] | `GPIO 25` | Configurable (`GREEN_LED_PIN`), connect via 220Ω resistor |
| | Cathode (-) [Short leg] | `GND` | Common ground |

### 4. WS2812B Addressable LED Strip (60 LEDs)

| Strip Pin | Connection | ESP32 / Power | Notes |
| :--- | :--- | :--- | :--- |
| **DIN (Data)** | Data Input | `GPIO 13` | Configurable (`LED_STRIP_PIN`), 4 zones configured in `shelfZones[]`: `0–14` (Shelf 1 Rack 1), `15–29` (Shelf 1 Rack 2), `30–44` (Shelf 2 Rack 1), `45–59` (Shelf 2 Rack 2) |
| **5V (VCC)** | Power Rail | External `5V` / MB102 | Brightness capped at `60/255` (`LED_STRIP_BRIGHTNESS`) |
| **GND** | Ground | `GND` | Must share a common ground with ESP32 |

### 4b. Book Presence Limit Switches (`INPUT_PULLUP`, 2-in-Series / AND Logic)

Each slot uses **2 micro lever limit switches wired in series** (`C` + `NO` only — **do NOT use `NC`**!) with internal `INPUT_PULLUP` and `50 ms` debounce (`LIMIT_SW_DEBOUNCE_MS`):

```text
GND ──[ Switch A: C ]──[ NO ]──[ Switch B: C ]──[ NO ]── ESP32 GPIO
```

| Switches Pressed | GPIO Level | Detected State |
| :--- | :--- | :--- |
| **0 pressed** (book removed) | `HIGH` (`3.3V`) | `EMPTY / OPEN` |
| **1 pressed** (tilted / half-placed) | `HIGH` (`3.3V`) | `EMPTY / OPEN` *(does not falsely trigger present)* |
| **2 pressed** (both seated flat) | **`LOW` (`0V`)** | **`PRESENT`** |

| Switch | Macro / Pin | Physical Location | Notes |
| :--- | :--- | :--- | :--- |
| **SW #1** | `LIMIT_SW_1_PIN` (`GPIO 32`) | Shelf 1, Rack 1, Slot 1 | Left bay, bottom rack — book 1 of 3 (2x series) |
| **SW #2** | `LIMIT_SW_2_PIN` (`GPIO 33`) | Shelf 1, Rack 1, Slot 2 | Left bay, bottom rack — book 2 of 3 (2x series) |
| **SW #3** | `LIMIT_SW_3_PIN` (`GPIO 14`) | Shelf 1, Rack 1, Slot 3 | Left bay, bottom rack — book 3 of 3 (2x series) |
| **SW #4** | `LIMIT_SW_4_PIN` (`GPIO 16`) | Shelf 1, Rack 2, Slot 1 | Left bay, top rack — 1 slot across 3 (2x series) |

> [!NOTE]
> **Series Limitation**: Because `0` and `1` pressed both read `HIGH` on a single digital pin, series wiring prevents false `PRESENT` readings for tilted books, though it cannot separately show a `"Place Book Properly"` warning when only one lever is pressed.

> [!NOTE]
> **Physical Layout Convention**: **Shelf 1** = Left side, **Shelf 2** = Right side; **Rack 1** = Bottom rack, **Rack 2** = Top rack. Pin assignments and custom UID-to-switch mappings live in [`include/shelf_mapping.h`](include/shelf_mapping.h).

### ESP32 Hardware Safety Guidelines

> [!WARNING]
> - **DO NOT USE GPIO 6 through 11**: These pins are connected to the ESP32's internal SPI flash memory.
> - Ensure all modules share a **common ground** (`GND`).

---

## Operational Behavior & Guidance Choreography

| Event / Phase | Visual Display (16x2 LCD) | Audio Feedback (Buzzer) | Visual LED Status | Duration / Timing |
| :--- | :--- | :--- | :--- | :--- |
| **Reset Transition** | `ShelfSense Ready`<br>`Smart Library` | Silent | All LEDs OFF | 1.8 seconds splash |
| **Standby / Ready** | `Please Tap Your`<br>`Student ID Card` | Silent | All LEDs OFF | Continuous steady standby |
| **Student Authenticated** | `Hi <Student Name>` (scrolling)<br>`Tap Book Tag...` | 1 short beep (100ms) | Green LED pulse | Dynamic scroll + 2.5s |
| **Card Suspended** | `Card Suspended`<br>`Contact Admin` | 2 warning beeps (150ms) | Red LED flashes | 2.5s pause before reset |
| **REST Mode / Empty ROM** | `ROM Empty`<br>`System Rest Mode` | 2 warning beeps (150ms) | Red LED flashes | 3.0s pause before reset |
| **Book Tag Identified** | Title (non-blocking scroll), then `"Plz Put Book In / Given Place XXs"` <-> `"Shelf:X  Rack:Y / Put Book (XXs)"` | 1 confirmation beep (150ms) | Green LED ON + 3 target LEDs Green + faint-white breathing gradient | Up to 18s (`BOOK_PLACEMENT_TIMEOUT_MS`) live switch verification |
| **Wrong Switch Pressed** | Alternates every 1.5s: `"Book Placed In / Wrong Spot!"` <-> `"Move To S<S> R<R>#<slot> / SW#<id> Is Wrong!"` | Rapid pulse (220ms ON / 160ms OFF) | Red LED pulsed + All 60 LEDs blink Red (3 target LEDs Green in OFF gap) | Immediate `BOOK_WRONG_SHELF` log to `unsuccessful`; alarm continues until corrected (or 18s if target rack unwired) |
| **Book Kept (Switch Active)** | `Book Returned!`<br>`  Successful!` | 2 confirmation beeps (120ms) | Bright Green Slot + Green LED ON | Immediate detection -> 2.5s hold + Log `successful` (notes if corrected from wrong switch) |
| **Book Not Kept (18s Timeout)** | `Warning: Book`<br>`Not Returned!` | 3 warning beeps (200ms) | Target Slot Red + Red LED | Triggered at 18s -> 3.0s hold + Log `unsuccessful` |
| **Book Scan -> Wrong Student ID** | `Please Tap Book`<br>`Tag (Not Stu ID)` | 2 warning pulses (180ms ON / 120ms OFF) | Red LED flashes synchronously | 2.5s hold + Log `anonymous` (renews `+18s`) |
| **Student Scan -> Wrong Book Tag** | `Tap Student Tag`<br>`First! (NotBook)` | 2 warning pulses (180ms ON / 120ms OFF) | Red LED flashes synchronously | 2.5s hold + Log `anonymous` |
| **Emergency Alarm** | `Unrecognized ID`<br>`Access Denied!` / `Unknown Book Tag` | Rapid 10-pulse siren (100ms ON / 100ms OFF) | Red LED rapid strobe | 2.0s alarm + 1.2s read time + Log `anonymous` |
| **Inactivity Timeout** | `Session Expired`<br>`Please Try Again` | 2 warning pulses (180ms ON / 120ms OFF) | Red LED flashes synchronously | Triggered after 18s inactivity + Log `anonymous` |
| **Step 2 Retry (Renew)** | `Hi <Name>`<br>`Tap Book Tag...` | Feedback matching scan result | Corresponding LED | Renews 18s countdown (`+18s`) |
| **Cloud Diff Sync** | Uninterrupted (Zero LCD disruption) | Silent | Unchanged | Hot-reloaded in NVS every 15s (odd: S+B+SW, even: S only) / post-round; writes NVS only on diff |
| **LCD Idle Sleep** | Backlight OFF | Silent | Unchanged | After 5 min idle in `WAITING_FOR_STUDENT`; wakes on tap |

---

## Cloud & Database Configuration

### Firestore Collections

ShelfSense synchronizes with Google Cloud Firestore (`FIREBASE_PROJECT_ID: "shelf-sense-f86ba"`):

1. **`student_names` Collection (Roster Ingestion)**:
   - **Document ID**: The RFID card UID (e.g. `37E09604`).
   - **Fields**:
     - `name` (string): Student full name (e.g., `"Pavan"`).
     - `active` (boolean / string / integer): Student status (`true` for active, `false` for suspended).
2. **`book_names` Collection (Book Catalog Ingestion)**:
   - **Document ID**: The RFID book tag UID (e.g. `53DF90CD530001`).
   - **Fields**:
     - `name` / `title` (string): Book title (e.g., `"book2"`).
     - `shelf` (integer): Assigned shelf number (`1` = Left, `2` = Right).
     - `rack` (integer): Assigned rack number (`1` = Bottom, `2` = Top).
     - `slot` / `switch` (integer, optional): Explicit limit switch index (`1..N`) overriding positional auto-mapping.
     - `active` (boolean / string / integer): Availability status (`true` for active, `false` for suspended/under repair).
3. **`switches_connection` Collection (Root Limit Switch Configuration)**:
   - **Document ID**: Unique switch slot ID (`SW1`, `SW2`, `SW3`, `SW4` — auto-seeded from `DEFAULT_LIMIT_SWITCHES[]` in [`include/shelf_mapping.h`](include/shelf_mapping.h) if the collection is empty).
   - **Fields**:
     - `id` (integer): Numeric switch slot ID (`1..N`; derived from trailing digits of doc ID if omitted).
     - `pin` (integer): ESP32 GPIO number (validated by `isSafeEsp32SwitchPin()` — blocks `0`, `1`, `3`, `6–11`, SPI/I2C/LED/buzzer/strip pins, and unexposed pads).
     - `pullup` (string): `"INPUT_PULLUP"` or `"INPUT"` (input-only GPIOs `34, 35, 36, 39` always force `"INPUT"`).
     - `shelf` (integer): Assigned shelf (`1` = Left, `2` = Right).
     - `rack` (integer): Assigned rack (`1` = Bottom, `2` = Top).
     - `slot` (integer): Slot index within that shelf+rack (`1..3`).
     - `bookUID` (string, optional): Pinned uppercase Book UID (takes highest priority in mapping).
     - `active` (boolean / string / integer): Enable/disable flag (`true` = active, `false` = disabled).
     - `wiring` (string): `"SERIES_AND_C_NO"`.
   - **Safe `.h` Baseline & Pin Override**:
     - Offline boot compares `DEFAULT_LIMIT_SWITCHES[]` ([`include/shelf_mapping.h`](include/shelf_mapping.h)) vs NVS `"switches"`: if NVS is empty, loads `.h` without writing NVS; if NVS differs, **uses NVS** (keeps last cloud override while offline).
     - Online sync validates every Firestore `pin` in 2 passes (exact `.h` matches reserve first): valid, safe, unique overrides update runtime & NVS (releasing moved old GPIOs with `pinMode(oldPin, INPUT)`); missing, unsafe (e.g. `31`), or duplicate pins fall back to `.h`'s pin so the switch stays alive.
     - Writes to NVS **only when resolved config differs from NVS**.
   - **Auto-Sync Cadence (15s idle interval)**:
     - **Boot sync**: Fetches all 3 (`student_names`, `book_names`, `switches_connection`).
     - **Odd cycles (1st, 3rd, 5th… — every 30s)**: Syncs all 3 (`student_names` + `book_names` + `switches_connection`).
     - **Even cycles (2nd, 4th, 6th… — 15s later)**: Syncs `student_names` **only** (books & switches skipped).
4. **`library_logs` Subcollections (`library_logs/records/{anonymous,successful,unsuccessful}`)**:
   - Parent container document `library_logs/records` is verified automatically on Core 0, hosting 3 subcollections:
     - **`library_logs/records/successful`**: Verified student logins (`STUDENT_SCAN_SUCCESS`), verified physical book returns (`BOOK_RETURNED`), and guidance completions on unwired racks (`BOOK_PROCESSED`).
     - **`library_logs/records/unsuccessful`**: Immediate wrong-shelf placements (`BOOK_WRONG_SHELF`) and 18s placement timeouts (`BOOK_NOT_RETURNED`).
     - **`library_logs/records/anonymous`**: Wrong-order scans (`WRONG_TAG_ORDER`), unrecognized tags (`SECURITY_ALERT`), suspended card/book scans (`CARD_SUSPENDED`, `BOOK_SUSPENDED`), and 18s inactivity timeouts (`SESSION_TIMEOUT`).
   - **Document ID**: Generated timestamp (`YYYY-MM-DD_HHMMSS`), automatically suffixed `_1`, `_2`, ... when multiple events occur within the same second to avoid Firestore HTTP `409` document collisions.
   - **Fields**:
     - `eventType` (string): `STUDENT_SCAN_SUCCESS`, `BOOK_RETURNED`, `BOOK_WRONG_SHELF`, `BOOK_NOT_RETURNED`, `BOOK_PROCESSED`, `WRONG_TAG_ORDER`, `SECURITY_ALERT`, `CARD_SUSPENDED`, `BOOK_SUSPENDED`, `SESSION_TIMEOUT`.
     - `category` (string): `"successful"`, `"unsuccessful"`, or `"anonymous"`.
     - `action` (string): Human-readable event summary (e.g., `"Student Scan Successful"`, `"Book Scan & Return Successful"`, `"Book Scanned But Not Returned"`, `"Book Tag Scanned Before Student ID"`).
     - `studentName` (string): Authenticated patron name.
     - `studentUID` (string): Authenticated student RFID tag.
     - `studentScanStatus` (string): Stage result (`"SUCCESS"`, `"SUSPENDED"`, `"UNRECOGNIZED"`, `"WRONG_ORDER"`, `"N/A"`).
     - `loginTime` (string): Authentication timestamp.
     - `bookTitle` (string): Title of scanned book.
     - `bookUID` (string): RFID UID of scanned book tag.
     - `bookScanStatus` (string): Stage result (`"SUCCESS"`, `"WAITING"`, `"SUSPENDED"`, `"UNRECOGNIZED"`, `"WRONG_ORDER"`, `"TIMEOUT"`, `"N/A"`).
     - `shelf` (integer): Assigned shelf number.
     - `rack` (integer): Assigned rack number.
     - `returnStatus` (string): Return verification outcome (`"RETURNED_SWITCH_ACTIVE"`, `"WRONG_SHELF_PLACED"`, `"NOT_RETURNED_TIMEOUT"`, `"GUIDANCE_ONLY_NO_SWITCH"`, `"WAITING_BOOK_SCAN"`, `"FAILED"`).
     - `switchInfo` (string): Mapped/triggered physical limit switch details (e.g., `"SW#1 (GPIO32 S1R1#1) -> PRESENT"`).
     - `timestamp` (string): Transaction completion timestamp.
     - `statusNote` (string): Full descriptive summary of what succeeded or failed.
5. **`commands-log` Collection (Serial CLI Audit Trail)**:
   - **Document ID**: Timestamp of command execution (`YYYY-MM-DD_HHMMSS`, same convention as `library_logs`).
   - **Fields**:
     - `command` (string): The command string entered by operator (e.g., `"clr"`, `"all"`, `"rom"`, `"upt"`).
     - `timestamp` (string): Human-readable timestamp (e.g., `"Monday, 09 November 2026 21:35:00"`).
     - `docId` (string): Document ID (`YYYY-MM-DD_HHMMSS`).
     - `stateBefore` (string): Snapshot of system state before execution (cached students & roster details, cached books & catalog details, offline logs count, free heap RAM, and active mode).
     - `actionSummary` (string): High-level description of actions performed.
     - `serialOutput` (string): Exact output printed to the Serial Monitor.
     - `stateAfter` (string): Snapshot of system state after execution (what was done or left remaining in ROM/RAM).
     - `executionStatus` (string): `"COMPLETED"`, `"TRIGGERED"`, or `"UNKNOWN_COMMAND"`.
     - `systemMode` (string): `"REST_MODE"` or `"NORMAL_STANDBY"`.
     - `freeHeapBefore` (integer): Free heap RAM in bytes prior to execution.
     - `freeHeapAfter` (integer): Free heap RAM in bytes immediately following execution.

### Offline-First NVS Flash Caching

Student, book, and switch records are stored locally in the `"students"`, `"books"`, and `"switches"` Preferences namespaces using serialized key-value formats:
```text
Namespace "students": Key: <UID>  ->  Value: "<Name>|<1 or 0>"
Namespace "books":    Key: <UID>  ->  Value: "<Title>|<Shelf>|<Rack>|<1 or 0>|<Slot>"
Namespace "switches": Key: <SWID> ->  Value: "<id>|<pin>|<pullup 1/0>|<shelf>|<rack>|<slot>|<active 1/0>|<bookUID>"
```
Index keys `__uids__` in all three namespaces maintain a comma-separated list of cached IDs for rapid traversal (and 4-part `"books"` entries remain backward-compatible). Buffered offline events in `"off_logs"` automatically evict unrecoverable `HTTP 409`/`400` documents after logging.

### Shelf, Rack & Limit Switch Mapping (`include/shelf_mapping.h`)

All cataloged books are loaded strictly from Firestore `book_names` (no hardcoded book fallback remains in `src/main.cpp`). Limit switch connections are loaded from NVS `"switches"` / Firestore `switches_connection` (falling back to and auto-seeding `DEFAULT_LIMIT_SWITCHES[]` in [`include/shelf_mapping.h`](include/shelf_mapping.h)). Book-to-switch bindings resolve in this priority order:

1. **Pass 1a — Firestore `switches_connection.bookUID`**: Highest-priority cloud-synced pinning from `switches_connection`.
2. **Pass 1b — Static Fallback (`BOOK_SWITCH_MAP[]`)**: Optional fallback UID overrides in [`include/shelf_mapping.h`](include/shelf_mapping.h).
3. **Pass 2 — Firestore Field Override (`slot` / `switch`)**: If a `book_names` document includes an integer `slot` or `switch` field (`1..N`), it binds directly to that active switch.
4. **Pass 3 — Sequential `(shelf, rack)` Auto-Mapping**: Remaining unpinned books on a matching `(shelf, rack)` automatically bind in catalog order to any unassigned active limit switches on that same rack (`SW1`–`SW3` on `S1 R1`, `SW4` on `S1 R2`).

---

## Local LAN Web Dashboard (`DASHBOARD_PORT = 8080`)

Whenever the ESP32 is connected to Wi-Fi—even on an offline router or mobile hotspot with no internet—ShelfSense serves a real-time monitoring dashboard on Core 1 (`DASHBOARD_PORT = 8080`):

- **Access URLs**: `http://<ESP32-IP>:8080` or `http://shelfsense.local:8080` (via mDNS `MDNS.begin("shelfsense")`).
- **API Endpoint**: `GET /api/status` returns live JSON state read safely using a single static `DashboardLogEntry` copy per loop iteration under `portENTER_CRITICAL(&dashLogMux)`.
- **Live Panels**: Mirrored 16x2 LCD screen, FSM state (`WAITING_FOR_STUDENT`, `WAITING_FOR_BOOK`), active patron session & timeout countdown, last RFID UID, Red/Green LED & buzzer state, all 4 WS2812B shelf zones (`S1 R1`–`S2 R2`), all 4 limit switches (`PRESENT`/`EMPTY` + mapped book), Wi-Fi RSSI/IP/mDNS/NVS/queue telemetry, and a filterable live log viewer (`ALL`, `RFID`, `SWITCHES` [`SENSOR`], `SYSTEM`, `CLOUD`, `COMMAND`, `ERROR`).

---

## Wi-Fi Provisioning & Captive Portal (`ShelfSense-Setup`)

ShelfSense connects in `WIFI_STA` mode first before ever enabling a SoftAP:

- **Credential Precedence**: Loads `"wifi_cred"` from NVS first (unless that SSID appears in `WIFI_NETWORKS[]` with an updated password in [`include/secrets.h`](include/secrets.h), in which case the stale NVS entry is cleared so `secrets.h` wins). Then scans visible Wi-Fi networks once and tries in-range entries from `WIFI_NETWORKS[]` in list order (empty/`YOUR_WIFI_SSID*` placeholders are automatically skipped; legacy `WIFI_SSID` / `WIFI_PASSWORD` macros alias entry `0`). `WiFi.persistent(false)` keeps ESP32 PHY flash untouched.
- **Disconnect Grace & Recovery**: Brief Wi-Fi drops enter a `30000 ms` grace period (`WIFI_DISCONNECT_GRACE_PERIOD_MS`), rotating through usable `WIFI_NETWORKS[]` entries at `15000 ms` before launching the portal. While the portal is open, Core 0 round-robins across NVS + `WIFI_NETWORKS[]` every `25000 ms`—only when `WiFi.softAPgetStationNum() == 0` so active phones/PCs are never disconnected.
- **Cross-Platform Captive Portal**: Serves `ShelfSense-Setup` on `192.168.4.1` with RFC 8910 DHCP Option 114 (`captiveApi`) and OS probe endpoints for Android, iOS/macOS, Windows, and Ubuntu/Linux (`generate_204`, `hotspot-detect.html`, `connecttest.txt`, `ncsi.txt`, `canonical.html`).
- **LCD Provisioning Feedback**: Submitting Wi-Fi credentials displays `Credentials Recd` on the LCD, followed by `WiFi Connected! / Portal Closing` on success or `WiFi Conn Failed / Try Again...` on failure.

---

## Build, Flash & Memory Configuration

ShelfSense is built with [PlatformIO](https://platformio.org/). Because the firmware incorporates FreeRTOS, mbedTLS HTTPS/Firebase, LAN WebServer/mDNS, SPI, and I2C, a `huge_app.csv` partition layout and dedicated Core 0 task stack are configured:

### Credentials Setup (`include/secrets.h`)

Before compiling, copy the template header and enter your Wi-Fi and Firebase credentials (`include/secrets.h` is gitignored):

```bash
cp include/secrets.example.h include/secrets.h
```

### PlatformIO Configuration ([`platformio.ini`](platformio.ini))

```ini
[env:esp32dev]
platform = espressif32
board = esp32dev
framework = arduino
monitor_speed = 115200
monitor_filters = esp32_exception_decoder
board_build.partitions = huge_app.csv
lib_deps = 
	marcoschwartz/LiquidCrystal_I2C@^1.1.4
	miguelbalboa/MFRC522@^1.4.12
	mobizt/Firebase Arduino Client Library for ESP8266 and ESP32@^4.4.17
	tzapu/WiFiManager@^2.0.17
	adafruit/Adafruit NeoPixel@^1.15.5
```

### Stack Allocation

In [`src/main.cpp`](src/main.cpp), TLS/Firestore operations are isolated on Core 0 so the default Core 1 loop stack stays lean:
- **Core 1 (`loopTask`, Priority 3)**: Uses the default `8 KB` Arduino loop stack (no `SET_LOOP_TASK_STACK_SIZE` override) for RFID, LCD, LEDs, limit switches, and the LAN dashboard.
- **Core 0 (`FirestoreSyncTask`, Priority 1)**: Allocated **`12288` bytes (`12 KB`)** via `xTaskCreatePinnedToCore(..., 12288, ..., 1, ..., 0)` to handle mbedTLS HTTPS and Firebase Firestore calls cleanly.

### CLI Build & Upload Commands

```bash
# Compile project
pio run

# Upload firmware to ESP32
pio run --target upload

# Open Serial Monitor at 115200 baud
pio device monitor -b 115200
```

---

## Serial Monitor Diagnostic Reference

ShelfSense outputs categorized, human-readable serial logs for complete runtime observability:

| Tag | Meaning | Example Output |
| :--- | :--- | :--- |
| `[BOOT]` | Startup diagnostics, clock frequency, free heap RAM | `[BOOT] CPU Frequency: 240 MHz \| Free Heap RAM: 184512 bytes` |
| `[WIFI]` | Wi-Fi link status, RSSI, and IP allocation | `[WIFI] Connected! IP: 192.168.43.102 \| RSSI: -48 dBm` |
| `[TIME]` | NTP time synchronization status | `[TIME] NTP Clock synchronized successfully: 2026-11-09 20:15:30` |
| `[TIME-NOW]` | On-demand IST system clock & calendar (`time now`) | `[TIME-NOW] Wednesday, 23 December 2026 \| 20:15:30 IST (08:15:30 PM)` |
| `[ALERT]` | Wrong-shelf alarm trigger & 2s reminder | `[ALERT] WRONG SHELF / WRONG SLOT DETECTED!` |
| `[SWITCH-ROM]` | Boot `.h` vs NVS switch comparison | `[SWITCH-ROM] NVS 'switches' differs from shelf_mapping.h — using NVS cache:` |
| `[SWITCH-SYNC]` | Odd-cycle `switches_connection` sync, overrides & fallbacks | `[SWITCH-SYNC] OVERRIDE: SW1 pin 32 (.h) -> 17 (Firestore)` |
| `[TASK-MANAGER]`| ESP32 Task Manager live task, memory & ROM metrics | `[TASK-MANAGER] ESP32 Task Manager report displayed: Core 0 & Core 1` |
| `[COMMANDS-LOG]`| Command audit sync to Firestore `commands-log` | `[COMMANDS-LOG] Document sync SUCCESS! Doc ID: '2026-11-09_213500'` |
| `[FIREBASE]` | Background authentication, token status, queue events | `[FIREBASE] Client library initialized for: esp32@shelfsense.local` |
| `[AUTH-SYNC]` | Every-15s diff checks and student roster synchronization | `[AUTH-SYNC] ROM cache matches Firestore. No changes.` |
| `[ROM-SYNC]` | Serial countdown before the 15s auto-sync cycle | `[ROM-SYNC] Updating Student, Book & Switch ROM in 13s...` (`13,10,8,5,4,3,2,1`) |
| `[BOOK-SYNC]` | Odd-cycle book catalog synchronization & wipe guards | `[BOOK-SYNC] 10 books synced and mapped to physical limit switches.` |
| `[PENDING-TASKS]` | Pending background tasks, timers & queues report (`pending`) | `[PENDING-TASKS] Next student & book check in 14s` |
| `[PENDING-LOGS]` | Pending offline & RAM logs queue breakdown (`pendinglogs`) | `[PENDING-LOGS] Persistent Offline Logs in ROM ('off_logs'): 1` |
| `[FLUSH]` | Immediate pending queues/sync drain (`flushpending`) | `[FLUSH] Immediate pending flush requested!` |
| `[LOG-SYNC]` | Manual Firebase log upload trigger (`logsync`) | `[LOG-SYNC] READY (Uploading all logs to Firebase now)` |
| `[LIMIT-SW]` | Live physical limit switch state changes (`PRESENT`/`EMPTY`) | `[LIMIT-SW] SW#1 (S1 R1 Slot1) -> EMPTY` |
| `[RETURN]` | Verified physical book placement on mapped limit switch | `[RETURN] BOOK RETURNED SUCCESSFULLY! Verified on SW#1` |
| `[TEST-SWITCH]` | Output from `testswitches` / `testswitch` CLI diagnostic | `[TEST-SWITCH] SW#1 GPIO32: PRESENT \| S1 R1 Slot1 -> book1` |
| `[DASHBOARD]` | Local LAN HTTP/mDNS dashboard startup (`:8080`) | `[DASHBOARD] Live LAN Dashboard at http://192.168.1.50:8080` |
| `[PORTAL]` | SoftAP captive portal launch, credentials & STA result | `[PORTAL] SoftAP 'ShelfSense-Setup' active @ 192.168.4.1` |
| `[AUTH-ROM]` | Local zero-delay card evaluation | `[AUTH-ROM] Instant Match: Found active student "Pavan" [UID: 37E09604]` |
| `[OFFLINE-ROM]`| Offline log buffer operations and cloud flushes | `[OFFLINE-ROM] Event cached in ROM (Pending offline logs: 1)` |
| `[ROM-CACHE]` | Summary of student cards stored in NVS flash | `[ROM-CACHE] Registered Student Cards in ROM (Total: 4)` |
| `[RFID]` | Low-level card detection and UID extraction | `[RFID] Card Detected! UID: 37E09604 \| Size: 4 bytes` |
| `[LOOKUP]` | Book catalog searches and physical coordinate retrieval | `[LOOKUP] Match found! Book: "..." -> Shelf 2, Rack 1` |
| `[STATE]` | State machine transitions | `[STATE] Transition: WAITING_FOR_STUDENT -> WAITING_FOR_BOOK` |
| `[FEEDBACK]` | Buzzer, Red LED, and Green LED hardware invocations | `[FEEDBACK] SUCCESS -> Green LED + Buzzer (1 pulse @ 100 ms)` |
| `[LCD]` | Display screen updates and scroll frame activity | `[LCD] Line 2 revealed (4 chars before end): "Shelf:2  Rack:1"` |
| `[TIMER]` | Guidance hold countdowns and inactivity timers | `[TIMER] Waiting for book scan: Second 5 of 18s` |
| `[WARN]` | Warnings (wrong scan order, suspended card, timeout) | `[WARN] Session timed out: No book scan received within 18 seconds.` |
| `[ERROR]` | Critical faults (unrecognized tag emergency, SPI fault) | `[ERROR] EMERGENCY ALARM TRIGGERED: Unrecognized card scanned` |

---

## Troubleshooting

### 1. RC522 Reader Communication Failure (`0x00` or `0xFF`)
- **Symptoms**: Serial outputs `RC522 RFID READER COMMUNICATION FAILED!` and version is `0x00` or `0xFF`.
- **Resolution**:
  - Verify VCC is connected to **3.3V** (never 5V).
  - Inspect SPI connections: `SCK` $\rightarrow$ GPIO 18, `MISO` $\rightarrow$ GPIO 19, `MOSI` $\rightarrow$ GPIO 23, `SS` $\rightarrow$ GPIO 5, `RST` $\rightarrow$ GPIO 4.
  - Verify header soldering for bridges or dry joints.

### 2. LCD Displays Blank Screen or Solid Boxes
- **Symptoms**: Backlight turns on, but no characters appear.
- **Resolution**:
  - Rotate the blue contrast trimmer on the back of the I2C backpack.
  - Check whether the backpack is receiving **5V** (`VIN` when powered via USB).
  - Check Serial Monitor `[BOOT]` output: ShelfSense automatically scans `0x01`–`0x7F` if `0x27` does not respond.

### 3. Firebase Authentication or TLS Fails
- **Symptoms**: `Token error` or `TLS/SSL connection failed`.
- **Resolution**:
  - Check network Wi-Fi and Firebase credentials in [`include/secrets.h`](include/secrets.h) (or re-provision Wi-Fi via the `portal` / `clrwifi` Serial CLI command).
  - ESP32 mbedTLS requires a valid system clock to verify Google certificates; verify NTP status in the serial log (`[TIME] NTP Clock synchronized`).

### 4. Card Scan Reads "Card Suspended Contact Admin"
- **Symptoms**: Card is recognized, but access is denied.
- **Resolution**:
  - The student's document in the Firestore `student_names` collection has `active: false`. Set `active: true` in Firestore; ShelfSense will update within 15 seconds (or immediately on `upts` / `nvs update`).

### 5. Limit Switch Always Reads `EMPTY` or `PRESENT`
- **Symptoms**: `testswitches` or the LAN dashboard does not flip between `PRESENT` and `EMPTY` when pressing a micro switch lever.
- **Resolution**:
  - Verify **series (AND)** wiring using `C` (COM) and `NO` only: `GND -> SW_A(C) -> SW_A(NO) -> SW_B(C) -> SW_B(NO) -> GPIO 32/33/14/16`. Do not wire `NC` or pull the pin to `5V`.
  - Both switches in a slot must be pressed simultaneously to pull the GPIO `LOW` (`PRESENT`); 0 or 1 pressed reads `HIGH` (`EMPTY`).
  - Confirm book UIDs or `(shelf, rack)` values match [`include/shelf_mapping.h`](include/shelf_mapping.h) and check `LIMIT_SW_DEBOUNCE_MS` (`50 ms`).

- **Testing Checklist (Serial Monitor @ 115200)**:
  1. Watch for `[ROM-SYNC]` countdown milestones (`13, 10, 8, 5, 4, 3, 2, 1`s) during idle `15s` cycles (odd cycles sync S+B+SW; even cycles sync S only).
  2. Test `time now` and `nvs update` (`[NO LCD]`, logged to `commands-log`).
  3. Test safe switch pin override: set a valid free pin (e.g. `17`) vs an unsafe/duplicate pin (e.g. `31`) in `switches_connection` and verify `[SWITCH-SYNC] OVERRIDE` vs `.h` fallback.
  4. Test wrong-shelf full alert (press `SW#4` when `SW#3` is targeted) → verify buzzer, red LED, full-strip red blink + 3 target green LEDs, LCD `"Book Placed In / Wrong Spot!"`, immediate `BOOK_WRONG_SHELF` doc in `library_logs/records/unsuccessful`, and clearing to `BOOK_RETURNED` in `successful` once moved to `SW#3`.
  5. Test wrong-tag prompts on the 16x2 I2C LCD (`"Tap Student Tag / First! (NotBook)"` and `"Please Tap Book / Tag (Not Stu ID)"`) and verify `library_logs/records/anonymous`.
  6. Test verified return placement (`"Book Returned! / Successful!"` → `library_logs/records/successful`) vs 18s timeout (`"Warning: Book / Not Returned!"` → `library_logs/records/unsuccessful`).
  7. Exercise `pending`, `pendinglogs`, `flushpending`, and `logsync` (`[NO LCD]`, synced to `commands-log`).

---

## Project Structure

```text
ShelfSense/
├── include/
│   ├── secrets.example.h    # Safe credential template for Wi-Fi & Firebase macros
│   ├── secrets.h            # Local Wi-Fi & Firebase credentials (gitignored)
│   └── shelf_mapping.h      # 4 limit switch slots (8 series switches), 2x2 shelfZones[], and BOOK_SWITCH_MAP[]
├── lib/                     # Custom local libraries
├── src/
│   └── main.cpp             # FreeRTOS dual-core engine, hardened 15s Firestore worker, safe switch override, wrong-shelf alert, multi-SSID Wi-Fi, 16x2 LCD & LAN dashboard (7,041 lines)
├── test/                    # Unit testing suites
├── .gitignore               # Ignores .pio, IDE cache & include/secrets.h
├── platformio.ini           # PlatformIO config (huge_app.csv, esp32_exception_decoder, Firebase, WiFiManager & NeoPixel)
└── README.md                # System documentation
```

---

## License

This project is licensed under the [MIT License](LICENSE). Feel free to adapt and expand it for your smart library deployment.