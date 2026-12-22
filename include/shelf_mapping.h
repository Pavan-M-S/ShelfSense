#pragma once

#include <Arduino.h>

// =========================================================================================
// SHELFSENSE - PHYSICAL SHELF, RACK, LED ZONE & LIMIT SWITCH MAPPINGS
// =========================================================================================
// Physical Orientation:
//   - Shelf 1 = Left Side  | Shelf 2 = Right Side
//   - Rack 1  = Bottom     | Rack 2  = Top (above Rack 1)
//
// Cloud-Synced Config Architecture (mirrors 'student_names' & 'book_names'):
//   - Root Firestore collection : 'switches_connection' (Doc IDs: "SW1" .. "SW4")
//   - Local NVS ROM namespace   : "switches" (offline-first cache, protected by nvsMutex)
//   - Boot/Offline fallback     : DEFAULT_LIMIT_SWITCHES[] below is loaded if NVS is empty
//                                 and seeded to Firestore if 'switches_connection' is empty.
//
// Present 4-Slot Test Setup — Series / AND Logic (2 lever switches in series per slot, C+NO only):
//   - Wiring per slot: GND -> SW_A(C) -> SW_A(NO) -> SW_B(C) -> SW_B(NO) -> GPIO (DO NOT use NC!)
//   - Active-LOW AND : BOTH pressed -> LOW (PRESENT); 0 or 1 pressed -> HIGH (EMPTY / OPEN).
//   - Shelf 1 (Left), Rack 1 (Bottom): SW1, SW2, SW3 (3 books, 6 series switches)
//   - Shelf 1 (Left), Rack 2 (Top)   : SW4           (1 book out of 3, 2 series switches)
// =========================================================================================

// -----------------------------------------------------------------------------------------
// 1. LIMIT SWITCH GPIO PINS & ELECTRICAL CONFIG
// -----------------------------------------------------------------------------------------
#define LIMIT_SW_1_PIN        32      // SW1 -> Shelf 1, Rack 1, Slot 1
#define LIMIT_SW_2_PIN        33      // SW2 -> Shelf 1, Rack 1, Slot 2
#define LIMIT_SW_3_PIN        14      // SW3 -> Shelf 1, Rack 1, Slot 3
#define LIMIT_SW_4_PIN        16      // SW4 -> Shelf 1, Rack 2, Slot 1 (1 of 3)
#define LIMIT_SW_ACTIVE_STATE LOW     // Active-LOW (series): LOW = BOTH switches pressed (placed), HIGH = 0 or 1 pressed
#define LIMIT_SW_DEBOUNCE_MS  50      // 50ms mechanical contact debounce window
#define MAX_LIMIT_SWITCHES    16      // Maximum runtime switch slots synced from Firestore 'switches_connection'

// -----------------------------------------------------------------------------------------
// 2. WS2812B 60-LED STRIP ZONE MAPPING (15 LEDs per Shelf/Rack Zone)
// -----------------------------------------------------------------------------------------
struct ShelfZone {
  uint8_t shelf;        // Shelf number (1 = Left, 2 = Right)
  uint8_t rack;         // Rack number  (1 = Bottom, 2 = Top)
  uint16_t startLed;    // Inclusive start LED index (0..59)
  uint16_t endLed;      // Inclusive end LED index (0..59)
};

const ShelfZone shelfZones[] = {
  { 1, 1,  0, 14 }, // Zone 0: Shelf 1 (Left),  Rack 1 (Bottom) (LEDs  0-14)
  { 1, 2, 15, 29 }, // Zone 1: Shelf 1 (Left),  Rack 2 (Top)    (LEDs 15-29)
  { 2, 1, 30, 44 }, // Zone 2: Shelf 2 (Right), Rack 1 (Bottom) (LEDs 30-44)
  { 2, 2, 45, 59 }  // Zone 3: Shelf 2 (Right), Rack 2 (Top)    (LEDs 45-59)
};
const size_t NUM_SHELF_ZONES = sizeof(shelfZones) / sizeof(shelfZones[0]);

// Per-rack 15-LED cut-strip layout (centered: [margin 1] [Slot1: 3] [gap 2] [Slot2: 3] [gap 2] [Slot3: 3] [margin 1])
// Non-target LEDs on the active 15-LED rack display a smooth breathing faint-white distance gradient.
#define BOOK_SLOT_LED_COUNT   3   // 3 dedicated LEDs per book slot
#define BOOK_SLOT_START_1     1   // Slot 1: zoneStart + 1..3
#define BOOK_SLOT_START_2     6   // Slot 2: zoneStart + 6..8
#define BOOK_SLOT_START_3     11  // Slot 3: zoneStart + 11..13
#define GRADIENT_WHITE_MAX    18  // Faint white max raw 8-bit level adjacent to target book (0..255 driver scale)
#define GRADIENT_WHITE_MIN    3   // Faint white min raw 8-bit level at far end of rack
#define GRADIENT_CYCLE_MS     2400UL // Breathing gradient period (ms)

// -----------------------------------------------------------------------------------------
// 3. LIMIT SWITCH SLOT TABLE (Runtime table synced from Firestore 'switches_connection')
// -----------------------------------------------------------------------------------------
struct LimitSwitchSlot {
  char docId[16];               // Firestore Document ID (e.g. "SW1" .. "SW4")
  uint8_t id;                   // Switch number (1..N)
  uint8_t pin;                  // ESP32 GPIO
  bool hasInternalPullup;       // true = INPUT_PULLUP; false = INPUT (ext 10kΩ pull-up to 3.3V for 34/35/36/39)
  uint8_t shelf;                // 1 = Left, 2 = Right
  uint8_t rack;                 // 1 = Bottom, 2 = Top
  uint8_t slot;                 // Slot index within that shelf+rack (1..3)
  char pinnedBookUID[32];       // Optional pinned Book UID from Firestore 'switches_connection'
  bool active;                  // true = enabled, false = disabled in Firestore
  char mappedBookUID[32];       // Runtime bound Book UID (empty if unassigned)
  char mappedBookTitle[128];    // Runtime bound Book title
  bool hasMappedBook;           // True when pointed to a book
  bool rawState;                // Last raw active reading
  bool present;                 // Debounced book presence (true = pressed/LOW, false = open/HIGH)
  unsigned long lastChangeMs;   // Last raw state transition timestamp
};

// Default seed configuration used when NVS "switches" or Firestore 'switches_connection' is empty
const LimitSwitchSlot DEFAULT_LIMIT_SWITCHES[] = {
  { "SW1", 1, LIMIT_SW_1_PIN, true, 1, 1, 1, "", true, "", "", false, false, false, 0 }, // S1 (Left)  R1 (Bottom) Slot 1
  { "SW2", 2, LIMIT_SW_2_PIN, true, 1, 1, 2, "", true, "", "", false, false, false, 0 }, // S1 (Left)  R1 (Bottom) Slot 2
  { "SW3", 3, LIMIT_SW_3_PIN, true, 1, 1, 3, "", true, "", "", false, false, false, 0 }, // S1 (Left)  R1 (Bottom) Slot 3
  { "SW4", 4, LIMIT_SW_4_PIN, true, 1, 2, 1, "", true, "", "", false, false, false, 0 }  // S1 (Left)  R2 (Top)    Slot 1
};
const size_t NUM_DEFAULT_LIMIT_SWITCHES = sizeof(DEFAULT_LIMIT_SWITCHES) / sizeof(DEFAULT_LIMIT_SWITCHES[0]);

// Live runtime switch table (populated from NVS "switches" / Firestore 'switches_connection')
LimitSwitchSlot limitSwitches[MAX_LIMIT_SWITCHES];
volatile size_t activeLimitSwitchCount = 0;

// -----------------------------------------------------------------------------------------
// 4. EXPLICIT BOOK UID <-> LIMIT SWITCH PINNING (Optional Static Fallback Table)
// -----------------------------------------------------------------------------------------
// Firestore 'switches_connection' field 'bookUID' takes priority over this static table.
// Enter uppercase RFID Book UIDs here (e.g. "53EE90CD530001") as fallback static pinning,
// or leave "" to auto-map books from Firestore 'book_names' by 'slot'/'switch' or (shelf, rack).
struct BookSwitchPin {
  uint8_t switchId;     // Target Switch ID (1..4)
  const char* bookUID;  // Uppercase RFID UID without spaces, or "" for auto-assign
};

const BookSwitchPin BOOK_SWITCH_MAP[] = {
  { 1, "" }, // SW1 (GPIO 32 -> Shelf 1, Rack 1, Slot 1)
  { 2, "" }, // SW2 (GPIO 33 -> Shelf 1, Rack 1, Slot 2)
  { 3, "" }, // SW3 (GPIO 14 -> Shelf 1, Rack 1, Slot 3)
  { 4, "" }  // SW4 (GPIO 16 -> Shelf 1, Rack 2, Slot 1)
};
const size_t NUM_BOOK_SWITCH_PINS = sizeof(BOOK_SWITCH_MAP) / sizeof(BOOK_SWITCH_MAP[0]);
