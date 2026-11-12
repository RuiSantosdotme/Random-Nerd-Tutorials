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

// Wi-Fi credentials for this sketch. Fill these in when the board cannot commission over BLE (Arduino prebuild on ESP32 / ESP32-S2): the sketch
// joins the AP itself. When Matter commissions over BLE (CHIPoBLE), the hub sends SSID and password — leave the placeholders; they are unused.
#define WIFI_SSID     "your-ssid"
#define WIFI_PASSWORD "your-password"

// Matter endpoints
MatterTemperatureSensor TemperatureSensor;
MatterHumiditySensor HumiditySensor;
MatterPressureSensor PressureSensor;

// I2C pins for the BME280
#define I2C_SDA 8
#define I2C_SCL 9

// BME280 
Adafruit_BME280 bme;

// Latest BME280 readings
float temperature, humidity, pressure;

// Update interval for the BME280 sensor readings (in milliseconds)
const uint32_t SENSOR_INTERVAL_MS = 30000;

// Button pin for decommissioning the Matter accessory
const uint8_t buttonPin = BOOT_PIN;
MatterButton button;

// Read BME280 sensor values
bool readBME280() {
  temperature = bme.readTemperature();
  humidity = bme.readHumidity();
  pressure = bme.readPressure() / 100.0F;
  return !(isnan(temperature) || isnan(humidity) || isnan(pressure));
}

void setup() {
  button.begin(buttonPin);

  Serial.begin(115200);

  // Initialize BME280 Sensor
  Wire.begin(I2C_SDA, I2C_SCL);
  if (!bme.begin(0x76, &Wire) && !bme.begin(0x77, &Wire)) {
    Serial.println("BME280 not found!");
    while(1); 
  }

// Connect to Wi-Fi if CHIPoBLE is not enabled
#if !CONFIG_ENABLE_CHIPOBLE
  matterConnectWiFi(WIFI_SSID, WIFI_PASSWORD);
#endif

  // Read initial sensor values and initialize Matter endpoints
  readBME280();
  TemperatureSensor.begin(temperature);
  HumiditySensor.begin(humidity);
  PressureSensor.begin(pressure);

  // Start Matter stack and wait until ready
  Matter.begin();
  matterWaitUntilReady();
}

void loop() {
  matterRestartIfNoFabric();

  static uint32_t lastUpdate = 0;
  // Read BME280 sensor values at defined intervals
  if (millis() - lastUpdate >= SENSOR_INTERVAL_MS) {
    lastUpdate = millis();

    if (readBME280()) {
      Serial.printf("Temperature: %.2f C | Humidity: %.2f %% | Pressure: %.2f hPa\r\n",
                    temperature, humidity, pressure);

      TemperatureSensor.setTemperature(temperature);
      HumiditySensor.setHumidity(humidity);
      PressureSensor.setPressure(pressure);
    }
  }

  matterButtonEvent_t ev;
  // Poll the button for events and handle long hold for decommissioning
  while ((ev = button.poll()) != MATTER_BUTTON_NONE) {
    if (ev == MATTER_BUTTON_LONG_HOLD) {
      Serial.println("Decommissioning Matter Accessory. It shall be commissioned again.");
      Matter.decommission();
    }
  }

  delay(100);
}
