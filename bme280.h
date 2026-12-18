/***************************************************************************
Modified BSD License
====================

Copyright © 2016, Andrei Vainik
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.
3. Neither the name of the organization nor the
   names of its contributors may be used to endorse or promote products
   derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS “AS IS” AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL COPYRIGHT HOLDER BE LIABLE FOR ANY
DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

This piece of code was combined from several sources
https://github.com/adafruit/Adafruit_BME280_Library
https://cdn-shop.adafruit.com/datasheets/BST-BME280_DS001-10.pdf
https://projects.drogon.net/raspberry-pi/wiringpi/i2c-library/

****************************************************************************/
#ifndef __BME280_H__
#define __BME280_H__

#include <math.h>
#include <stdint.h>

#define BME280_ADDRESS                0x76

#define BME280_REGISTER_DIG_T1        0x88
#define BME280_REGISTER_DIG_T2        0x8A
#define BME280_REGISTER_DIG_T3        0x8C
#define BME280_REGISTER_DIG_P1        0x8E
#define BME280_REGISTER_DIG_P2        0x90
#define BME280_REGISTER_DIG_P3        0x92
#define BME280_REGISTER_DIG_P4        0x94
#define BME280_REGISTER_DIG_P5        0x96
#define BME280_REGISTER_DIG_P6        0x98
#define BME280_REGISTER_DIG_P7        0x9A
#define BME280_REGISTER_DIG_P8        0x9C
#define BME280_REGISTER_DIG_P9        0x9E
#define BME280_REGISTER_DIG_H1        0xA1
#define BME280_REGISTER_DIG_H2        0xE1
#define BME280_REGISTER_DIG_H3        0xE3
#define BME280_REGISTER_DIG_H4        0xE4
#define BME280_REGISTER_DIG_H5        0xE5
#define BME280_REGISTER_DIG_H6        0xE7
#define BME280_REGISTER_CHIPID        0xD0
#define BME280_REGISTER_VERSION       0xD1
#define BME280_REGISTER_SOFTRESET     0xE0
#define BME280_RESET                  0xB6
#define BME280_REGISTER_CAL26         0xE1
#define BME280_REGISTER_CONTROLHUMID  0xF2
#define BME280_REGISTER_CONTROL       0xF4
#define BME280_REGISTER_CONFIG        0xF5
#define BME280_REGISTER_PRESSUREDATA  0xF7
#define BME280_REGISTER_TEMPDATA      0xFA
#define BME280_REGISTER_HUMIDDATA     0xFD

#define MEAN_SEA_LEVEL_PRESSURE       1013

/*
* Immutable calibration data read from bme280
*/
typedef struct
{
  uint16_t dig_T1;
  int16_t  dig_T2;
  int16_t  dig_T3;

  uint16_t dig_P1;
  int16_t  dig_P2;
  int16_t  dig_P3;
  int16_t  dig_P4;
  int16_t  dig_P5;
  int16_t  dig_P6;
  int16_t  dig_P7;
  int16_t  dig_P8;
  int16_t  dig_P9;

  uint8_t  dig_H1;
  int16_t  dig_H2;
  uint8_t  dig_H3;
  int16_t  dig_H4;
  int16_t  dig_H5;
  int8_t   dig_H6;
} bme280_calib_data;

/* Bosch datasheet, double-precision compensation. Reject disabled ADCs,
 * broken calibration, or readings outside the sensor's operating range.
 * Do not change any output on failure. */
static inline int bme280_compensate(const bme280_calib_data *cal, const uint8_t raw[8],
                                    float *temperature, float *humidity, float *pressure)
{
  int adc_p = (raw[0] << 12) | (raw[1] << 4) | (raw[2] >> 4);
  int adc_t = (raw[3] << 12) | (raw[4] << 4) | (raw[5] >> 4);
  int adc_h = (raw[6] << 8) | raw[7];
  if (!cal->dig_T1 || !cal->dig_P1 || adc_p == 0x80000 || adc_t == 0x80000 || adc_h == 0x8000) return -1;

  double a = (adc_t / 16384.0 - cal->dig_T1 / 1024.0) * cal->dig_T2;
  double b = adc_t / 131072.0 - cal->dig_T1 / 8192.0;
  double fine = a + b * b * cal->dig_T3;
  double t = fine / 5120.0;
  a = fine / 2.0 - 64000.0;
  b = (a * a * cal->dig_P6 / 32768.0 + a * cal->dig_P5 * 2.0) / 4.0 + cal->dig_P4 * 65536.0;
  a = (1.0 + (cal->dig_P3 * a * a / 524288.0 + cal->dig_P2 * a) / (524288.0 * 32768.0)) * cal->dig_P1;
  if (a == 0.0) return -1;
  double p = (1048576.0 - adc_p - b / 4096.0) * 6250.0 / a;
  p += (cal->dig_P9 * p * p / 2147483648.0 + p * cal->dig_P8 / 32768.0 + cal->dig_P7) / 16.0;
  p /= 100.0;  // Pa -> hPa
  double h = fine - 76800.0;
  h = (adc_h - (cal->dig_H4 * 64.0 + cal->dig_H5 * h / 16384.0)) *
      (cal->dig_H2 / 65536.0 * (1.0 + cal->dig_H6 * h / 67108864.0 * (1.0 + cal->dig_H3 * h / 67108864.0)));
  h *= 1.0 - cal->dig_H1 * h / 524288.0;
  if (!(t >= -40.0 && t <= 85.0 && p >= 300.0 && p <= 1100.0) || !isfinite(h)) return -1;
  *temperature = (float)t;
  *humidity = (float)fmax(0.0, fmin(h, 100.0));
  *pressure = (float)p;
  return 0;
}

#endif
