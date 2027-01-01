# Game compatibility matrix

This source-based inventory covers the 191 top-level game directories in the
[TinyCircuits-Thumby-Games](https://github.com/TinyCircuits/TinyCircuits-Thumby-Games)
checkout at commit `5e1c52ff246d55da4c63d656c778447bbe7ba2f8`. A status is a
prediction unless a tested path is named in the cell. Out-of-scope entries
listed below are omitted from the matrix and skipped by corpus benchmark scripts
for the affected cores.

## Legend

| Code | Meaning |
| --- | --- |
| V | Verified: a repeatable test covers the named game path. |
| L | Limited: only the named path or API behavior is established; full gameplay is not. |
| T | Theoretical: no successful game-path test; compatibility is predicted from source. |
| B | Blocked: a known requirement prevents the recorded entrypoint or path. |

| Tag | Meaning |
| --- | --- |
| FW | Thumbulator requires its pinned ROM/UF2 and companion staging. |
| U | API, assets and timing have not been reviewed. |
| HW | Direct peripheral access; the model or game-level behavior is incomplete. |
| API / API(x) | Tetracheilostoma machine APIs are incomplete; `x` names the specific limited API(s). |
| Native | The game uses `micropython.native`; Thumbulator runs firmware code, while Tetracheilostoma strips the decorator and uses bytecode without native speed or semantics. |
| Viper | Tetracheilostoma supports bytecode fallback with bounded buffer indexing for some Viper functions. Native Viper and inline assembly remain unsupported. Thumbulator coverage depends on the firmware and modeled hardware path. |
| Thread | `_thread` needs Tetracheilostoma's thread path or Thumbulator core 1; lifecycle and coverage are incomplete. |
| Gray | Grayscale implementation or helper compatibility needs validation. |
| Reset | `machine.reset()` restarts the source; `machine.soft_reset()` ends the current run. |
| Alt | A `.py` entrypoint exists under another name; select that file directly. |
| Input | The game depends on interactive stdin/serial input, which the core does not provide. |
| Assets | Required assets are unavailable or exceed Tetracheilostoma staging limits. |
| C | The no-input corpus run stopped on the named error or exit. |
| FontFallback | Tetracheilostoma stages a built-in `/lib/font3x5.bin`; the game's use of it still needs a runtime test. |
| No game trace | No game-level runtime path has been verified. |

Cells use a status code followed by relevant tags or a tested path. A
semicolon separates a corpus result from prior evidence. `U` includes the
absence of a runtime test; `No game trace` distinguishes source/API evidence
from an exercised game path.

`C` entries record the first error in a no-input run. The CPU corpus used
an AArch64 Linux Release build at `90cae02` and the game checkout above.
The completed run covered 193 directories, including four without a unique
entry point.
Each run allows 300 warmup and 1,200 measured frontend frames. A completed run
does not establish that a game reached its title or that gameplay works, so
completion alone does not raise a compatibility status. Save API failures from
that run have since been addressed; affected games remain unverified unless
a newer test is noted below. The newer save API runs used 30 warmup and
120 measured frontend frames on the host. The Simon, MazeSpeedRun and Micro2048 follow-ups
used 180 warmup and 300 measured frontend frames. The nested-asset and
relative-font follow-ups used 60 warmup and 120 measured frontend frames.
The vpoker save check also supplied input and reloaded its configuration.
The short-bitmap follow-ups used 180 warmup and 300 measured frontend frames.
The hardware, MineSweep and SSD1306 follow-ups used 60 warmup and 120 measured frames.
In a separate 30-warmup/240-measured-frame CPU sample, Battery stopped in
Thumbulator with machine status 3 on core 0, CPU 5, at PC `0x10025f86` and
address `0x4004c000` after 27 measured frames. BatteryPet and BlackThumb
stopped with the same status and location after 109 and 51 measured frames,
respectively. Tetracheilostoma completed these samples. This run used zero
input and did not check whether a game reached a title screen.
A Tetracheilostoma-only sample used the same frame counts across 189 corpus
directories: 183 completed; DemoRT stopped on an incompatible `.mpy`
architecture with the default hidden-emulator setting, DiscDungeon raised
`ValueError: invalid font dimensions` during warmup, three directories had no
unique entrypoint, and ThumbCommander was out of scope. Completion does not
verify a title screen.
A DiscDungeon follow-up now accepts its zero-byte custom font and completes
30 warmup plus 240 measured frames in Tetracheilostoma. With zero input, its
source waits at the initial control prompt, so the menu/title path remains
unverified. A separate input-driven run pressed A to clear that prompt and
captured the title/menu screen. The upstream asset history confirms the font
file was empty from its introduction; the default `Empty Custom Font Fallback`
option now supplies the canonical 3x5 glyphs at runtime. Interactive gameplay
was verified. See [SOURCES.md](SOURCES.md) for the repository and commit
references.

| Game | Thumbulator | Tetracheilostoma |
| --- | --- | --- |
| 1nvader | L · title/start/sprites tested; full game and timing open | L · startup/sprites/title/input tested |
| 2pddl42ppl | T · FW | T · U |
| 3D_Cube | T · FW | T · U |
| 3D_MAZE | T · FW | T · U |
| 3GruboliMiloMove | T · FW | T · U |
| 4Connect | T · FW | T · U |
| 8bdungeon | T · FW | T · U |
| Affirmations | L · HW, no game trace | L · Reset |
| AlienInvasion | T · FW | L · save API, no-input run |
| Annelid | T · FW | T · U |
| AppleTree | T · FW | T · U |
| asteroids | T · FW | T · U |
| AstroJumper | T · FW | T · U |
| AstroSpace | T · FW | T · U |
| BadApple | L · Viper, HW, no game trace | V · full A/V playback and menu resume on RG Cube XX |
| Battery | L · HW, no game trace; C · machine status 3, CPU 5 at PC `0x10025f86`, address `0x4004c000` after 27 measured frames | L · API |
| BatteryPet | L · HW, no game trace; C · machine status 3, CPU 5 at PC `0x10025f86`, address `0x4004c000` after 109 measured frames | T · API |
| BerryCatch | T · FW | T · U |
| BlackThumb | L · HW, no game trace; C · machine status 3, CPU 5 at PC `0x10025f86`, address `0x4004c000` after 51 measured frames | L · API |
| Bouncer | L · HW, no game trace | L · Reset |
| Bowling Days | T · FW | L · save API, no-input run |
| Brickd | T · FW | T · U |
| Bugdivers | T · FW | L · short bitmap, no-input run |
| BurnsBrickBreaker | T · FW | T · U |
| BurnsCharade | T · FW | T · U |
| ByteBlast | T · FW | T · U |
| CalcPy | T · FW | T · U |
| Canvas | L · Native, Viper, no game trace | L · button pin, no-input run; Viper, Native |
| ChaosGame | T · FW | T · U |
| chunkIntercept | T · FW | T · U |
| CircleGame | T · FW | T · U |
| Clucker | T · FW | T · U |
| Coinflip | T · FW | L · asset/sprite test |
| CosmicSurvivor | T · FW | T · U |
| Crawler | T · FW | T · U |
| Dance! | T · FW | T · U |
| DarkEscape | T · FW | T · Reset |
| DemoRT | L · Native, HW, no game trace | L · with `Mask emulator module` set to `Disabled`, uses bundled Python fallback; ARM-native `thumbyrt.mpy` remains out of scope |
| DiceRoll | L · HW, no game trace | L · Reset |
| DiscDungeon | T · FW | V · title/menu and gameplay tested interactively; default empty-font fallback enabled |
| DonutClicker | T · FW | T · U |
| DrCDice | L · HW, no game trace | L · Reset |
| DVD-Corner-Remix | T · FW | L · short bitmap, no-input run |
| EscapeRoom | T · FW | L · Thread |
| EscapeRoom2 | T · FW | L · hardware reset, no-input run |
| Fifteen | L · title/grid/audio tested; full game open | L · title/grid move tested |
| Fireplace | L · Native, Viper, Gray, HW, no game trace | L · grayscale input, no-input run; Viper, Thread, Native |
| FishPond | T · FW | T · U |
| Flashlight | T · FW | T · U |
| FlightSim | T · FW | T · U |
| Float | L · HW, no game trace | L · short bitmap, no-input run; Reset |
| Floppy | L · HW, no game trace | L · API |
| Flucht | L · HW, no game trace | L · API |
| Foxgine | L · Native, Viper, Gray, HW, no game trace | L · Viper, Thread, Native, API, Gray |
| GameOfLife | T · FW | L · framebuf, no-input run |
| GardenGnomes | T · FW | T · U |
| GeometryDash | L · HW, no game trace | T · API |
| Gravity | L · HW, no game trace | T · API |
| Grubol1Kapor3D | T · FW | T · U |
| Grubol4KeyboardTraveller | T · FW | T · U |
| Grubol5LessThan3 | T · FW | T · U |
| Grubol7PieRog | T · FW | T · U |
| Grubole2BaldChapSimulator | T · FW | T · U |
| GuiguitteTribute | T · FW | T · U |
| HelicopterRun | L · HW, no game trace | L · Reset |
| HIT and BLOW | T · FW | T · U |
| HollowSeeker | T · FW | L · font API, no-input run |
| JetpackFrog | T · FW | T · U |
| Journey3Dg | L · 7,000-frame A/V run; visual review pending | V · 600-frame A/V run; grayscale and PWM audio |
| Keyboard | T · FW | T · U |
| Kombine | T · FW | T · U |
| Langton | T · FW | L · framebuf, no-input run |
| LCDGallery | T · FW | T · U |
| LetterSetter | L · HW, no game trace | L · Reset |
| LyteBykes | L · Native, Viper, Gray, HW, no game trace | L · Viper, Thread, Native, API, Gray |
| Magic8Ball | T · FW | L · runtime test |
| MagicEightBall | T · FW | T · U |
| MaidDash2 | T · FW | T · U |
| Mandelbrot | L · Viper, no game trace | L · Viper |
| MazeSpeedRun | T · FW | L · button keys, no-input run |
| MelodyMaker | T · FW | T · U |
| MemoryMatch | T · FW | T · U |
| Micro2048 | T · FW | L · font API, no-input run |
| MicroGolf | T · FW | T · U |
| MicroGradient | T · FW | T · U |
| MicroMeows | T · FW | T · U |
| MicroSquareRootCalc | T · FW | T · U |
| MicroTank | T · FW | T · U |
| MidiPlayer | L · Native, HW, no game trace | L · C, early exit; Native, API(freq,Timer) |
| MineSweep | L · Native, Viper, Gray, HW, no game trace | L · grayscale startup, no-input run; Viper, Thread, Native, Gray |
| MongusEggs | L · HW, no game trace | L · Reset |
| MULE | T · FW | T · U |
| Neko | T · FW | T · U |
| ObliqueStrategies | T · FW | T · U |
| OBS | T · FW | T · U |
| Orion_Trail_Beta | T · FW | T · U |
| OutThumb | T · FW | T · U |
| PicoBomb! | T · FW | T · U |
| PicoInvaders | L · HW, no game trace | L · API(freq) |
| PicoPac | L · HW, no game trace | T · API(freq) |
| PogoPicross | T · FW | T · U |
| pokeclicker | T · FW | T · U |
| PSdemo | L · Native, Viper, HW, no game trace | L · synth and oscilloscope headless; Viper, Thread, Native, fidelity open |
| QuickQuest | L · HW, no game trace | L · API |
| RexyRunner | T · FW | T · U |
| RocketCup | L · Native, Viper, Gray, HW, no game trace | L · 180-frame startup; Viper, Thread, Native, API, Gray, link untested |
| RockPaperScissors | T · FW | T · U |
| SaurRun | L · HW, no game trace | T · API |
| Silicon8 | L · Native, Viper, HW, no game trace | L · framebuf, no-input run; Viper, Native, API(Timer) |
| Simon | T · FW | L · button keys, no-input run |
| Simple-Cookie-Clicker | L · HW, no game trace | L · API(freq) |
| SlapAGnome | T · FW | T · U |
| SlotMachine | T · FW | T · U |
| Snake | T · FW | T · U |
| SnekePal | L · Native, Viper, Gray, HW, no game trace | L · Viper, Thread, Native, API, Gray |
| SongOfMorus | L · Viper, no game trace | V · interactive gameplay; Viper, timing [1] |
| SortingAlgorithms | T · FW | T · U |
| SpaceDebris | L · Viper, HW, no game trace | T · Viper, API |
| SpaceEvader | T · FW | T · U |
| SpaceHunters | L · HW, no game trace | T · Reset |
| Stacker | L · Native, HW, no game trace | L · Native, API |
| StickmanMini | T · FW | T · U |
| Suits | L · HW, no game trace | L · API |
| SwordPlay | L · Native, no game trace | L · hardware pins, no-input run; Native |
| TarGoal | T · FW | T · U |
| Tennis | T · FW | T · U |
| TENNIS de DATE | T · FW | T · U |
| TestCupymini | T · FW | T · U |
| th-umb | L · Native, Viper, Gray, HW, no game trace | L · Viper, Thread, Native, API, Gray |
| Thario | L · Gray, HW, no game trace | L · SSD1306 import, no-input run; API(freq), Reset, Gray |
| Thasteroids | T · FW | T · U |
| Thelda | T · FW | T · U |
| TheTowers | T · FW | L · relative font, no-input run |
| Thexecutor | L · menu and audio headless with parent-directory option; Alt, Viper, Thread, audio fidelity open | L · title/input/audio headless; Alt, Viper, Thread, audio fidelity open |
| ThimZardly | T · FW | T · U |
| Thlap | T · FW | T · U |
| Thoom | L · Native, Viper, no game trace | L · Viper, Native |
| Thumbdoku | L · grayscale path tested; full game open | L · grayscale test; save API, no-input run |
| ThumBird | T · FW | T · U |
| Thumbius | T · FW | T · U |
| ThumbMat | T · FW | T · U |
| Thumbs Run | T · FW | T · U |
| Thumbthello | T · FW | T · U |
| Thumby Surf | T · FW | T · U |
| thumby_smash | T · FW | T · U |
| ThumbyAI | T · FW | T · U |
| ThumbyBasic | T · FW | T · U |
| ThumbyCommand | T · FW | L · RNG seed, no-input run |
| Thumgeon | L · HW, no game trace | L · RNG seed, no-input run; API |
| TicTac | T · FW | T · U |
| TimePlanner | T · FW | T · FontFallback |
| Tiny_Monster_Trainer | L · 180-frame no-input run, no game trace; HW | L · character creation, save and wilderness movement; Reset, Link Battle unsupported |
| TinyBlocks | L · title/score/game-over/restart tested; broad game open | L · libretro frame test |
| TinyBuzzer | T · Alt | T · Alt |
| TinyCalc | T · FW | L · runtime test |
| TinyCity | T · FW | T · U |
| TinyEdit | T · FW | L · inversion, no-input run |
| TinyFreddy | L · 180-frame no-input run, no game trace; Native, HW | L · title/audio headless, office probe; Native, audio fidelity open |
| TinyFrog | T · FW | T · U |
| TinyGolf | L · Native, Viper, Gray, HW, no game trace | L · gameplay headless with marker masked and exposed; graphics setting saved and reloaded; Viper, Native, Gray, visual fidelity open |
| TinyHeli | L · HW, no game trace | L · API |
| tinymem | T · FW | T · U |
| Tinymine | T · FW | L · title, first level and save headless; Thread, visual fidelity open |
| Tinynvaders | T · FW | T · U |
| TinyRogue | L · HW, no game trace | L · API |
| TinySkylines | L · HW, no game trace | L · API(freq) |
| TinySort | T · FW | T · U |
| TinyTimbers | T · FW | T · U |
| TinyTimer | T · FW | T · U |
| TinyTraffic | T · FW | T · U |
| TinyTunes | T · FW | T · U |
| TopThumb | T · FW | T · U |
| TreeTasker | L · Native, Viper, Gray, HW, no game trace | L · Viper, Thread, Native, API, Gray |
| Umby&Glow | L · Native, Viper, HW, no game trace | L · menu and gameplay loop headless; Viper arithmetic fidelity unverified, Thread, Native |
| VirtualPet | L · HW, no game trace | L · API |
| vpoker | T · FW | L · font and save reload |
| WallRacer | T · FW | L · framebuf, no-input run |
| WhackASnake | T · FW | T · U |
| WhiteBlack | T · FW | T · U |
| Wolfram | T · FW | L · framebuf, no-input run |
| Wordly | T · FW | T · U |
| WORIDII | T · FW | T · U |
| XirbysDreamland | L · HW, no game trace | L · intro and title scroll on RG Cube XX |
| yatzy | T · FW | T · U |
| YurisGame | T · FW | T · U |
| Zig | T · FW | L · save API, no-input run |

[1] SongOfMorus: Re-investigate frame rate and timing during interactive play;
the previously observed approximately 52 FPS was not reproduced in the
recorded pacing probes. See [PERFORMANCE.md](PERFORMANCE.md#songofmorus-pacing-investigation).

## Intentionally out of scope

| Game/file | Reason |
| --- | --- |
| A_Reboot | Attempts to forcibly reboot the physical Thumby; excluded from compatibility tracking and corpus benchmarks. |
| OSMods | Installs a replacement firmware menu. Tetracheilostoma does not run the firmware menu, and Thumbulator's `.py` content workflow bypasses it. A UF2 image with OSMods installed may work in Thumbulator, but that path is not verified. Excluded from corpus benchmarks. |
| ThumbCommander (Tetracheilostoma) | Its required ARMv6-M native `.mpy` modules are outside the source-execution core's scope. Thumbulator remains unresolved: a 180-frame no-input run completed, but no title or gameplay path was established. Thumbulator corpus benchmarks may still include it. |
| ThumbWeb | Requires interactive stdin/serial input, which neither core provides. Excluded from both cores' corpus benchmarks. |
| TinySh | A device-oriented command shell and filesystem utility; excluded from both cores' compatibility tracking and corpus benchmarks. |
