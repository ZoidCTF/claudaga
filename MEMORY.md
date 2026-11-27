# Claudaga — project state

Updated 2026-11-27. Newest state first; trim entries that stop mattering.

## Where things stand

- **v1.0.2 released, repo public**, zlib licence (Zoid Kirsch and contributors;
  Vincent Janelle contributed the GitHub Actions workflows). Audio is CC0 with
  assets/audio/CREDITS.txt. All regression checks green; no TODOs in the tree.
- Gameplay is considered tuned and fair by Zoid, ordinary stages included.
  No gameplay work is open.
- **A top ten with eight-character names since 2026-11-27** (src/hiscore.*):
  names are entered on the results screen by keyboard or controller, and the
  table has its own screen (menu, attract cycle, and after a game that
  placed). Committed locally, not released. `--scoretest` covers the file
  and the entry; `--nametest` drives the key, pad and menu routing through
  the real event loop. The attract turn and the table shown after a game
  have no headless test.
- **Tunables are runtime since 2026-11-18**: 86 values live in
  src/tuning.def, overridden by a hot-reloaded tuning.cfg.

## Open items

1. Binaries are unsigned; SmartScreen warns on the installer. Accepted — README
   tells people to click through. Revisit only if distribution widens.

## Decisions and why (the ones that constrain future work)

- **No ordinary-stage difficulty pass** (Zoid, 2026-11-27): the play is fine
  and the ramp flattening at stage 16 is accepted — this is not a cabinet
  trying to end the game for another coin. Do not reopen it unprompted. If it
  ever is: the diver cap is never reached, burst length is the live knob, and
  worst-of metrics need `--seed 0..7`.
- **One score table for the process, not one per seat.** Each seat kept its
  own copy of the best score, and the second to finish wrote a stale one over
  the first's. A score goes in unsigned at game over and is signed
  afterwards, so leaving mid-name keeps it; entries are signed by id, never
  by place, because the next score in moves them. Headless, --at, --autofire
  and --observe runs read the table but never write it. Name entry ignores
  input for NAME_LOCKOUT ticks because confirm is a fire button. The file is
  score and name on alternating lines, which is what makes the two older
  formats (one score; one score and a name) load as a one-entry table.

- **Fairness is rule-driven, not tuned.** Missiles guarantee 28 ticks of
  warning (time, not height — 44px sounded safe and was a reaction-time trap).
  Attacks may cross the fighter's row but never sideways faster than the
  fighter moves (AIM_SLOPE; relaxing to 2x bought ~1 convoy tick in 15, so it
  stays at 1.0). Entry paths never enter at the fighter's altitude.
- **Bonus rounds:** two groups at a time with a pause between pairs (arcade
  rule); rounds 2-4 use column-shaped lanes E/F, translated not mirrored, so
  where to stand must be learnt (round 1 stays beatable from the middle — it
  teaches the format); no lane enters from a side edge (lane C entered from a
  side edge at fighter height and was removed for it, along with unused D);
  flyers arrive no faster than the gun cycles (CHAL_MIN_GAP = FIRE_COOLDOWN).
- **Music** (bonus.wav) is a 22.86s cut of CC0 "Venus" so no round loops it;
  tools/make_bonus_music.py is the recipe — the source is a 5MB download not
  worth committing, and not writing the recipe down cost two re-downloads.
- **Icon** is rendered from SHP_FIGHTER by the game itself (`--icon`); the .ico
  is committed because the exe cannot link an icon that does not exist yet.
- **Music is stage state, not a start-of-stage event** (game_stage_music) —
  three routes reached a stage without starting one and arrived silent.
- **package.bat verifies its staged files** before zipping — it once shipped a
  zip with no exe and said OK (failed copies do not stop a batch file).
- **Comments trimmed twice** to "what the code cannot say, once" (910 -> ~700
  lines). Do not let histories creep back in; they belong in commit messages.

## Bugs whose shape may recur (worth recognising)

- **State handed a position it was not at:** the fly-in warp family — stale
  lane_dx after a bonus round, joins starting at the path end instead of the
  enemy, sway applied in one space but not the other. Detector: sharpest
  change of speed in --stats.
- **A schedule that outruns a capability:** bonus flyers every 9 ticks vs a
  12-tick gun. Totals looked fine; moment-to-moment was impossible. Check
  rates against each other, not budgets.
- **Aliasing:** challenge stages every 4th stage vs 4 entry sets meant one set
  never played. Anything cycled by stage number wants a co-prime check.
- **Metrics measuring the wrong thing:** off-screen convoys, crossings read as
  convoys, a "jump" that was legitimate escort geometry, a harness that muted
  audio being asked if music played. Validate the detector against the bug.
- **Scripted-edit debris:** a repair script once wrote `' + BS + '` into a C
  string (survived because that error path never printed). After bulk edits,
  grep for leaked artifacts.

## Harness quick reference

`--stage N` start there (bonus = 3,7,11,15,...) · `--dual` paired fighter ·
`--seed N` shift the wave RNG · `--stats N` run headless N ticks and report ·
`--chaltrack` dump bonus flyer positions per tick · `--icon out.ico` ·
`--players 2` · `--observe` invulnerable · `--trace` state transitions ·
`--scoretest` · `--nametest` · `--naming` the name-entry screen ·
`--scores` the table · `--scorefile F` use another score file ·
`--tuning F` / `--no-tuning` / `--write-tuning F` (runtime tunables, see
src/tuning.def; a stray tuning.cfg in the cwd changes every run, and the run
says so on its first lines).
Scratch analysis scripts (solve/budget/measure) were session-local and are
gone; the committed tool is tools/make_bonus_music.py. Rebuild analysis from
--chaltrack dumps if needed.
