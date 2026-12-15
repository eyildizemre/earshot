# earshot

A passive acoustic leakage sensor network, built for the CCE-802 IoT course
at SEEU (Fall 2026). Nodes in a dorm room and the kitchen measure sound
levels and per-band spectral signatures on the device; when one node's
signature shows up at the other, the leak is logged and shown on the node's
LED. No raw audio leaves the devices.

Hardware: Seeed XIAO ESP32-S3 boards with INMP441 I2S MEMS microphones.

## Layout

- `firmware/`: the node firmware, one image for all three nodes.
  `provision.py` writes a node's secrets over USB before it goes up;
  `release.sh` publishes an update (`server/README.md`, "Releasing
  firmware").
- `bench/`: one-off bench tests for checking hardware on the breadboard.
  Not part of the node firmware.
  - `mic-test/`: reads an INMP441 over I2S and prints its level.
  - `uplink-test/`: joins Wi-Fi and publishes a heartbeat to the server
    over MQTT.
  - `espnow-test/`: N2 sends counted frames to N1 over ESP-NOW, and N1
    forwards them to the server with its own heartbeat.
  - `io-test/`: lights the RGB LED's pins in turn and reads the battery and
    USB-presence dividers.
- `app/`: the Android self-report app, which asks whether a detected
  sound was the owner's.
- `server/`: the backend on the VPS (Mosquitto, Telegraf, InfluxDB,
  Grafana) and how to set it up.
