/*
 * Contains some trigonometric functions.
 * The ANSI C equivalents are likely faster, but using any sin/cos/tan function incurs a memory penalty of 460 bytes on ESP8266, likely for lookup tables.
 * This implementation has no extra static memory usage.
 *
 * Source of the cos_t() function: https://web.eecs.utk.edu/~azh/blog/cosine.html (cos_taylor_literal_6terms)
 */

#include <Arduino.h> //PI constant

//#define WLED_DEBUG_MATH

// Note: cos_t, sin_t and tan_t are very accurate but slow
// the math.h functions use several kB of flash and are to be avoided if possible
// sin16_t / cos16_t are faster and much more accurate than the fastled variants
// sin_approx and cos_approx are float wrappers for sin16_t/cos16_t and have an accuracy better than +/-0.0015 compared to sinf()
// sin8_t / cos8_t are fastled replacements and use sin16_t / cos16_t. Slightly slower than fastled version but very accurate


// Taylor series approximations, replaced with Bhaskara I's approximation
/*
#define modd(x, y) ((x) - (int)((x) / (y)) * (y))

float cos_t(float phi)
{
  float x = modd(phi, M_TWOPI);
  if (x < 0) x = -1 * x;
  int8_t sign = 1;
  if (x > M_PI)
  {
      x -= M_PI;
      sign = -1;
  }
  float xx = x * x;

  float res = sign * (1 - ((xx) / (2)) + ((xx * xx) / (24)) - ((xx * xx * xx) / (720)) + ((xx * xx * xx * xx) / (40320)) - ((xx * xx * xx * xx * xx) / (3628800)) + ((xx * xx * xx * xx * xx * xx) / (479001600)));
  #ifdef WLED_DEBUG_MATH
  Serial.printf("cos: %f,%f,%f,(%f)\n",phi,res,cos(x),res-cos(x));
  #endif
  return res;
}

float sin_t(float phi) {
  float res =  cos_t(M_PI_2 - phi);
  #ifdef WLED_DEBUG_MATH
  Serial.printf("sin: %f,%f,%f,(%f)\n",x,res,sin(x),res-sin(x));
  #endif
  return res;
}

float tan_t(float x) {
  float c = cos_t(x);
  if (c==0.0f) return 0;
  float res = sin_t(x) / c;
  #ifdef WLED_DEBUG_MATH
  Serial.printf("tan: %f,%f,%f,(%f)\n",x,res,tan(x),res-tan(x));
  #endif
  return res;
}
*/

// 16-bit quarter-wave 7th-degree odd minimax polynomial sine approximation
// input is 16bit unsigned (0-65535 -> 0..2*pi), output is 16bit signed (-32767 to +32767)
// optimized integer implementation by @dedehai
// Note: max error is 1.09LSB compared to sinf() and a lot faster: 70x (C3), 50x (ESP8266), 5x (ESP32)
int16_t sin16_t(uint16_t theta) {
  const bool neg = (theta & 0x8000u) != 0;
  uint32_t q = theta & 0x7FFFu;
  if (q > 0x4000u) q = 0x8000u - q;           // fold to [0, 0x4000] == [0, pi/2]
  const uint32_t q2 = (q * q) >> 12;          // u^2 in Q16 [0..65536]
  uint32_t t = 5221u   - ((295u * q2) >> 16);
  t          = 42332u  - ((t    * q2) >> 16);
  t          = 102939u - ((t    * q2) >> 16);
  const int32_t y = (int32_t)((q * t + 16384u) >> 15);
  return neg ? (int16_t)-y : (int16_t)y;
}

int16_t cos16_t(uint16_t theta) {
  return sin16_t(theta + 0x4000); //cos(x) = sin(x+pi/2)
}

// 8-bit version of Nick Capens fast sine (parabola based A + B x + C x\^2)
// optimized integer implementation by @dedehai (2x faster than calling sin16_t and more accurate)
uint8_t sin8_t(uint8_t theta) {
  uint32_t x = theta & 0x7Fu;
  uint32_t p = x * (128u - x);
  int32_t  v = (int32_t)(p * (101749u + (p << 3) - p));
  int32_t  sign = (int32_t)(int8_t)theta >> 7; // 0 if <128, -1 if >=128 (slli+srai on RV32)
  v = (v ^ sign) - sign;                       // branchless negate (xor+sub)
  return (uint8_t)((uint32_t)(0x20000000 + v) >> 22);
}

uint8_t cos8_t(uint8_t theta) {
  return sin8_t(theta + 64); //cos(x) = sin(x+pi/2)
}

float sin_approx(float theta) {
  uint16_t scaled_theta = (int)(theta * (65536.0f / (float)M_TWOPI));
  return (float)sin16_t(scaled_theta) * (1.0f / 32767.0f);
}

float cos_approx(float theta) {
  uint16_t scaled_theta = (int)(theta * (65536.0f / (float)M_TWOPI));
  return (float)sin16_t(scaled_theta + 0x4000) * (1.0f / 32767.0f);
}

float tan_approx(float x) {
  uint16_t scaled_theta = (int)(x * (65536.0f / (float)M_TWOPI));
  int32_t c = sin16_t(scaled_theta + 0x4000);
  if (c == 0) return 0.0f;
  return (float)sin16_t(scaled_theta) / (float)c;
}

// Single-precision float atan2_t
float atan2_t(float y, float x) {
  float ax = fabsf(x);
  float ay = fabsf(y);
  bool swap = (ay > ax);
  float a = (swap ? ax : ay) / ((swap ? ay : ax) + 1e-10f);
  float s = a * a;
  float r = ((0.079331f * s - 0.288679f) * s + 0.995354f) * a;
  if (swap)     r = (float)M_PI_2 - r;
  if (x < 0.0f) r = (float)M_PI - r;
  return (y < 0.0f) ? -r : r;
}

// Pure 32-bit integer atan2 returning 0..65535 (0..360 deg), max error 0.055 deg, exact at 45 deg
uint16_t atan2_16(int32_t y, int32_t x) {
  uint32_t ax = (x < 0) ? (uint32_t)(-x) : (uint32_t)x;
  uint32_t ay = (y < 0) ? (uint32_t)(-y) : (uint32_t)y;
  if ((ax | ay) == 0u) return 0u;
  bool swap = (ay > ax);
  uint32_t a = swap ? ax : ay;
  uint32_t b = swap ? ay : ax;
  while (b > 0xFFFFu) { a >>= 1; b >>= 1; }
  uint32_t u   = (a << 15) / b;
  int32_t  u2  = (int32_t)((u * u) >> 15);
  int32_t  acc = ((1620 * u2) >> 15) - 5996;
  acc          = ((acc  * u2) >> 15) + 20760;
  uint32_t ang = ((u * (uint32_t)acc) + 32768u) >> 16;
  if (swap)  ang = 16384u - ang;
  if (x < 0) ang = 32768u - ang;
  if (y < 0) ang = (65536u - ang) & 0xFFFFu;
  return (uint16_t)ang;
}

//https://stackoverflow.com/questions/3380628
// Absolute error <= 6.7e-5
float acos_t(float x) {
  float negate = float(x < 0);
  float xabs = std::abs(x);
  float ret = -0.0187293f;
  ret = ret * xabs;
  ret = ret + 0.0742610f;
  ret = ret * xabs;
  ret = ret - 0.2121144f;
  ret = ret * xabs;
  ret = ret + (float)M_PI_2;
  ret = ret * sqrtf(1.0f-xabs);
  ret = ret - 2 * negate * ret;
  float res = negate * (float)M_PI + ret;
  #ifdef WLED_DEBUG_MATH
  Serial.printf("acos: %f,%f,%f,(%f)\n",x,res,acos(x),res-acos(x));
  #endif
  return res;
}

float asin_t(float x) {
  float res = (float)M_PI_2 - acos_t(x);
  #ifdef WLED_DEBUG_MATH
  Serial.printf("asin: %f,%f,%f,(%f)\n",x,res,asin(x),res-asin(x));
  #endif
  return res;
}

// declare a template with no implementation, and only one specialization
// this allows hiding the constants, while ensuring ODR causes optimizations
// to still apply.  (Fixes issues with conflicting 3rd party #define's)
template <typename T> T atan_t(T x);
template<>
float atan_t(float x) {
  //For A/B/C, see https://stackoverflow.com/a/42542593
  static const double A { 0.0776509570923569 };
  static const double B { -0.287434475393028 };
  static const double C { (M_PI_4 - A - B) };
  // polynominal factors for approximation between 1 and 5
  static const float C0 {  0.089494f };
  static const float C1 {  0.974207f };
  static const float C2 { -0.326175f };
  static const float C3 {  0.05375f  };
  static const float C4 { -0.003445f };

  #ifdef WLED_DEBUG_MATH
  float xinput = x;
  #endif
  bool neg = (x < 0);
  x = std::abs(x);
  float res;
  if (x > 5.0f) { // atan(x) converges to pi/2 - (1/x) for large values
    res = (float)M_PI_2 - (1.0f/x);
  } else if (x > 1.0f) { //1 < x < 5
    float xx = x * x;
    res = (C4*xx*xx)+(C3*xx*x)+(C2*xx)+(C1*x)+C0;
  } else { // this approximation is only for x <= 1
    float xx = x * x;
    res = ((A*xx + B)*xx + C)*x;
  }
  if (neg) {
    res = -res;
  }
  #ifdef WLED_DEBUG_MATH
  Serial.printf("atan: %f,%f,%f,(%f)\n",xinput,res,atan(xinput),res-atan(xinput));
  #endif
  return res;
}

float floor_t(float x) {
  bool neg = x < 0;
  int val = x;
  if (neg) val--;
  #ifdef WLED_DEBUG_MATH
  Serial.printf("floor: %f,%f,%f\n",x,(float)val,floor(x));
  #endif
  return val;
}

float fmod_t(float num, float denom) {
  int tquot = num / denom;
  float res = num - tquot * denom;
  #ifdef WLED_DEBUG_MATH
  Serial.printf("fmod: %f,%f,(%f)\n",res,fmod(num,denom),res-fmod(num,denom));
  #endif
  return res;
}

// bit-wise integer square root calculation (exact)
uint32_t sqrt32_bw(uint32_t x) {
  if (x <= 1u) return x;
  uint32_t m;
  int lz;
#if defined(__riscv) && !defined(__riscv_zbb)
  m = x; lz = 0;
  if (!(m & 0xFFFF0000u)) { m <<= 16; lz += 16; }
  if (!(m & 0xFF000000u)) { m <<= 8;  lz += 8;  }
  if (!(m & 0xF0000000u)) { m <<= 4;  lz += 4;  }
  if (!(m & 0xC0000000u)) { m <<= 2;  lz += 2;  }
  if (!(m & 0x80000000u)) { m <<= 1;  lz += 1;  }
#else
  lz = __builtin_clz(x); // 1-cycle NSAU on Xtensa (8266/ESP32/S2/S3) or clz on Zbb (P4)
  m = x << lz;
#endif
  int32_t t = (int32_t)((m >> 15) & 0xFFFFu);
  int32_t acc = 921;
  acc = ((acc * t) >> 16) - 4221;
  acc = ((acc * t) >> 16) + 10332;
  acc = ((acc * t) >> 16) - 22912;
  acc = ((acc * t) >> 18) + 23166;
  uint32_t r = (uint32_t)(((acc * t) >> 16) + 46341);
  if (lz & 1) r = (r * 46341u + 24576u) >> 16;
  r >>= (lz >> 1);
  uint32_t sq = r * r;
  if (sq > x) r--;
  else if (x - sq > (r << 1)) r++;
  return r;
}
