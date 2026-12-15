#include <Arduino.h>
#include "esp_system.h"

static constexpr uint32_t CPU_FREQ = 240;
static constexpr size_t SAMPLES = 1000;

static portMUX_TYPE timingMUX = portMUX_INITIALIZER_UNLOCKED;
static uint32_t lows[SAMPLES];
static uint32_t highs[SAMPLES];

static uint32_t barrett_k;
static uint32_t barrett_mu;

static void barrettSetup(uint32_t n) {
  barrett_k = 32 - __builtin_clz(n);
  barrett_mu = ((uint64_t)1 << (2 * barrett_k)) / n;
}

static uint32_t __attribute__((noinline)) IRAM_ATTR mulModConstTime(uint32_t a, uint32_t b, uint32_t n) {
  uint32_t x = a * b;                      
  uint64_t t = (uint64_t)x * barrett_mu;    
  uint32_t q = (uint32_t)(t >> (2 * barrett_k));
  uint32_t r = x - q * n;

  r -= n & (uint32_t)(-(int32_t)(r >= n));
  r -= n & (uint32_t)(-(int32_t)(r >= n));
  return r;
}

static inline uint32_t ctSelect(uint32_t bit, uint32_t a, uint32_t b) {
  uint32_t mask = (uint32_t)(-(int32_t)bit); // all-1s if bit==1, all-0s if bit==0
  return (a & mask) | (b & ~mask);
}

static uint32_t IRAM_ATTR leakySqMul_fixed(uint32_t b, uint32_t exp, uint32_t m) {
  uint32_t res = 1U % m;  
  uint32_t curr = b % m;  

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

  // Warm-up
  portENTER_CRITICAL(&timingMUX);
  sink = leakySqMul_fixed(*bp, *ep, *mp);
  portEXIT_CRITICAL(&timingMUX);

  for (size_t i = 0; i < count; i++) {
    uint32_t b = *bp;
    uint32_t exp = *ep;
    uint32_t m = *mp;

    portENTER_CRITICAL(&timingMUX);
    uint32_t t0 = ESP.getCycleCount();
    uint32_t res = leakySqMul_fixed(b, exp, m);
    uint32_t t1 = ESP.getCycleCount();
    portEXIT_CRITICAL(&timingMUX);

    outDel[i] = t1 - t0;
    sink ^= res;
  }
  (void)sink;
}

static volatile uint32_t modulo = 65521U;
static volatile uint32_t base   = 12345U;
static volatile uint32_t low    = 0x0001U;
static volatile uint32_t high   = 0xFFFFU;


static void barrettSelfTest(uint32_t n, int trials) {
  bool ok = true;
  for (int i = 0; i < trials; i++) {
    uint32_t a = (uint32_t)random(0, n);
    uint32_t b = (uint32_t)random(0, n);
    uint32_t got = mulModConstTime(a, b, n);
    uint32_t want = (uint32_t)(((uint64_t)a * b) % n);
    if (got != want) {
      ok = false;
      Serial.printf("MISMATCH a=%u b=%u got=%u want=%u\n", a, b, got, want);
    }
  }
  Serial.printf("barrett self-test: %s (%d trials)\n", ok ? "PASS" : "FAIL", trials);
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
}

void loop() {
  static bool ranOnce = false;

  if (!ranOnce) {
    measureBatch(&base, &low, &modulo, lows, SAMPLES);
    measureBatch(&base, &high, &modulo, highs, SAMPLES);

    Serial.println("START LOW");
    for (size_t i = 0; i < SAMPLES; i++) {
      Serial.println(lows[i]);
    }
    Serial.println("END LOW");

    Serial.println("START HIGH");
    for (size_t i = 0; i < SAMPLES; i++) {
      Serial.println(highs[i]);
    }
    Serial.println("END HIGH");

    ranOnce = true;
  }
  delay(200);
}