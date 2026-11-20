# Needs the owner (updated 2026-11-20 morning)

## 1. The Vita dropped off the network again (2026-11-20, during the chapter 1 device run)
It stopped answering after ~128 s of the run (three enemies killed on the device: Spearman, Warrior, Hound). The last log lines are ordinary battle
stats, nothing points at a crash, but I cannot tell a hang from the Wi-Fi sleeping. Please check the screen (error dialog? frozen frame?) and wake it.
Chapter 1 to its end is verified on PC only so far (attack_test); the device run of the whole chapter is owed.

## 2. Done: a defeat restarts the chapter (your choice), behind the curtain you described

## 3. A decision: what happens after winning a chapter
Chapter 1 now plays to its end (T7): after the boss, the new-treasure screen, Cross, the curtain closes. The original then goes to the chapter map
(C++, not built). For now the screen stays on "Chapter won. The next screen is not built yet." Options:
- (a) start chapter 2 directly behind the curtain (like the defeat restart),
- (b) go back to the main menu,
- (c) keep the placeholder until the map screen exists.

## 4. When convenient
A screenshot of the closed curtain with the loading bar in the original: the banner and bar placement is a guess (the curtain itself matches your frames).
