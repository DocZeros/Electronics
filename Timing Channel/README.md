# Intentional Timing Side-Channel on the ESP32
**Note:** This is not a vulnerability on the ESP32.

Implementing an intentional timing side-channel in square-and-multiply modular exponentiation on the ESP32. Further details are in `Details.md` 

## Repository Structure

| File | Description |
| --- | --- |
| `Details.md` | Full post-mortem covering setup, statistical checks, Ghidra ROM analysis, and mitigation |
| `lowHighVersion.ino` | Firmware for the `0x0001` vs `0xFFFF` Hamming-weight timing test and constant-time fix verification |
| `rsaVersion.ino` | Firmware sweeping multiple ciphertexts against a fixed private exponent (`d = 41417`) |
| `analysis_kocher_stage.py` | Earlier analysis script using the `log2` cost heuristic for bit recovery |
| `analysis.py` | Final analysis/scraper script with Welch's t-test, plotting, `check` mode, and a Python port/selftest of `__umoddi3` |

## To replicate

1. Flash either `.ino` sketch to an ESP32 at `115200` baud (the sketch runs at `240 MHz` and prints a Barrett self-test on boot).
2. Run the analysis script directly over serial or on a saved log file:

```bash
# Instead of --port, you can use --file <FILE> with a .txt file 
# containing what shows up on the Serial Monitor. 
# I used port scraping in my setup.

# Before/after LOW vs HIGH test + histogram/boxplot
python analysis.py --port <PORT> --mode lowhigh --out verif.png

# Check ciphertext-value correlation on fixed-d sweep
python analysis.py --port <PORT> --mode check
```
