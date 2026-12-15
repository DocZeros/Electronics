# Finding a Timing Channel on the ESP32 

**NOTE:** This is not a vulnerability of the microprocessor itself; just a showcase of an intentional timing channel - and my process through that.

## Motivation
When modelling threats (fancy way of saying securing systems), we often find many attack surfaces. When dealing with electronics, one of those is the pure metal itself. 

**Side Channel Attacks** exploit information that leaks through places OTHER than the code itself. This can be timing to execute code, power consumption and electromagnetic emissions. Timing attacks have been around for a long time, and are the oldest type of side channel attacks, dating back to Kocher's 1996 paper (which I used as an inspiration or reference) on timing attacks on RSA and Diffie-Hellman Algorithms.

Classic base RSA implementations often have a function to evaluate modulo of numbers raised to the power of exponents. They do this by using the _**square and multiply method**_ which works as follows: 

* Decompose the exponent into binary 
* Initialize result = 1
* If the current exponent bit is 1, then multiply i.e. result = (result * base) (mod m)
* Regardless of whether the bit is 1 or 0, square i.e. result = (result * result) (mod m)

However, if you notice, we are doing an extra operation in the case that the bit is 1, which means that it can most likely be exploited to get the exponent. We are *literally* going to measure the time it takes to do operations as an attack. 

**But why an ESP32? -** Mainly because of two functions - portENTER_CRITICAL() (and portEXIT_CRITICAL()) and ESP.getCycleCount(). The first two wrap the code into a critical section (here, a spinlock with interrupts disabled) where it is not prone to CPU interrupts (Background processes forcing the processor to deviate from its original task and hindering proper measurement such as a timer tick, for example). The other thing is an inbuilt function of the ESP32 to get the cycles passed, which can be used for measurement. 

## Hardware and Software needed to replicate 
This is one of the things I really liked - you just need an ESP32, a computer and a cable to connect the two. I just don't have access to a DSO, which is why I relied on the internal cycle counter of the ESP32.

On the **software** side, you will need an IDE, Arduino IDE (I used this, you can use whatever you like), and very interestingly, a decompiler such as Ghidra. You will see why in the following sections. 

A set of "rules" I followed when writing the code to isolate the measurements:
* Fix CPU Frequency - Just wrote a line in void setup() - `setCpuFrequencyMhz(240);`. You don't really have to do this with Arduino IDE, because under Tools, you can set your CPU Frequency, baud rate etc (although I did not do this so I would not recommend).
* Code in the IRAM - IRAM is the Instruction RAM. Critical functions are set as IRAM_ATTR to store them in the IRAM rather than the flash memory. This is much faster, otherwise fetching the instruction all the way from the flash (Secondary Memory) would make the program slower. Better to make use of the Modified Harvard architecture.
* Trial, then actual - Essentially call the function once to prepare, and then do the actual measurement loop. This avoids any cold start interference in the measurement. 

## The Intentional Vulnerability
Getting into the actual code now,

```
static uint32_t IRAM_ATTR leakySqMul(uint32_t b, uint32_t exp, uint32_t m) {
  uint32_t res = 1U % m;
  uint32_t curr = b % m;

  for (int i = 0; i < 16; i++) {
    uint32_t bit = (exp >> i) & 1U;
    if (bit != 0U) {
      res = mulMod(res, curr, m);
    }
    curr = mulMod(curr, curr, m);
  }
  return res;
}
```
**This** is the vulnerability; more specifically the branching if statement. As I mentioned earlier, it does one extra operation whenever the exponent bit is 1. So logically, it depends on the number of 1 bits in the binary representation of the exponent (This is called the Hamming weight - something I learned, along with Hamming Distance, from one of my Fundamentals of Data Engineering labs). 

An attacker's view would be that by this logic, exponent 0xFFFF (sixteen 1s) would take more time to compute than exponent 0x0001 (one 1). A perfect situation for a timing attack! Maybe, we can measure the number of clock cycles elapsed by the `ESP.getCycleCount()` function, and that would give us a definite difference? 

![A simple, basic timing attack](something.png)

Bingo! It does. This in itself is already a timing attack. I drew this up using matplotlib in python (a basic scraper which processes each test as a datapoint and plots them should suffice, however it is implemented). 

The actual use of this function, mulMod() will matter very much as you will see later on.  

## A difficult, realistic version of this attack
Now, what I did earlier was very ideal case; it never happens in real life. My main thought went to RSA, where the private exponent d used for decryption could be leaked by this process. However, the problem is that d does not change. The 0x0001 vs 0xFFFF case is not possible here. 

The attack described by Kocher in 1996 was the realistic and more difficult case. He suggested that we track the small differences across many different inputs, because each input would cause the underlying mathematics to slowly "reveal itself" in a way.

I updated the firmware; fixed a private exponent d = 41417, and ran it with distinct ciphertexts (the amount was represented by **nCiphers**), and each ciphertext was run a specific amount of times (this number was **samplesPerC**).

Then, I used a ***"cost"*** system to guess the bits of d. The cost being the computational expense of the value of the bit being in that place, split ciphertexts into predicted cheap and predicted expensive groups and check whether the split matched the real measured times. That should work right?

No? It didn't. The python script gave all the bits as identical. The script was not able to distinguish between cheap and expensive??

I started to lose faith, and wondered whether the private exponent could even be found using a timing attack. Iteration after iteration, bit by bit key recovery did not work, even when I changed the approaches (the bit_length() bucket approach, then the finer log2 approach). So, I just checked whether a timing attack was even possible in this case. It was. Setting nCiphers = 500, I got a weak statistical relation.

![Weak relation](initial.png)

Okay wait. Let's assume that for some reason, I can't do bit by bit key recovery. However, that would imply that I should **not** be getting this relation. What could possibly be the reason? Maybe going even deeper was better; Assembly should give me a clearer, no fluff idea about what instructions are being given to the machine.

## Reversing ROMs and the sketch itself
Arduino generally flashes a `.bin` file on to microprocessors. Using Sketch -> Export Compiled Binary gave me the elf file, which I could reverse. Then, I opened Ghidra and imported the file. ***Note that only Ghidra 11+ versions support the ESP32's Xtensa processor.*** 

I logically only had to look at the `mulMod()` function to understand what instructions were being processed. Okay, it uses the normal `mull` and `muluh` instructions. These are normal arithmetic instructions - `mull` is **multiply low**, it multiplies two 32 bit integers and stores the lower 32 bits of the 64 bit product to the register. `muluh` is **multiply unsigned high**, which does the same but with the upper 32 bits of the 64 bit product, while assuming that the operands were unsigned 32 bit integers (`uint32_t`). Everything is normal until here.

![Call who?](sketchFunction.png)

Then, I noticed the `callx8` instruction. That is interesting. I checked the memory address it led to by using Navigation -> Go to... (or just hit the G key), and it said "not in memory". That means that the function being called by this instruction is not in this elf, and in turn not in the flash. It went to the ESP32's ROM! This called function was used by every program that was flashed on the ESP32. 

Espressif, the company behind the ESP32, generally puts up their ROM elfs on GitHub. Here is the repo, and this is what I used for the project - [ESP32 ROM ELFs](https://github.com/espressif/esp-rom-elfs "Github repo for ESP32 ROM elfs"). On importing the elf into Ghidra (For me, it was the rev0 elf, you can use esptool.py to check whether rev0 or rev300 is applicable for you), the memory address led to the `__umoddi3` function. Looking at the decompiled function (the rightmost window), there was something interesting: `LZCOUNT()` - This function counts the leading zeros, and *normalises* the divisor. Nothing security related, just a plain arithmetic function.

![__umoddi3](LZCOUNTFunction.png)

While tracing through this function, I realized - the modulus never changes, which means that `LZCOUNT(modulus)` **never** changes. I had traced through enough to understand that the divisor's high word was 0, so it always ended up making the `(param_2 > param_3)` check true. I was initially thinking that this would be my explanation, why I was not able to attack my own vulnerability. However, this realization meant that this could not be the explanation. The `LZCOUNT()` step could not be the source of any ciphertext dependent timing variation. Something else was causing this in the code. It was the other part which I didn't see earlier, even though it was right in front of me was the `divlu` routine. I honestly did not know it was called this, nor was I well-versed in what it did. I just knew that it divided a 64 bit integer with a 32 bit integer. I had not really seen it in decompiled code, but I figured out by elimination that this code should be the reason why I was getting the weak relation. I won't be explaining it here, but you can read up on it in **Hacker's Delight by Henry S. Warren** (which I used as a reference to understand this better on my own).

I still wasn't done yet. A port of this logic in Python also wasn't fruitful (the correction count was always mathematically 0 for this modulus size, but normalisation could not be the answer), but now I had something concrete to point to. I was happy that I didn't have to guess it anymore. I saw the reason right in front of me in Ghidra.

## Removing the leak
Alright, now I had to fix two problems. 

1. **The original vulnerability** - the if branch causing the extra operation on the bit being 1, which causes a timing attack to be possible, as shown earlier in simpler form.

2. The % operator - this causes the program to call `__umoddi3`, which has value dependent timing (as found in the ROM disassembly), and this happens regardless of what branch is taken in the above situation. This may look very subtle but is a vulnerability. 

**Branch Fix -** Instead of branching out based on the bits, multiply every single time. Then, use a branchless statement to choose whether to keep the result. 

```
static inline uint32_t ctSelect(uint32_t bit, uint32_t a, uint32_t b) {
  uint32_t mask = (uint32_t)(-(int32_t)bit); 
  return (a & mask) | (b & ~mask);
}
```
*Unpacking this* - Suppose the bit is 1 (`bit = 1`). This would have caused an extra operation in the earlier, vulnerable function. Here, we create a mask out of the bit, so for our case, it tries to interpret -1 in unsigned which gives it `0xFFFFFFFF` (if bit was 0, it would give `0x00000000`). For the next line, remember that `1 & x -> x` and `0 & x -> 0`. ***Ultimately, if the bit was 1, it chooses a, and if bit was 0, it chooses b.*** It is essentially a 2x1 MUX by design. 

```
static uint32_t IRAM_ATTR leakySqMul(uint32_t b, uint32_t exp, uint32_t m) {
  uint32_t res = mulModConstTime(1U, 1U, m);
  uint32_t curr = mulModConstTime(b, 1U, m);

  for (int i = 0; i < 16; i++) {
    uint32_t bit = (exp >> i) & 1U;
    uint32_t c = mulModConstTime(res, curr, m);   
    res = ctSelect(bit, c, res);                   
    curr = mulModConstTime(curr, curr, m);                 
  }
  return res;
}
```
This essentially does the same thing, but now, with the "2x1 MUX", we can do the calculation of the product every time - and not only when the bit is 1. Then choose whether to use the product or not. To me, this looks slightly like very basic computer architecture (the part where we build ALUs using primitive digital components) where in the building of an ALU, we calculate all possible operations, but only choose the one based on the opcode (if I am not wrong).

**% Fix -** Used Barrett reduction, which is a standard replacement of standard modular arithmetic. barrMu and barrK are computed at startup from the modulus. 

Before trusting any timing measurement from this, a self-test comparing mulModConstTime against (a*b) % n ran at boot, printing PASS/FAIL — a wrong implementation would be worse than just leaving the leak outright.

```
static uint32_t mulModConstTime(uint32_t a, uint32_t b, uint32_t n) {
  uint64_t x = (uint64_t)a * (uint64_t)b;
  uint64_t t = x * barrMu;              
  uint32_t q = (uint32_t)(t >> (2 * barrK));
  uint32_t r = (uint32_t)x - q * n;

  r -= n & (uint32_t)(-(int32_t)(r >= n));  
  r -= n & (uint32_t)(-(int32_t)(r >= n));  
  return r;
}
```
The `r -= n...` line COULD turn into a branched situation, and that is covered later. 

## Verification
Now, it is time for the before and after. Mostly the after. Originally, the low - high test (0x0001 vs 0xFFFF) gave us a difference of ~1000 cycles. The result now was quite nice. 

![Verification in the terminal](verif.png)

**Welch's t-test** is used to compare the means of two groups, assuming they have different variances. Here, the two groups are LOW and HIGH. p is essentially the probability of observing a t more extreme than the t calculated than the samples themselves. t is calculated as follows

t = (X_2 - X_1) / sqrt(v_1/n_1 + v_2/n_2)

where X_i is the sample's mean, v_i is the sample's variance, n_i is the sample size

This value of p meant that the distributions cannot be differed from noise. This was it. ***The leak was gone, and I had the statistical proof for it.***

However, on checking again, I was still getting the weak, statistical relation. The reason for it was that `leakySqMul` was still running ` curr = b % m`, but that wasn't really a problem. Think about it: b was the ciphertext and m was the modulo, and both were public information. How I was checking was an inbuilt `check` mode in my Python script, which actually asked the question "did timing correlate with b at all?". Of course it would, in the calculation of `curr`, and it wouldn't matter whether I can do a timing attack there, because all you would get is public information. 