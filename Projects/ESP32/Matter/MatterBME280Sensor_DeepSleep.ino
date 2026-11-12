/*
  Rui Santos & Sara Santos - Random Nerd Tutorials
  Complete project details at https://RandomNerdTutorials.com/esp32-matter-temperature-humidity-bme280-arduino/
  Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files.
  The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.
*/
#include <Arduino.h>
#include <Matter.h>
#include <Wire.h>
#include <Adafruit_BME280.h>
#include "esp_sleep.h"

// Matter endpoints
MatterTemperatureSensor TemperatureSensor;
MatterHumiditySensor HumiditySensor;
MatterPressureSensor PressureSensor;

// Wi-Fi credentials for this sketch. Fill these in when the board cannot commission over BLE (Arduino prebuild on ESP32 / ESP32-S2): the sketch
// joins the AP itself. When Matter commissions over BLE (CHIPoBLE), the hub sends SSID and password — leave the placeholders; they are unused.
#define WIFI_SSID     "your-ssid"
#define WIFI_PASSWORD "your-password"

// I2C pins for the BME280
#define I2C_SDA 8
#define I2C_SCL 9

// These 4 strings are used for Matter device identity and commissioning (They have a limit of 32 characters)
const char* MATTER_VENDOR_NAME = "MyESP32";         
const char* MATTER_PRODUCT_NAME = "BME280 Sensor";     
const char* MATTER_DEVICE_NAME = "Living Room BME280";
const char* MATTER_SERIAL_NUMBER = "BME-001";           

// Hardware version
const uint16_t MATTER_HW_VERSION = 1;
// Hardware version string
const char* MATTER_HW_VERSION_STR = "RevA";               

// Commissioning codes: custom manual pairing code / QR code 
const uint32_t MATTER_SETUP_PASSCODE = 20202021;   // 8-digit setup PIN
const uint16_t MATTER_SETUP_DISCRIMINATOR = 0xF00; // 0–4095

const uint32_t FIRST_AWAKE_MS = 5UL * 60UL * 1000UL;  // 5 minutes after first boot or board reset
const uint32_t SENSOR_INTERVAL_MS = 30000;            // 30s while fully awake
const uint32_t SLEEP_TIME_SECONDS = 60;               // Deep sleep interval
const uint32_t ONLINE_TIMEOUT_MS = 20000;             // Wait for CASE on timer wake
const uint32_t POST_UPDATE_AWAKE_MS = 10000;          // Stay awake after publish

// Button pin for decommissioning the Matter accessory
const uint8_t buttonPin = BOOT_PIN;
MatterButton button;

Adafruit_BME280 bme;

bool isTimerWake = false;
uint32_t awakeStartMs = 0;

// Read BME280 sensor values
bool readBME280(float &temperature, float &humidity, float &pressure) {
  if (!bme.takeForcedMeasurement()) {
    return false;
  }
  temperature = bme.readTemperature();
  humidity = bme.readHumidity();
  pressure = bme.readPressure() / 100.0F;
  return !(isnan(temperature) || isnan(humidity) || isnan(pressure));
}

// Go to deep sleep for SLEEP_TIME_SECONDS
void goToDeepSleep() {
  uint64_t sleep_us = (uint64_t)SLEEP_TIME_SECONDS * 1000000ULL;
  esp_sleep_enable_timer_wakeup(sleep_us);

  Serial.printf("Going to deep sleep for %u seconds...\r\n", SLEEP_TIME_SECONDS);
  Serial.flush();
  delay(50);
  esp_deep_sleep_start();
}

// Update sensor readings and publish to Matter endpoints
void updateSensorsAndMatter() {
  float t, h, p;
  if (readBME280(t, h, p)) {
    Serial.printf("Temperature: %.2f C | Humidity: %.2f %% | Pressure: %.2f hPa\r\n", t, h, p);

    TemperatureSensor.setTemperature(t);
    HumiditySensor.setHumidity(h);
    PressureSensor.setPressure(p);
  } else {
    Serial.println("BME280 read failed.");
  }
}

// Handle button events for decommissioning
void handleButton() {
  matterButtonEvent_t ev;
  while ((ev = button.poll()) != MATTER_BUTTON_NONE) {
    if (ev == MATTER_BUTTON_LONG_HOLD) {
      Serial.println("Decommissioning Matter Accessory. It shall be commissioned again.");
      Matter.decommission();
    }
  }
}

// Apply Matter device identity and commissioning codes
void applyMatterIdentity() {
  // These configurations must be called BEFORE Matter.begin()
  Matter.setVendorName(MATTER_VENDOR_NAME);
  Matter.setProductName(MATTER_PRODUCT_NAME);
  Matter.setDeviceName(MATTER_DEVICE_NAME);
  Matter.setSerialNumber(MATTER_SERIAL_NUMBER);
  Matter.setHardwareVersion(MATTER_HW_VERSION);
  Matter.setHardwareVersionString(MATTER_HW_VERSION_STR);

  Matter.setSetupPasscode(MATTER_SETUP_PASSCODE);
  Matter.setSetupDiscriminator(MATTER_SETUP_DISCRIMINATOR);

  Serial.println("Matter identity configured:");
  Serial.printf(" Vendor: %s\r\n", MATTER_VENDOR_NAME);
  Serial.printf(" Product: %s\r\n", MATTER_PRODUCT_NAME);
  Serial.printf(" Device: %s\r\n", MATTER_DEVICE_NAME);
  Serial.printf(" Passcode: %lu\r\n", (unsigned long)MATTER_SETUP_PASSCODE);
  Serial.printf(" Discriminator: 0x%03X (%u)\r\n", MATTER_SETUP_DISCRIMINATOR, MATTER_SETUP_DISCRIMINATOR);
}

void setup() {
  button.begin(buttonPin);
  Serial.begin(115200);
  delay(100);

  // Check wakeup reason
  esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
  isTimerWake = (cause == ESP_SLEEP_WAKEUP_TIMER);
  if (isTimerWake) {
    Serial.println("Wakeup caused by timer. It will go back to deep sleep after publishing readings.");
  } else {
    Serial.println("ESP32 first boot / reset. It will stay awake for 5 minutes to allow commissioning.");
  }

  // Initialize BME280 sensor
  Wire.begin(I2C_SDA, I2C_SCL);
  if (!bme.begin(0x76, &Wire) && !bme.begin(0x77, &Wire)) {
    Serial.println("BME280 not found - check wiring and I2C pins.");
    while (true) delay(1000);
  }
  bme.setSampling(
    Adafruit_BME280::MODE_FORCED,
    Adafruit_BME280::SAMPLING_X1,
    Adafruit_BME280::SAMPLING_X1,
    Adafruit_BME280::SAMPLING_X1,
    Adafruit_BME280::FILTER_OFF
  );

// Connect to Wi-Fi if CHIPoBLE is not enabled
#if !CONFIG_ENABLE_CHIPOBLE
  matterConnectWiFi(WIFI_SSID, WIFI_PASSWORD);
#endif

  // Read initial sensor values and initialize Matter endpoints
  float t = 0, h = 0, p = 0;
  if (!readBME280(t, h, p)) {
    t = h = p = 0;
  }
  TemperatureSensor.begin(t);
  HumiditySensor.begin(h);
  PressureSensor.begin(p);

  // Apply Matter identity and commissioning codes
  applyMatterIdentity();

  // Start Matter stack and wait until ready
  Matter.begin();
  matterWaitUntilReady();

  // If not commissioned, print manual pairing code and QR code URL
  if (!Matter.isDeviceCommissioned()) {
    Serial.println("----------------------------------------");
    Serial.println("Device not commissioned yet.");
    Serial.printf("Manual pairing code: %s\r\n", Matter.getManualPairingCode().c_str());
    Serial.printf("QR code URL: %s\r\n", Matter.getOnboardingQRCodeUrl().c_str());
    Serial.println("----------------------------------------");
  }

  matterRestartIfNoFabric();

  // If this is a timer wakeup, wait for CASE session and publish readings
  if (isTimerWake) {
    uint32_t t0 = millis();
    while (!Matter.isOnline() && (millis() - t0) < ONLINE_TIMEOUT_MS) {
      matterRestartIfNoFabric();
      handleButton();
      delay(100);
    }

    if (Matter.isOnline()) {
      Serial.println("Controller online (CASE up) – publishing readings");
    } else {
      Serial.println("WARNING: Controller not online – publishing anyway");
    }

    // Publish sensor values
    updateSensorsAndMatter();

    // Stay awake so reports can reach Alexa; re-publish halfway
    Serial.printf("Staying awake %u ms...\r\n", POST_UPDATE_AWAKE_MS);

    t0 = millis();
    bool resent = false;
    while (millis() - t0 < POST_UPDATE_AWAKE_MS) {
      matterRestartIfNoFabric();
      handleButton();

      if (!resent && (millis() - t0) > (POST_UPDATE_AWAKE_MS / 2)) {
        Serial.println("Re-publishing readings...");
        updateSensorsAndMatter();
        resent = true;
      }

      delay(50);
    }

    goToDeepSleep();
  }

  // First boot / reset: one update, then 5 minute fully awake to allow commissioning to other controllers
  updateSensorsAndMatter();
  awakeStartMs = millis();
  Serial.println("Entering 5 minutes awake period...");
}

void loop() {
  // Check if the device is still commissioned. If not, restart to allow re-commissioning
  matterRestartIfNoFabric();
  handleButton();

  // Update sensor readings every SENSOR_INTERVAL_MS
  static uint32_t lastUpdate = 0;
  if (millis() - lastUpdate >= SENSOR_INTERVAL_MS) {
    lastUpdate = millis();
    updateSensorsAndMatter();
  }

  // After 5 minutes, go to deep sleep
  if (millis() - awakeStartMs >= FIRST_AWAKE_MS) {
    Serial.println("5 minutes finished: entering deep sleep cycle.");
    goToDeepSleep();
  }

  delay(50);
}
