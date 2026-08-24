/*
  WireGuard OTA

  Connects to WiFi, establishes a WireGuard VPN tunnel,
  then keeps the connection alive so the board can receive
  OTA updates via SMP/UDP through the VPN.

  The loader already runs SMP/UDP on port 1337 (all interfaces).
  Once this sketch brings up WireGuard, the board is reachable at
  its VPN IP for firmware uploads, shell access, and file transfer:

    smpmgr --connstring udp://10.0.0.2:1337 image upload firmware.bin --slot 1
    smpmgr --connstring udp://10.0.0.2:1337 shell "kernel threads"
    smpmgr --connstring udp://10.0.0.2:1337 file download /lfs/log.csv ./log.csv

  Fill in your credentials in arduino_secrets.h
*/

#include <WiFi.h>
#include <WireGuard.h>

#include "arduino_secrets.h"

char ssid[] = SECRET_SSID;
char pass[] = SECRET_PASS;

void setup() {
  Serial.begin(115200);
  while (!Serial) {
    delay(10);
  }

  // Connect to WiFi
  int status = WL_IDLE_STATUS;
  while (status != WL_CONNECTED) {
    Serial.print("Connecting to WiFi: ");
    Serial.println(ssid);
    status = WiFi.begin(ssid, pass);
    delay(3000);
  }

  Serial.print("WiFi connected, IP: ");
  Serial.println(WiFi.localIP());

  // Start WireGuard VPN
  Serial.println("Starting WireGuard tunnel...");
  int ret = WireGuard.begin(WG_LOCAL_IP, WG_PRIVATE_KEY,
                            WG_PEER_PUB_KEY, WG_ENDPOINT);
  if (ret < 0) {
    Serial.print("WireGuard failed: ");
    Serial.println(ret);
    while (true) { delay(1000); }
  }

  Serial.print("WireGuard tunnel up — VPN IP: ");
  Serial.println(WG_LOCAL_IP);
  Serial.println("SMP/UDP reachable at port 1337 through VPN.");
  Serial.println("Ready for OTA updates.");
}

void loop() {
  // Keep alive — WireGuard keepalive handles tunnel maintenance.
  // The sketch can do its normal work here.
  delay(10000);
  Serial.print("Uptime: ");
  Serial.print(millis() / 1000);
  Serial.println("s");
}
