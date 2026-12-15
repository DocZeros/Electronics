# Hardware Analysis and Designs
I like to mess around with circuits, microcontrollers and see the low level code they run on to understand how hardware truly works. I sometimes make things, and sometimes attack things, or both. Seeing how bare metal tells you the truth, and teaching it to lie is genuinely very interesting to me :)   

**Note:** Whatever I make, or attack here is only for learning. I won't publish actual hardware vulnerabilities or production grade hardware designs here. 

## Repository Structure
| Dir/File | Brief |
| :--- | :--- |
| `Timing Channel/` | Timing side-channel attack on square-and-multiply, ESP32 ROM (`__umoddi3`) reverse engineering in Ghidra, and constant-time mitigation via Barrett reduction + branchless MUX |
