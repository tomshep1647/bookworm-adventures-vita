# Needs the owner (updated 2026-11-22)

## 1. Done: the Vita's connection (stable in every run since)

## 2. Done: a defeat restarts the chapter (your choice), behind the curtain you described

## 3. Answered (2026-11-21): after a win, the map, then the hall of treasure, then chapter 2 (TASKS.md T10)
One question from the scripts: the map skips the hall of treasure unless you own more than 3 treasures (BookManager:SetupChapter). You remember
it after chapter 1 with 1 treasure. If you can, check in the original: after chapter 1, does the hall come up, or does chapter 2 start at once?

## 4. Done: the closed curtain with its loading box (built from your loadingscreen.png, T39)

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

## 9. Done: sound (the owner: sounds great, the menu music is right)

## 10. Done: the intro loading screen (built from reference/native/IntroScreen.png; please look on the Vita)
Lex chomping across "loading" before the main menu. The photo did not arrive (nothing attached, nothing new in reference/): please save it into
reference/ (e.g. reference/24_intro_loading.png) and tell me.

## 11. Done (T34): the original's letter table is read out of your exe into the overlay
The board's letters now follow English letter frequencies, which plays naturally, but the original's exact table lives inside the exe (it is not in the game's
data or scripts). Reading it would mean looking into the exe's data with a tool (the rules say no disassembly without your OK). Is that OK, or keep ours?

---
# Close-out list: everything still needed from you to finish the game (2026-11-23)
Save screenshots into reference/native/ (any name; tell me which is which), clips anywhere under reference/. Already have: the main menu, its hovers, the
Options screen, the user list, "Really quit?", the loading curtain, a battle, the dialog, the battle menu, the intro.

## A. Screenshots of the original
1. ~~The book shelf~~ (T40): answered: the map's Back goes to the main menu (built). Nothing needed.
2. **Credits** (T36): a short **clip** (it is animated: data/credits.xml has creatures attacking each name, which then flies back at them). Options itself is built.
3. **New user** (T38): the screen after NEW in "Select a user" (name entry), and DELETE's confirmation.
4. **Mini-games** (T43): received 2026-11-25 (thanks); all three games and the hut are built. Still useful: **one screenshot of the hut itself** (the
   mini-games menu with its game buttons; ours places the buttons by guess) and of the high-score screen after an unlocked game. Was: the mini-games menu once unlocked (the hut), the screen of each game (Letter Rip, Link 'n Spell, Word Master) mid-play, a
   game's end/prize screen (the cha-ching). Also the map with a mini-game unlocked (the arrow/icon on it).
5. **Arena** (T44): its menu/intro, a timed battle mid-fight, the checkpoint screen between bosses, the end screen.
6. **Tome of Knowledge** (T45): its first page and a creature page (and how you page through it).
   Mine now runs on the Vita (build/device/tome_2_open.jpg, tome_3_down2.jpg). One question for your screenshot: when the Tome opens, is the first
   creature's page already filled in, or is the right page empty until you pick one? Mine opens empty (the script only highlights row 0).
7. **Hall of Fame** (T46): each of its pages (adventure, arena, mini-games).
8. ~~**Book 3's ending**~~ (T47): received 2026-11-25 (four .swf in input/). Was: it plays a Flash movie, images/cutscenes/Book3End.swf, which is not in main.pak (nor Book2Intro.swf). Please look in
   your PC install's images/cutscenes folder for .swf files and copy any into input/. A clip of the ending still helps.

## B. Clips (short phone videos are fine)
9. **Scramble** (T50): pressing Scramble once (how the tiles leave and come back).
10. **An overkill** (T23): optional now (your description is in), a clip would confirm the speeds.

## C. Questions
11. Answered 2026-11-25 (on a defeat: the map, the same location, then the hall to pick 3). Still open: after chapter 1, did the hall of treasure come up, or chapter 2 straight away? (T29; the scripts say only with more than 3 treasures.)
12. ~~Answered 2026-11-25: yes, the same enemy (T42 built).~~ Quitting in the middle of a chapter and coming back: did the original resume at the same enemy? (T42)
13. ~~Answered 2026-11-25: yes, the game's name and logo (T49).~~ The app's name and icon on the Vita home screen (T49): keep "Bookworm Adventures Deluxe"? Use the game's own logo for the icon/LiveArea?

## D. On the Vita, when it is charged (your eyes and ears)
14. The intro (Lex eating LOADING), a story dialog, the battle menu, an overkill, the new letters: anything off?
15. **New user (T38):** on the main menu tap "(Click here to change users)", press NEW (or Square): does the Vita's keyboard appear, can you type a
    name and confirm it, and does the name show in the box? Then OK picks the user (the menu's bubble shows the name). The agent cannot see the system
    keyboard, so this is untested. Please do not delete Lex unless you mean to: it deletes your progress (a copy is in ~/vita-backup/bookworm/).
16. **Options and Really Quit? (T36, T37):** Options from the toolbox (volumes, Show Letter Values) and the boot's "Really Quit?": anything off?
