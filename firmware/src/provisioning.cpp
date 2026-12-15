#include "provisioning.h"

#include <Arduino.h>
#include <Preferences.h>
#include <string.h>

constexpr char NAMESPACE[] = "secrets";

enum class Kind : uint8_t { text, key16 };

struct Field {
  const char *name;
  Kind kind;
  size_t max_len;  // text only
  bool n1_only;
};

static const Field FIELDS[] = {
    {"wifi_ssid", Kind::text, 32, false},
    {"mqtt_password", Kind::text, 64, true},
    {"espnow_pmk", Kind::key16, 0, false},
    {"espnow_lmk", Kind::key16, 0, false},
};

static bool needed(const Node &self, const Field &field) {
  return !field.n1_only || self.role == Role::n1;
}

static const Field *find_field(const char *name) {
  for (const Field &field : FIELDS) {
    if (strcmp(field.name, name) == 0) return &field;
  }
  return nullptr;
}

const char *load_secrets(const Node &self, Secrets &out) {
  out = {};
  Preferences nvs;
  nvs.begin(NAMESPACE, true);  // read-only
  for (const Field &field : FIELDS) {
    if (needed(self, field) && !nvs.isKey(field.name)) {
      nvs.end();
      return field.name;
    }
  }
  nvs.getString("wifi_ssid", out.wifi_ssid, sizeof out.wifi_ssid);
  if (self.role == Role::n1) nvs.getString("mqtt_password", out.mqtt_password, sizeof out.mqtt_password);
  nvs.getBytes("espnow_pmk", out.espnow_pmk, sizeof out.espnow_pmk);
  nvs.getBytes("espnow_lmk", out.espnow_lmk, sizeof out.espnow_lmk);
  nvs.end();
  return nullptr;
}

static int hex_digit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

static bool parse_key16(const char *hex, uint8_t (&out)[16]) {
  if (strlen(hex) != 2 * sizeof out) return false;
  for (size_t i = 0; i < sizeof out; i++) {
    const int high = hex_digit(hex[2 * i]);
    const int low = hex_digit(hex[2 * i + 1]);
    if (high < 0 || low < 0) return false;
    out[i] = static_cast<uint8_t>(high << 4 | low);
  }
  return true;
}

// Returns an error message, or nullptr once the value is stored.
static const char *store(const Node &self, const char *name, const char *value) {
  const Field *field = find_field(name);
  if (field == nullptr) return "unknown key";
  if (!needed(self, *field)) return "not for this node";

  Preferences nvs;
  if (!nvs.begin(NAMESPACE, false)) return "cannot open NVS";
  const char *error = nullptr;
  if (field->kind == Kind::text) {
    const size_t len = strlen(value);
    if (len == 0 || len > field->max_len) {
      error = "wrong length";
    } else if (nvs.putString(name, value) != len) {
      error = "NVS write failed";
    }
  } else {
    uint8_t key[16];
    if (!parse_key16(value, key)) {
      error = "needs 32 hex digits";
    } else if (nvs.putBytes(name, key, sizeof key) != sizeof key) {
      error = "NVS write failed";
    }
  }
  nvs.end();
  return error;
}

static void print_info(const Node &self) {
  const uint8_t *m = self.mac;
  Serial.printf("prov info node=%s area=%s mac=%02x:%02x:%02x:%02x:%02x:%02x have=", self.name, self.area,
                m[0], m[1], m[2], m[3], m[4], m[5]);
  Preferences nvs;
  nvs.begin(NAMESPACE, true);
  const char *separator = "";
  for (const Field &field : FIELDS) {
    if (!nvs.isKey(field.name)) continue;
    Serial.printf("%s%s", separator, field.name);
    separator = ",";
  }
  nvs.end();
  Serial.println();
}

static void run(const Node &self, char *line) {
  if (line[0] == '\0') return;
  if (strcmp(line, "info") == 0) {
    print_info(self);
  } else if (strcmp(line, "restart") == 0) {
    Serial.println("prov ok restart");
    delay(100);  // let the answer leave before the port goes away
    ESP.restart();
  } else if (strncmp(line, "set ", 4) == 0) {
    char *name = line + 4;
    char *value = strchr(name, ' ');
    if (value == nullptr) {
      Serial.println("prov error set needs a key and a value");
      return;
    }
    *value++ = '\0';
    const char *error = store(self, name, value);
    if (error != nullptr) {
      Serial.printf("prov error %s: %s\n", name, error);
    } else {
      Serial.printf("prov ok %s\n", name);
    }
  } else {
    Serial.println("prov error unknown command");
  }
}

void serve_provisioning(const Node &self) {
  static char line[128];
  static size_t len = 0;
  static bool too_long = false;
  while (Serial.available() > 0) {
    const char c = static_cast<char>(Serial.read());
    if (c == '\r') continue;
    if (c != '\n') {
      if (len < sizeof line - 1) {
        line[len++] = c;
      } else {
        too_long = true;
      }
      continue;
    }
    line[len] = '\0';
    if (too_long) {
      Serial.println("prov error line too long");
    } else {
      run(self, line);
    }
    len = 0;
    too_long = false;
  }
}
