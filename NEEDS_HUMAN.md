# Needs the owner (2026-11-19)

## The Vita lost its memory card (blocks every device run)
The Vita shows "The memory card has been removed. ... This system will restart." with an OK button. Every read on ux0: fails with
firmware error 0x80010013 (ur0: still works, the agent is connected). Pressing OK reboots the console, and the rules say no reboot without
your OK, so it was left as is. Please press OK (or reboot), check the SD2Vita card is seated, and tell me when ux0: is back.
Nothing was being written to ux0: when it dropped (the VPK upload was refused at its start).

## T3 status (not a blocker)
Done and committed, verified on PC and in the test suite; NOT yet run on the Vita (the card dropped first):
- software canvas: no division per pixel in canvas_blit_quad / canvas_blit_scaled (the arena cache re-render took ~456 ms on the Vita);
- common.FirstAvailableIndex in C (O(n^2) over the gravestone's ~160 particles at the stage change).
Still open after a device measurement: the refill's 10 new tiles (~42-52 ms at the kill), the rest of EndBattle (~71 ms before these fixes).
