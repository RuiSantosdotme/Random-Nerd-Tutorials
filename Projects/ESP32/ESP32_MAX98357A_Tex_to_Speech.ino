/*
  Rui Santos & Sara Santos - Random Nerd Tutorials
  Complete project details at https://RandomNerdTutorials.com/esp32-max98357a-i2s-digital-amplifier/
*/
#include "Arduino.h"
#include "Audio.h"
#include "WiFi.h"

// MAX98357 pins
#define MAX_DIN  7
#define MAX_LRC  6
#define MAX_BCLK 5

Audio audio;

// REPLACE WITH YOUR NETWORK CREDENTIALS
const char* ssid = "REPLACE_WITH_YOUR_SSID";
const char* password = "REPLACE_WITH_YOUR_PASSWORD";

// Callback function for debugging
void my_audio_info(Audio::msg_t m) {
    Serial.printf("%s: %s\n", m.s, m.msg);
}

void setup() {
    Serial.begin(115200);

    Audio::audio_info_callback = my_audio_info;
    // Start the Wi-Fi connection
    WiFi.begin(ssid, password);
    Serial.print("Connecting to Wi-Fi");
    while (WiFi.status() != WL_CONNECTED) {
      delay(500);
      Serial.print(".");
    }
    Serial.println("\nWi-Fi Connected!");
    
    audio.setPinout(MAX_BCLK, MAX_LRC, MAX_DIN);
    audio.setVolume(16); // default 0...21
    audio.connecttospeech("Hello world! Testing the ESP32.", "en"); // Google TTS
}

void loop() {
    audio.loop();
    vTaskDelay(1);
}
