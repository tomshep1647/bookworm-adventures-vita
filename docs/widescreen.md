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

## The scene backgrounds, widened (2026-11-24, the owner: "slightly stretched", the original backgrounds only, the 4x4 grid stays)
- **What a scene is:** each chapter's arena scene is a sky image (SetupStage in scripts/books/BookN: one per chapter, ids in properties/BookN.xml)
  under a midground and a foreground .pam (MG<b>-<c>.pam, FG<b>-<c>.pam, 800x285, played from "stage<n>"); the Arena uses Sunny_sky + MG/FG_Stadium.
  30 chapters + the Arena = 31 scenes.
- **Why not show more of the strip:** the arena is a strip that scrolls left by gAppWidth (800) at a stage change, with the next stage's scene added
  at x 800 (Arena.luc StartPanning, UpdateScrolling). A 1059-wide view would show the next scene early (or nothing); the scene itself must widen.
- **Method chosen: plain stretch, k = 1059/800 = 1.324**, applied at draw time (no new art files): the sky image drawn k wider, and every .pam part
  through `pam_draw_widened` / `pam_anim_draw_widened` (src/anim/pam.c), which moves each part's centre to k * x and scales its width by k.
  The alternative, "spread" (positions by k, small props only slightly stretched: PamWiden.prop_s / wide_px), was tried and rejected: scenes built
  from repeated pieces (the ship's rail and deck in Book 1 ch. 3, the Arena's sand) split into blocks with gaps. The plain stretch joins everything,
  and at 1.32 trees, statues and buildings still read naturally (checked on all 31: `make widebg` -> build/widebg_out/<scene>.png with
  original / plain / spread bands, and sheet_plain.png, all 31 stretched; git-ignored, made from the game's art).
- **Not done yet (with the widescreen layout itself, T52):** the battle drawing the arena through the widened calls, gAppWidth-based clips
  (Arena.Draw clips to 0..gAppWidth and caches the foreground at 800: gArenaFGCachedImg), the scroll distance at a stage change, and where Lex and
  the enemy stand. Creatures are not stretched.

## Open points for the real version
- Scramble and Menu on Vita buttons; the "valid word" cue (the Attack glow) needs a new home; touch areas follow the new layout.
- Columns, panel frames and the curtain drawn as proper art at the new size (the mockup stretches small pieces).
- A wider background per battle (count them first); creatures and their attack paths positioned for 1059 wide.
