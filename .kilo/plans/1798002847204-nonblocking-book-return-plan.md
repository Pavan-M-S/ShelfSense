# Non-Blocking Book Return State Machine Plan

## Problem
The `handleBookScan()` function contains an 18-second blocking `while()` loop (lines 5110-5251) that prevents:
- RFID card detection (`PICC_IsNewCardPresent()` not called)
- Web dashboard responses (`handleDashboardServer()` not called)
- Captive portal processing (`wm.process()` not called)
- Limit switch debouncing (`updateLimitSwitches()` paused)

## Solution: Convert to Non-Blocking State Machine

### Design Approach
Add a sub-state machine within `WAITING_FOR_BOOK` that tracks the book return phase. The main `loop()` drives all phases without blocking.

### New State Enum
```cpp
enum BookReturnPhase {
  BOOK_RETURN_IDLE,              // Not in book return flow
  BOOK_RETURN_GUIDANCE_SCROLL,   // Scrolling book title on LCD
  BOOK_RETURN_WAIT_PLACEMENT,    // Waiting for book on switch (18s timeout)
  BOOK_RETURN_SUCCESS_HOLD,      // Book placed - showing success (2.5s)
  BOOK_RETURN_FAIL_HOLD          // Timeout - showing failure (3s)
};
```

### Global State Variables (add to globals section ~line 340)
```cpp
BookReturnPhase bookReturnPhase = BOOK_RETURN_IDLE;
unsigned long bookReturnPhaseStartMs = 0;
char bookReturnTitle[128] = "";
char bookReturnShelfLine[24] = "";
uint8_t bookReturnTargetZone = 0;
uint8_t bookReturnTargetSlot = 0;
int bookReturnTargetSwIndices[MAX_LIMIT_SWITCHES];
size_t bookReturnTargetSwCount = 0;
bool bookReturnExactMatch = false;
bool bookReturnHasSwitches = false;
bool bookReturnInitialAllPresent[MAX_LIMIT_SWITCHES];
bool bookReturnWrongSwitchWarned[MAX_LIMIT_SWITCHES];
bool bookReturnSawEmptyForTarget[MAX_LIMIT_SWITCHES];
bool bookReturnIsTargetSwitch[MAX_LIMIT_SWITCHES];
int bookReturnScrollStep = 0;
int bookReturnTotalScrollSteps = 0;
int bookReturnScrollSpeedMs = 0;
unsigned long bookReturnTitlePauseEndMs = 0;
bool bookReturnTitleFinalHoldStarted = false;
unsigned long bookReturnLastTitleScrollMs = 0;
unsigned long bookReturnLastStripAnimMs = 0;
unsigned long bookReturnLastCountdownSecShown = 999;
```

### Main Loop Integration (replace blocking while loop)
In `loop()`, after `checkSerialCommands()` and before RFID check:
```cpp
void loop() {
  handleWiFiProvisioning();
  handleDashboardServer();
  checkSerialCommands();
  updateLimitSwitches();

  // Drive book return state machine (non-blocking)
  if (currentState == WAITING_FOR_BOOK) {
    handleBookReturnPhase();
  }

  // 30-second clock broadcast...
  if (!mfrc522.PICC_IsNewCardPresent()) { ... }
  // ... rest of loop
}
```

### New Function: `handleBookReturnPhase()`
```cpp
void handleBookReturnPhase() {
  unsigned long nowMs = millis();
  lastUserActivityTime = nowMs;

  switch (bookReturnPhase) {
    case BOOK_RETURN_IDLE:
      return;  // No active book return

    case BOOK_RETURN_GUIDANCE_SCROLL:
      handleGuidanceScrollPhase(nowMs);
      break;

    case BOOK_RETURN_WAIT_PLACEMENT:
      handleWaitPlacementPhase(nowMs);
      break;

    case BOOK_RETURN_SUCCESS_HOLD:
      if (nowMs - bookReturnPhaseStartMs >= 2500) {
        clearLedStrip();
        digitalWrite(GREEN_LED_PIN, LOW);
        triggerPostRoundSync = true;
        resetSystem(true);
        bookReturnPhase = BOOK_RETURN_IDLE;
      }
      break;

    case BOOK_RETURN_FAIL_HOLD:
      if (nowMs - bookReturnPhaseStartMs >= 3000) {
        clearLedStrip();
        triggerPostRoundSync = true;
        resetSystem(false);
        bookReturnPhase = BOOK_RETURN_IDLE;
      }
      break;
  }

  // Update LED strip animation (runs in all active phases)
  if (bookReturnPhase != BOOK_RETURN_IDLE && bookReturnHasSwitches) {
    if (nowMs - bookReturnLastStripAnimMs >= 45UL) {
      bookReturnLastStripAnimMs = nowMs;
      renderBookSlotWithGradient(bookReturnTargetZone, bookReturnTargetSlot, 
                                 stripColor(0, 255, 0), nowMs - bookReturnPhaseStartMs);
    }
  }
}
```

### Phase Handlers

#### `handleGuidanceScrollPhase(nowMs)`
- Handles title scrolling logic (currently lines 5176-5211)
- Transitions to `WAIT_PLACEMENT` when `titlePhaseDone`
- Sets `bookReturnPhaseStartMs = nowMs` for 18s timeout

#### `handleWaitPlacementPhase(nowMs)`
- Checks switch states (currently lines 5121-5146)
- Checks wrong switch placement (lines 5149-5173)
- Updates LCD countdown (lines 5212-5242)
- On book placed → `SUCCESS_HOLD`, log, show success message
- On timeout (18s) → `FAIL_HOLD`, log, show failure message

### Entry Point: `handleBookScan()` Modification
Remove the blocking while loop entirely. Instead:
```cpp
void handleBookScan(const char* uid) {
  // ... existing auth/success logic (lines 4988-5105) ...
  
  // Initialize book return state
  bookReturnPhase = BOOK_RETURN_GUIDANCE_SCROLL;
  bookReturnPhaseStartMs = millis();
  
  // Copy all local variables to globals
  strncpy(bookReturnTitle, foundBook.title, sizeof(bookReturnTitle));
  strncpy(bookReturnShelfLine, shelfLine, sizeof(bookReturnShelfLine));
  bookReturnTargetZone = targetZoneIndex;
  bookReturnTargetSlot = targetSlot;
  bookReturnTargetSwCount = targetSwCount;
  bookReturnExactMatch = exactBookMatch;
  bookReturnHasSwitches = hasTargetSwitches;
  memcpy(bookReturnTargetSwIndices, targetSwIndices, sizeof(targetSwIndices));
  memcpy(bookReturnInitialAllPresent, initialAllPresent, sizeof(initialAllPresent));
  memset(bookReturnWrongSwitchWarned, 0, sizeof(bookReturnWrongSwitchWarned));
  memset(bookReturnSawEmptyForTarget, 0, sizeof(bookReturnSawEmptyForTarget));
  memcpy(bookReturnIsTargetSwitch, isTargetSwitch, sizeof(isTargetSwitch));
  
  // Calculate scroll params
  bookReturnTotalScrollSteps = (titleLen > 16) ? (titleLen - 16) : 0;
  bookReturnScrollSpeedMs = (titleLen > 45) ? 140 : ((titleLen > 25) ? 170 : 210);
  bookReturnScrollStep = 0;
  bookReturnTitlePauseEndMs = millis() + ((bookReturnTotalScrollSteps > 0) ? 600UL : 1600UL);
  bookReturnTitleFinalHoldStarted = false;
  bookReturnLastTitleScrollMs = millis();
  bookReturnLastStripAnimMs = millis();
  bookReturnLastCountdownSecShown = 999;
  
  // Show initial LCD
  wakeLcdBacklight();
  lcdWriteScreen16x2(foundBook.title, shelfLine);
  
  // Return immediately - loop() will drive the phases
  return;
}
```

## Validation Checklist
- [ ] RFID scan works during book return wait
- [ ] Web dashboard responds during wait
- [ ] Captive portal works if Wi-Fi drops
- [ ] Limit switch debouncing continues
- [ ] LCD title scroll completes correctly
- [ ] 18s timeout triggers correctly
- [ ] Success/failure hold periods work
- [ ] LED strip animation runs throughout
- [ ] Wrong switch detection works
- [ ] System returns to `WAITING_FOR_STUDENT` after completion

## Rollback Strategy
Keep original `handleBookScan()` as `handleBookScan_blocking()` for comparison. Toggle via `#define USE_NONBLOCKING_BOOK_RETURN 1`.