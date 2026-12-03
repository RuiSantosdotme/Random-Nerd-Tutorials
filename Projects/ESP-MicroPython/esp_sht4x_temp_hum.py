# Rui Santos & Sara Santos - Random Nerd Tutorials
# Complete project details at https://RandomNerdTutorials.com/micropython-esp32-esp8266-sht41/

from machine import SoftI2C, Pin
import time
from sht4x import SHT4x, Mode

# Create I2C bus (adjust pins for your board)
i2c = SoftI2C(scl=Pin(9), sda=Pin(8), freq=100000)  # ESP32-S3 example
#i2c = SoftI2C(scl=Pin(22), sda=Pin(21), freq=100000)  # ESP32 example
#i2c = SoftI2C(scl=Pin(5), sda=Pin(4), freq=100000)  # ESP8266 example

sht = SHT4x(i2c)

print("Serial number:", hex(sht.serial_number))

# Optional: change measurement mode
sht.mode = Mode.NOHEAT_HIGHPRECISION
# sht.mode = Mode.LOWHEAT_100MS   # example with heater

print("Current mode:", Mode.string[sht.mode])

while True:
    temp_c = sht.temperature
    temp_f = sht.temperature_f
    rh = sht.relative_humidity

    print(f"Temperature: {temp_c:.1f} °C")
    print(f"Temperature: {temp_f:.1f} °F")
    print(f"Humidity:    {rh:.1f} %")
    print()
    time.sleep(10)
