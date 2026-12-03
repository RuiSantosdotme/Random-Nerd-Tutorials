# MicroPython driver for Sensirion SHT4x (SHT40 / SHT41 / SHT45)
# https://randomnerdtutorials.com/micropython-esp32-esp8266-sht41/
# Adapted from Adafruit CircuitPython SHT4x API: https://docs.circuitpython.org/projects/sht4x/en/stable/api.html

from micropython import const
import time
import struct

_SHT4X_DEFAULT_ADDR = const(0x44)
_SHT4X_READSERIAL   = const(0x89)
_SHT4X_SOFTRESET    = const(0x94)


class Mode:
    """Measurement modes (heater + precision)"""

    NOHEAT_HIGHPRECISION = 0xFD
    NOHEAT_MEDPRECISION  = 0xF6
    NOHEAT_LOWPRECISION  = 0xE0
    HIGHHEAT_1S          = 0x39
    HIGHHEAT_100MS       = 0x32
    MEDHEAT_1S           = 0x2F
    MEDHEAT_100MS        = 0x24
    LOWHEAT_1S           = 0x1E
    LOWHEAT_100MS        = 0x15

    string = {
        NOHEAT_HIGHPRECISION: "No heater, high precision",
        NOHEAT_MEDPRECISION:  "No heater, med precision",
        NOHEAT_LOWPRECISION:  "No heater, low precision",
        HIGHHEAT_1S:          "High heat, 1 second",
        HIGHHEAT_100MS:       "High heat, 0.1 second",
        MEDHEAT_1S:           "Med heat, 1 second",
        MEDHEAT_100MS:        "Med heat, 0.1 second",
        LOWHEAT_1S:           "Low heat, 1 second",
        LOWHEAT_100MS:        "Low heat, 0.1 second",
    }

    delay = {
        NOHEAT_HIGHPRECISION: 0.010,
        NOHEAT_MEDPRECISION:  0.005,
        NOHEAT_LOWPRECISION:  0.002,
        HIGHHEAT_1S:          1.100,
        HIGHHEAT_100MS:       0.110,
        MEDHEAT_1S:           1.100,
        MEDHEAT_100MS:        0.110,
        LOWHEAT_1S:           1.100,
        LOWHEAT_100MS:        0.110,
    }

    @classmethod
    def is_valid(cls, value):
        return value in cls.string


class SHT4x:
    def __init__(self, i2c, address=_SHT4X_DEFAULT_ADDR):
        self.i2c = i2c
        self.address = address
        self._buffer = bytearray(6)
        self.reset()
        self._mode = Mode.NOHEAT_HIGHPRECISION

    def _write_command(self, cmd):
        self.i2c.writeto(self.address, bytes([cmd]))

    def _read_data(self, length=6):
        return self.i2c.readfrom(self.address, length)

    @property
    def serial_number(self):
        """Unique 32-bit serial number"""
        self._write_command(_SHT4X_READSERIAL)
        time.sleep_ms(10)
        data = self._read_data(6)

        ser1 = data[0:2]
        ser1_crc = data[2]
        ser2 = data[3:5]
        ser2_crc = data[5]

        if ser1_crc != self._crc8(ser1) or ser2_crc != self._crc8(ser2):
            raise RuntimeError("Invalid CRC calculated")

        return (ser1[0] << 24) | (ser1[1] << 16) | (ser2[0] << 8) | ser2[1]

    def reset(self):
        """Soft reset – restores power-on defaults"""
        self._write_command(_SHT4X_SOFTRESET)
        time.sleep_ms(1)

    @property
    def mode(self):
        return self._mode

    @mode.setter
    def mode(self, new_mode):
        if not Mode.is_valid(new_mode):
            raise ValueError("mode must be a Mode constant")
        self._mode = new_mode

    @property
    def relative_humidity(self):
        """Relative humidity in %RH (0–100)"""
        return self.measurements[1]

    @property
    def temperature(self):
        """Temperature in degrees Celsius"""
        return self.measurements[0]

    @property
    def temperature_f(self):
        """Temperature in degrees Fahrenheit"""
        return self.temperature * 9 / 5 + 32

    @property
    def measurements(self):
        """Returns a tuple (temperature °C, relative humidity %RH)"""
        command = self._mode
        self._write_command(command)
        time.sleep(Mode.delay[self._mode])
        data = self._read_data(6)

        temp_data     = data[0:2]
        temp_crc      = data[2]
        humidity_data = data[3:5]
        humidity_crc  = data[5]

        if temp_crc != self._crc8(temp_data) or humidity_crc != self._crc8(humidity_data):
            raise RuntimeError("Invalid CRC calculated")

        temp_raw = struct.unpack(">H", temp_data)[0]
        temperature = -45.0 + 175.0 * temp_raw / 65535.0

        hum_raw = struct.unpack(">H", humidity_data)[0]
        humidity = -6.0 + 125.0 * hum_raw / 65535.0
        humidity = max(0.0, min(100.0, humidity))

        return (temperature, humidity)

    @staticmethod
    def _crc8(data):
        crc = 0xFF
        for byte in data:
            crc ^= byte
            for _ in range(8):
                if crc & 0x80:
                    crc = (crc << 1) ^ 0x31
                else:
                    crc <<= 1
        return crc & 0xFF
