# Needs the owner (updated 2026-11-22)

## 1. The Vita dropped off the network again (2026-11-20, during the chapter 1 device run)
It stopped answering after ~128 s of the run (three enemies killed on the device: Spearman, Warrior, Hound). The last log lines are ordinary battle
stats, nothing points at a crash, but I cannot tell a hang from the Wi-Fi sleeping. Please check the screen (error dialog? frozen frame?) and wake it.
Chapter 1 to its end is verified on PC only so far (attack_test); the device run of the whole chapter is owed.

## 2. Done: a defeat restarts the chapter (your choice), behind the curtain you described

## 3. Answered (2026-11-21): after a win, the map, then the hall of treasure, then chapter 2 (TASKS.md T10)
One question from the scripts: the map skips the hall of treasure unless you own more than 3 treasures (BookManager:SetupChapter). You remember
it after chapter 1 with 1 treasure. If you can, check in the original: after chapter 1, does the hall come up, or does chapter 2 start at once?

## 4. When convenient
A screenshot of the closed curtain with the loading bar in the original: the banner and bar placement is a guess (the curtain itself matches your frames).

## 5. When convenient: the in-game menu (T9)
The battle's Menu button now opens a menu (Options / Quit To Main Menu / Return To Game, then "Are you sure?" YES / NO) built from the game's own dialog art,
but where things sit is my guess: reference/14 and 15 turned out to be battle frames from Volume 2. A screenshot of the original's menu over a battle, and of
"Are you sure?", would let me match it. Device screenshots of mine: build/device/menu_open.jpg, build/device/menu_confirm.jpg.

## 6. When convenient: an overkill in the original (T23)
When a word does far more damage than the enemy has left ("Whomped!", "Vanquished!", ...), the original zooms the view toward the enemy. I built the zoom, but
how far, how fast and for how long are guesses. A short clip (phone video is fine) of one overkill from chapter 6 on would let me match it.

## 7. Done: chapter 3's sail (the owner: looks good)

## 8. When convenient: a story dialog in the original (T26)
The story dialogs now show (Cassandra, Hephaestus, ...: portrait, text, "(Click to continue.)"), but their box is my design: the original drew it in code, not
from an image. A screenshot of any dialog in the original (e.g. the start of chapter 2 or 6) would let me match the box, the portrait's place and the fonts.
Mine: build/device/dialog_1.jpg (the continue line is hard to read in Hephaestus's colours).

## 9. Please listen (T30): the game has sound now
On the Vita: effects and music should play (menu, battles, boss, the jingles after a kill, the map). Please tell me:
- Is the main menu's music right? It is my guess (the scripts never name it). If it is wrong, the candidates are in build/overlay/music/ on the PC
  (\\wsl$ ... /bookworm-vita/build/overlay/music/subsong_08.ogg and subsong_12/13/14.ogg): which one is the menu?
- Anything wrong with the effects (missing, too loud/quiet, wrong pitch), or the music too loud against them? Do songs loop cleanly?
