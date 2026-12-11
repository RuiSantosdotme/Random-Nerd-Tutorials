/*  Rui Santos & Sara Santos - Random Nerd Tutorials
    THIS EXAMPLE WAS TESTED WITH THE FOLLOWING HARDWARE:
    1) Freenove ESP32-S3 Display 2.8 inch 240x320 IPS Capacitive Touchscreen (FNK0104B): https://makeradvisor.com/tools/freenove-esp32-s3-display-2-8/
      SET UP INSTRUCTIONS: https://RandomNerdTutorials.com/freenove-esp32-s3-display-capacitive-touchscreen-fnk0104b/
    Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files. The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.
*/
#include <LovyanGFX.hpp>

// LovyanGFX configuration for the Freenove ESP32-S3 Display 2.8 inch (FNK0104B)
class LGFX : public lgfx::LGFX_Device {
  lgfx::Panel_ILI9341 _panel_instance;  // Display driver: ILI9341V
  lgfx::Bus_SPI       _bus_instance;    // The display is connected to the ESP32-S3 via SPI
  lgfx::Light_PWM     _light_instance;  // Display backlight control
  lgfx::Touch_FT5x06  _touch_instance;  // Capacitive touch controller: FT6336U (I2C)

public:
  LGFX(void) {
    // SPI bus settings
    {
      auto cfg = _bus_instance.config();
      cfg.spi_host = SPI2_HOST;
      cfg.spi_mode = 0;
      cfg.freq_write = 40000000;  // SPI clock to write to the display (40MHz)
      cfg.freq_read = 16000000;   // SPI clock to read from the display (16MHz)
      cfg.spi_3wire = false;
      cfg.use_lock = true;
      cfg.dma_channel = SPI_DMA_CH_AUTO;
      cfg.pin_sclk = 12;  // TFT_SCLK
      cfg.pin_mosi = 11;  // TFT_MOSI
      cfg.pin_miso = 13;  // TFT_MISO
      cfg.pin_dc = 46;    // TFT_DC
      _bus_instance.config(cfg);
      _panel_instance.setBus(&_bus_instance);
    }
    // Display panel settings
    {
      auto cfg = _panel_instance.config();
      cfg.pin_cs = 10;    // TFT_CS
      cfg.pin_rst = -1;   // TFT_RST is connected to the ESP32-S3 EN/RESET pin
      cfg.pin_busy = -1;
      cfg.panel_width = 240;
      cfg.panel_height = 320;
      cfg.offset_x = 0;
      cfg.offset_y = 0;
      cfg.offset_rotation = 2;  // Display orientation for this board: setRotation(1) is landscape mode
      cfg.readable = true;
      cfg.invert = true;        // The IPS panel needs the colors inverted
      cfg.rgb_order = false;    // BGR color order. If red and blue appear swapped, set this to true
      cfg.dlen_16bit = false;
      cfg.bus_shared = false;   // The display doesn't share the SPI bus with other devices
      _panel_instance.config(cfg);
    }
    // Backlight settings
    {
      auto cfg = _light_instance.config();
      cfg.pin_bl = 45;  // TFT_BL
      cfg.invert = false;
      cfg.freq = 44100;
      cfg.pwm_channel = 7;
      _light_instance.config(cfg);
      _panel_instance.setLight(&_light_instance);
    }
    // Touchscreen settings
    {
      auto cfg = _touch_instance.config();
      cfg.x_min = 239;  // The touchscreen X axis is mirrored in relation to the display,
      cfg.x_max = 0;    // so the min and max X values are swapped
      cfg.y_min = 319;
      cfg.y_max = 0;
      cfg.pin_int = 17;  // CTP_INT
      cfg.pin_rst = 18;  // CTP_RST
      cfg.bus_shared = false;
      cfg.offset_rotation = 0;
      cfg.i2c_port = 1;
      cfg.i2c_addr = 0x38;  // FT6336U I2C address
      cfg.pin_sda = 16;     // CTP_SDA
      cfg.pin_scl = 15;     // CTP_SCL
      cfg.freq = 400000;
      _touch_instance.config(cfg);
      _panel_instance.setTouch(&_touch_instance);
    }
    setPanel(&_panel_instance);
  }
};

// Create the display object
LGFX tft;

#define SCREEN_WIDTH 320
#define SCREEN_HEIGHT 240

// Touchscreen coordinates: (x, y) and number of touch points (n)
int x, y, n;

// Print Touchscreen info about X, Y and number of Touch Points on the Serial Monitor
void printTouchToSerial(int touchX, int touchY, int touchN) {
  Serial.print("X = ");
  Serial.print(touchX);
  Serial.print(" | Y = ");
  Serial.print(touchY);
  Serial.print(" | Touch Points = ");
  Serial.print(touchN);
  Serial.println();
}

// Print Touchscreen info about X, Y and number of Touch Points on the TFT Display
void printTouchToDisplay(int touchX, int touchY, int touchN) {
  // Clear TFT screen
  tft.fillScreen(TFT_WHITE);
  tft.setTextColor(TFT_BLACK, TFT_WHITE);

  int centerX = SCREEN_WIDTH / 2;
  int textY = 80;

  String tempText = "X = " + String(touchX);
  tft.drawString(tempText, centerX, textY);

  textY += 30;
  tempText = "Y = " + String(touchY);
  tft.drawString(tempText, centerX, textY);

  textY += 30;
  tempText = "Touch Points = " + String(touchN);
  tft.drawString(tempText, centerX, textY);
}

void setup() {
  Serial.begin(115200);

  // Start the TFT display and the touchscreen
  tft.init();
  // Set the TFT display rotation in landscape mode
  tft.setRotation(1);

  // Select the font: Font4 is a 26 pixel high font
  tft.setFont(&fonts::Font4);
  // The X and Y coordinates passed to drawString() set the top center of the text
  tft.setTextDatum(top_center);

  // Clear the screen before writing to it
  tft.fillScreen(TFT_WHITE);
  tft.setTextColor(TFT_BLACK, TFT_WHITE);

  // Set X and Y coordinates for center of display
  int centerX = SCREEN_WIDTH / 2;
  int centerY = SCREEN_HEIGHT / 2;

  tft.drawString("Hello, world!", centerX, 30);
  tft.drawString("Touch screen to test", centerX, centerY);
}

void loop() {
  // Array to save the touch points data (the FT6336U detects up to 2 touch points at the same time)
  lgfx::touch_point_t touchPoints[2];

  // Read the touchscreen: getTouch() returns the number of touch points detected
  n = tft.getTouch(touchPoints, 2);

  // Checks if the Touchscreen was touched, and prints X, Y and number of Touch Points on the TFT display and Serial Monitor
  if (n > 0) {
    // LovyanGFX converts the touch coordinates to match the display rotation set with tft.setRotation()
    x = touchPoints[0].x;
    y = touchPoints[0].y;

    printTouchToSerial(x, y, n);
    printTouchToDisplay(x, y, n);

    delay(100);
  }
}
