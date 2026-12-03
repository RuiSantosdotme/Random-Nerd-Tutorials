# Rui Santos & Sara Santos - Random Nerd Tutorials
# Complete project details at https://RandomNerdTutorials.com/micropython-esp32-esp8266-sht41/

from machine import Pin, SoftI2C
from time import sleep
import ssd1306
from sht4x import SHT4x, Mode

# ESP32 default pins
i2c = SoftI2C(scl=Pin(9), sda=Pin(8), freq=100000)     # ESP32-S3
#i2c = SoftI2C(scl=Pin(22), sda=Pin(21), freq=100000)  # ESP32 example
# i2c = SoftI2C(scl=Pin(5), sda=Pin(4), freq=100000)   # ESP8266 example

# OLED setup
oled_width = 128
oled_height = 64
oled = ssd1306.SSD1306_I2C(oled_width, oled_height, i2c)

# SHT4x sensor
sht = SHT4x(i2c)
sht.mode = Mode.NOHEAT_HIGHPRECISION

print("Serial number:", hex(sht.serial_number))

while True:
    temp_c = sht.temperature
    temp_f = sht.temperature_f
    rh = sht.relative_humidity

    oled.fill(0)
    oled.text("SHT41 Sensor", 0, 0)
    # Temperature Celsius
    oled.text("Temp: {:.1f} C".format(temp_c), 0, 16)

    # Uncomment for fahrenheit
    # oled.text("Temp: {:.1f} F".format(temp_f), 0, 28)

    # Humidity
    oled.text("Hum:  {:.1f} %".format(rh), 0, 28)

    # Update the OLED
    oled.show()

    print(f"Temperature: {temp_c:.1f} °C")
    print(f"Temperature: {temp_f:.1f} °F")
    print(f"Humidity:    {rh:.1f} %")
    print()

    sleep(2)
