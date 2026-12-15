#include <Arduino.h>
#include "esp_system.h"

static constexpr uint32_t CPU_FREQ = 240;
static constexpr size_t SAMPLES = 1000;
static constexpr size_t nCiphers = 500;
static constexpr size_t samplesPerC = 50;

static portMUX_TYPE timingMUX = portMUX_INITIALIZER_UNLOCKED;
static uint32_t lows[SAMPLES];
static uint32_t highs[SAMPLES];


static uint32_t barrK;
static uint32_t barrMu;   

static void barrettSetup(uint32_t n) {
  barrK = 32 - __builtin_clz(n);
  barrMu = (uint32_t)(((uint64_t)1 << (2 * barrK)) / n);
}

static uint32_t __attribute__((noinline)) IRAM_ATTR mulModConstTime(uint32_t a, uint32_t b, uint32_t n) {
  uint32_t x = a * b;
  uint64_t t = (uint64_t)x * barrMu;   
  uint32_t q = (uint32_t)(t >> (2 * barrK));
  uint32_t r = x - q * n;

  r -= n & (uint32_t)(-(int32_t)(r >= n));
  r -= n & (uint32_t)(-(int32_t)(r >= n));
  return r;
}

static inline uint32_t ctSelect(uint32_t bit, uint32_t a, uint32_t b) {
  uint32_t mask = (uint32_t)(-(int32_t)bit); 
  return (a & mask) | (b & ~mask);
}

static uint32_t IRAM_ATTR leakySqMul(uint32_t b, uint32_t exp, uint32_t m) {
  uint32_t res = mulModConstTime(1U, 1U, m);
  uint32_t curr = mulModConstTime(b, 1U, m);

  for (int i = 0; i < 16; i++) {
    uint32_t bit = (exp >> i) & 1U;
    uint32_t candidate = mulModConstTime(res, curr, m);   
    res = ctSelect(bit, candidate, res);                  
    curr = mulModConstTime(curr, curr, m);                
  }
  return res;
}

static void IRAM_ATTR measureBatch(
    volatile uint32_t *bp,
    volatile uint32_t *ep,
    volatile uint32_t *mp,
    uint32_t *outDel,
    size_t count) {
  volatile uint32_t sink = 0;

  // warm up :)
  portENTER_CRITICAL(&timingMUX);
  sink = leakySqMul(*bp, *ep, *mp);
  portEXIT_CRITICAL(&timingMUX);

  for (size_t i = 0; i < count; i++) {
    uint32_t b = *bp;
    uint32_t exp = *ep;
    uint32_t m = *mp;

    portENTER_CRITICAL(&timingMUX);
    uint32_t t0 = ESP.getCycleCount();
    uint32_t res = leakySqMul(b, exp, m);
    uint32_t t1 = ESP.getCycleCount();
    portEXIT_CRITICAL(&timingMUX);

    outDel[i] = t1 - t0;
    sink ^= res;
  }
  (void)sink;
}

static volatile uint32_t n = 251U * 257U;
static volatile uint32_t e = 65537U;
static volatile uint32_t d = 41417U;

static uint32_t total[nCiphers][samplesPerC];

static volatile uint32_t modulo = 65521U;
static volatile uint32_t base   = 12345U;
static volatile uint32_t low    = 0x0001U;
static volatile uint32_t high   = 0xFFFFU;

static void barrettSelfTest(uint32_t modv, int trials) {
  bool ok = true;
  for (int i = 0; i < trials; i++) {
    uint32_t a = (uint32_t)random(0, modv);
    uint32_t b = (uint32_t)random(0, modv);
    uint32_t got = mulModConstTime(a, b, modv);
    uint32_t want = (uint32_t)(((uint64_t)a * b) % modv);
    if (got != want) {
      ok = false;
      Serial.printf("MISMATCH a=%u b=%u got=%u want=%u\n", a, b, got, want);
    }
  }
  Serial.printf("barrett self-test (n=%u): %s (%d trials)\n", modv, ok ? "PASS" : "FAIL", trials);
}

void setup() {
  Serial.begin(115200);
  while (!Serial) {
    delay(10);
  }

  setCpuFrequencyMhz(CPU_FREQ);
  delay(100);

  Serial.printf("CPU frequency: %u\n", getCpuFrequencyMhz());

  barrettSetup(modulo);
  barrettSelfTest(modulo, 20000);
  barrettSetup(n);
  barrettSelfTest(n, 20000);
}

void loop() {
  static bool ranOnce = false;
  volatile uint32_t sink = 0;

  if (!ranOnce) {
    uint32_t mod_val = n;
    uint32_t priv_d = d;

    barrettSetup(mod_val); 

    portENTER_CRITICAL(&timingMUX);
    sink = leakySqMul(12345U % mod_val, priv_d, mod_val);
    portEXIT_CRITICAL(&timingMUX);

    Serial.println("START");
    for (size_t idx = 0; idx < nCiphers; idx++) {
      uint32_t c = (uint32_t)(((idx + 1U) * 9973U) % (mod_val - 1U)) + 1U;

      for (size_t s = 0; s < samplesPerC; s++) {
        portENTER_CRITICAL(&timingMUX);
        uint32_t t0 = ESP.getCycleCount();
        uint32_t pt = leakySqMul(c, priv_d, mod_val);
        uint32_t t1 = ESP.getCycleCount();
        portEXIT_CRITICAL(&timingMUX);

        total[idx][s] = t1 - t0;
        sink ^= pt;
      }

      Serial.print(c);
      for (size_t s = 0; s < samplesPerC; s++) {
        Serial.print(",");
        Serial.print(total[idx][s]);
      }
      Serial.println();
    }
    Serial.println("END");
    (void)sink;

    ranOnce = true;
  }
  delay(200);
}
