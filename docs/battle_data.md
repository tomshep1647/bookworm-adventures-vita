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
