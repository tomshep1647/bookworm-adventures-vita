# Battle data dump (`tools/battle_data.py`)

`python3 tools/battle_data.py [OUT.json]` writes `build/battle_data.json` (git-ignored: it holds game text, never commit or share it). It needs
`make extract` and the PC engine (`make build/battle`); the tool builds it if missing.

**How it works.** `build/battle --dump-data` boots the engine, starts the battle (creatures read the player), then instantiates every class under
`scripts/creatures/Book1-3`, `effects`, `items`, `treasures`, `attacks`, `defenses` with its own `new()` and `gTimedMode = false`, so the values are what the shipped
scripts produce for Adventure mode, branches included (Arena values are the other branch and are not dumped). It also dumps the capital-named numeric
constants and small tables (242). The Python side adds what the VM cannot say: which constructor argument ends up in which field, the methods a creature
overrides, and `scripts/<file>.luc:<function>:<line>` evidence from the bytecode.

## Format (top level)
| key | content |
|---|---|
| `meta` | sources, `counts` |
| `damage` | `gDamageByWordLength` (hearts), 16 entries, **index = adjusted word length - 1** (length 3 is `[2]` = 0.5 hearts); `by_length` spells it out. Matches the readme exactly |
| `gems` | `bonus_pct` (amethyst .15, emerald .2, sapphire .25, garnet .3, ruby .35, crystal .5, diamond 1), `spawn_by_word_length` (**index = adjusted length**; 6 -> Amethyst, 7 Emerald, 8 Garnet, 9 Sapphire, 10 Ruby, 11 Crystal, 12 Diamond, each `[[100, class]]`, below 6 `0`), `tile_classes` (14 classes incl. **TopazTile**, which the readme omits) |
| `letters` | where per-letter values live: **not in any script** (`ORIGINAL_LETTER_BONUSES` is created empty in `main.luc`, no store into it anywhere; the C++ filled it); applied in script by `TileEngine:GetWordValue` (`1 + LETTER_BONUSES[letter]`) and 62 other reads (`readers`); the readme's values used by our engine |
| `effects` | 24 classes: `ctor_args` (field -> 0-based constructor argument, heuristic), `field_gloss`, the default instance |
| `ailments` | the subset of `effects` that are ailments, status effects and tile effects |
| `items`, `treasures` | 4 and 31 classes: class fields, a default instance, methods |
| `attack_classes` | constructor argument map of `PAMAttackWrapper`, `PAMDefaultDefend`, `RegenerateHealth`, `LexDefaultAttack` |
| `selection` | how an enemy picks its attack each turn, as steps with evidence |
| `creatures` | `Book<n>/<Name>` -> see below (155 creatures) |
| `constants_all` | every numeric constant and small table dumped |

**A creature:** `name`, `xp`, `verbosity`, `treasure_dropped`, `attacks[]` (`name`, `description`, `label` = the `.pam` label, `min_turns`, `max_turns`,
`effects[]` = `{class, fields}`, `evidence`), `defenses[]` (`PAMDefaultDefend` label, chance), `first_attack`, `overrides_attack_logic` (methods that replace the
common choice), `methods_defined`, `evidence_init`.

## Selection of the attack (`selection`, all from `creatures/CreatureBaseClass` and `attacks/*`)
Each turn every attack counts one more in `mRateCounter`. An attack is a candidate if `mMin <= mRateCounter`. Its urgency is 100 when `mMin == mMax`,
1 when `mMax < mMin`, else `int((counter - mMin + 1) / (mMax - mMin + 1) * 100)` clamped to 1..100. `common.UrgencyChooser`: urgency >= 100 attacks are
"required" (one of them, uniformly at random if several), otherwise a weighted random draw over the urgencies. The chosen attack's counter resets to 0.
A creature with `SetFirstAttack` performs that attack once before this logic. Only 3 of 155 creatures override attack logic (Hydra, SphinxPuzzle, Codex).

## Counts (this pak)
155 creatures, 430 attacks (Adventure branch), 164 defenses (the scripts hold 167 `PAMDefaultDefend` constructions; the rest are in Arena branches), 24 effect classes, 14 tile
classes, 4 item classes, 31 treasure script files (30 treasures and the base class; the pak's class names differ from the readme's names, e.g. ArtemisBow, ArchOfApollo, TheseusBoots, so a name map is still to be made), 83 creatures with 3 attacks, 32 with 2, 23 with 4, 15 with 1, 2 with 5.

## Examples (names only)
- Trojan Spearman: 1 attack (`attack1`, a `DamageEffect` of 0.25 hearts, `min 0 / max -1`), 1 defense (`flinch`), XP 0.
- Medusa (boss): 3 attacks; the 2nd has a `PoisonTileEffect` + `DamageMultiplierEffect` + `DamageEffect` (3.5 hearts) with `min 3 / max 4`.
- Constructor of an attack: `PAMAttackWrapper:new(effect, min, max, pam, label, name, description [, flag])`; the effect is argument 0, and further effects are added with `AddEffect(effect, hide_icon)`.

## Caveats
- `ctor_args` is register tracking over bytecode: a field set from a default near an argument load (`mType`, `mDone`) can show up as a false hit.
- The dump is of default instances; effects built with required arguments (`HealingWordEffect`, `WordLengthEffect`) report an error and only have class fields.
- Nothing here says what the C++ did (letter values, letter frequencies, rounding of the adjusted word length): docs/battle_questions.md.


## Word effects: what animates, and what the engine did wrong (PC checks; the Vita has not shown the fix yet)
Read from the scripts (`tools/pseudo.py` output) and checked by `build/fxtest` (a recording painter sees every draw call).

| effect | driven by | per tick | draw |
|---|---|---|---|
| word-power glow (`IMAGE_WORDPOWER_GLOW_*`, `_SMALL`, `_INNER_*`) | `TileEngine:Update`: `mWPBrightness` 30 -> `mWPMaxBrightness` (128) and back, step `mWPPulseDir` = clamp((length-2)/3, 1, 4) per tick | yes (100 ticks/s): a 3-letter word makes a full up-down in ~2 s, 11+ letters in ~0.5 s | `Tile:Draw`: draw mode 1 (additive), `SetColorizeImages(true)`, `SetColor(b, b, b)`; the big images at b/2 |
| tile sparkles (`WP_SPARKLE_SMALL` / `MEDIUM` / `RED_SPARKLE`, 14-cel strips, `cols=14`) | `Tile:Update` -> `Particle:Update` -> `AnimationClass:Update`: cel +1 every 5 ticks (`SetImage(img, 5)`), alpha -6 per tick, then `WPParticleSetup` relaunches it; count and image by word length (length-1 small, from 6 letters medium, from 12 red) | yes | `AnimationClass:Draw`: additive, and **when `mColor.a < 255`: `SetColorizeImages(true)` + `SetColor(mColor)` with the `Color` table** |
| gem glow (`DrawGlowOverlay`) | tile animations set `mGlowR/G/B/Alpha` | yes | additive, `SetColor(Color(r, g, b, alpha))` (a table) |
| intro/tutorial arrows (`SetPulseValues`) | `AnimationClass` `mPulse`: intensity +-speed per tick between min and max | yes | draw mode `mPulseMode`, `SetColor(i, i, i)` |
| Attack button glow `images/pam/fx_attackbutton.pam` | one 79-frame cycle at 20 fps (3.95 s), label `effect` only (no `effectloop`); frame 0 and frame 78 look alike | ticked while lit | drawn behind the lit button |
| `WP_SPARKLE_SMALL/MEDIUM` altar particles (`BattleEngine.mAltarParticles`) | `UpdateEndChapterState` only | not in a normal battle | end-of-chapter altar, not a word effect |
| `mWPPulseDir`/`mPulseDelta` | `mPulseDelta` is the HealthBar's heart pulse, not the tiles' | | |

**Found and fixed (src/engine/engine.c, battle.inc; tests/fxtest.c):**
1. `Graphics:SetColor` read numbers only. `AnimationClass:Draw`, `DrawGlowOverlay` and `LevelupEffect` call it with the `Color` table `{r, g, b, a}`, which became opaque black, and an additive black draw shows nothing:
   **every fading sparkle (alpha < 255) and every gem glow was invisible**; only the first frame of a particle (alpha 255) drew. Now the table is read (clamped to 0..255).
2. The Attack button's PAM ran once and held its last frame after 3.95 s, so the glow went static. It now repeats while the word is valid (TODO(verify): the original's loop is not confirmed; the file is one seamless cycle) and stands still when it is not.
- Checked and fine: the pulse, the particle cel counter and the fade all advance every tick (they are script code run by `gTileEngine:Update` / `Tile:Update`); the draw natives pass additive mode, colour and alpha to both painters
  (canvas: `blend` with `a * tint / 255`; GPU: `SDL_SetTextureColorMod/AlphaMod`, `SDL_BLENDMODE_ADD`); cels use `cols` from resources.xml.
- Still missing: `Graphics:DrawImageRotated` / `DrawImageMirror` are not registered. `AnimationClass` and `Particle` only call them for rotated particles (not used by the word effects); level-up and the altar will need them.
- **`IMAGE_WP_SPARKLE_LARGE`**: defined nowhere in resources.xml (only `WP_SPARKLE_SMALL`, `WP_SPARKLE_MEDIUM`, `RED_SPARKLE`, `BLUE_SPARKLE`) and no script reads it; our preload list named it by mistake (removed in 2c7fea8).
- **Not compared with the original:** `reference/native/motion` does not exist, so brightness and period have not been measured against the recording. What the scripts give (to compare with `tools/frames.py stats`):
  pulse period for an L-letter word = 2 x 98 / clamp((L-2)/3, 1, 4) ticks = 1.96 s (L = 3..5), 0.98 s (L = 8), 0.49 s (L >= 14); brightness 30..128; sparkle cel period 5 ticks (14 cels = 0.7 s), fade 255 -> 0 in 43 ticks = 0.43 s;
  Attack glow cycle 3.95 s.

## Tile size and spacing by word length (to be measured, not guessed)
The word row's tile shrink is left as it is. Waiting for `reference/native/wordlen/` screenshots (one per length 3..16). Then:
`python3 tools/frames.py tiles reference/native/wordlen/<file>=<N> ... --mark` for each length, which matches the pak's tile art (`tiles/tile_basic`) against the row and writes
`build/frames/tiles_by_length.csv` (tile width, pitch, gap, first x, row centre, match score). Fit a table or formula from that CSV and record it here.

| word length | tile width | pitch | gap | first x | source |
|---|---|---|---|---|---|
| 3..16 | _pending_ | | | | |
