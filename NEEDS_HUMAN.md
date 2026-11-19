# Needs the owner (2026-11-19, overnight)

## The Vita dropped off the network
During a diagnostic device run the Vita stopped answering: no ping reply at its address, every vita-agent command times out. It is either
asleep (Wi-Fi off) or the app/console hung. Nothing was pressed or rebooted. Please wake it (or check the screen for an error/crash dialog
and tell me what it says), make sure the agent plugin is back, and I will rerun the device loop.

## T3 status
Ran on the Vita (driven by the agent), last good run: the kill has no slow frame; the arena cache redraw no longer makes a slow frame;
the stage change frame was 60 ms (EndBattle update 47.7 ms + a second update + the draw).
Committed after that, verified on PC and in the test suites only (c4c00f5): engine method calls without a C lookup, cached hidden-field keys
(PC: object creation ~25% faster), and a frame stops after an update over 25 ms (the rest of its updates run in the next frames).
Expected on the Vita: the stage change frame around 50 ms or just under. Not measured yet.
