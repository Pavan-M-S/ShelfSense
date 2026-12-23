#pragma once

// Copy this file to include/secrets.h and fill in your actual credentials.
// Do NOT commit include/secrets.h to version control.

// Wi-Fi Network List (tried automatically in order; empty/placeholder SSIDs are skipped)
// Add as many rows as you want — replace "" with your SSID and password (use "" password for open Wi-Fi).
struct WiFiCredential {
  const char* ssid;
  const char* password;
};

static const WiFiCredential WIFI_NETWORKS[] = {
  { "YOUR_WIFI_SSID_1", "YOUR_WIFI_PASSWORD_1" }, // 1. Primary default Wi-Fi
  { "",                 "" },                     // 2. Placeholder — add SSID & password
  { "",                 "" },                     // 3. Placeholder — add SSID & password
  { "",                 "" },                     // 4. Placeholder — add SSID & password
  { "",                 "" },                     // 5. Placeholder — add SSID & password
  { "",                 "" },                     // 6. Placeholder — add SSID & password
};
static const size_t NUM_WIFI_NETWORKS = sizeof(WIFI_NETWORKS) / sizeof(WIFI_NETWORKS[0]);

// Backwards-compatible aliases pointing to the first entry
#define WIFI_SSID               (WIFI_NETWORKS[0].ssid)
#define WIFI_PASSWORD           (WIFI_NETWORKS[0].password)
#define PORTAL_AP_NAME          "ShelfSense-Setup"
#define PORTAL_AP_PASSWORD      "YOUR_PORTAL_AP_PASSWORD"

// Firebase & Google Cloud Firestore Credentials
#define FIREBASE_PROJECT_ID     "YOUR_FIREBASE_PROJECT_ID"
#define FIREBASE_API_KEY        "YOUR_FIREBASE_API_KEY"
#define FIREBASE_USER_EMAIL     "YOUR_FIREBASE_USER_EMAIL"
#define FIREBASE_USER_PASSWORD  "YOUR_FIREBASE_USER_PASSWORD"
