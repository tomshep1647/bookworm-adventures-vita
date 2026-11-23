# Widescreen battle layout (on file, 2026-11-23)

The owner's chosen mockup is **B10** (build/mockups/mock_B10.png, git-ignored: it is made from the game's art). Parked until the owner comes back to it.
The scripts that made it are in build/mockups/ too (mock11.py builds B10; it imports helpers from mock2.py and needs layer_bg / layer_fgk / layer_fgw,
the battle drawn as separate layers by a temporary `MOCK_LAYERS` switch in eng_battle_draw that is not committed).

## The layout (logical 1059x600, scaled x0.9065 to the Vita's 960x544: no black bars)
- **Top half (y 0..284): untouched art, full width.** HUD: Lex's plate at the left edge, the chapter banner centred, the enemy's plate at the right edge.
  The scene background is widened (the mockup mirrors sea and sand; the real one needs a wider background per battle).
- **Lex and the enemy** stand centred over the treasure panel and the description panel (x ~202 and ~856), not at their 800-wide positions.
- **Lower half (y 284..600):**
  - a thin marble strip (the cream band along the top of the description panel) across the full width at the top (y 284..300) and bottom (y 584..600);
  - between them one closed red curtain (the folds under the description text), full width;
  - **no Scramble / Attack / Menu bar**: the grid, centred (x 405..654), scaled to the band height (about x1.15);
  - four solid columns (the panel pillar drawn 56 wide), one at each screen edge and one against each side of the grid; each with the scroll capital
    under the top strip and the same capital mirrored as the base on the bottom strip;
  - the treasure panel and the description panel, each scaled evenly (about x1.11) and centred between their two columns.

## Open points for the real version
- Scramble and Menu on Vita buttons; the "valid word" cue (the Attack glow) needs a new home; touch areas follow the new layout.
- Columns, panel frames and the curtain drawn as proper art at the new size (the mockup stretches small pieces).
- A wider background per battle (count them first); creatures and their attack paths positioned for 1059 wide.
