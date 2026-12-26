# Theoretical Thumby game compatibility

This table inventories the 191 top-level game directories in the
[TinyCircuits-Thumby-Games](https://github.com/TinyCircuits/TinyCircuits-Thumby-Games)
checkout at commit `5e1c52ff246d55da4c63d656c778447bbe7ba2f8`. It is a
compatibility prediction, not a claim that every row has been executed.

## Status legend

- **Verified**: a repeatable repository or local compatibility test exercises
  the game or a substantial game path.
- **Limited**: part of the game or a known API path has evidence, but full
  gameplay, timing, input, assets or reset behavior is not established.
- **Theoretical**: source inspection found no known core-specific blocker, but
  there is no runtime test.
- **Blocked**: a known repository or emulator boundary prevents the recorded
  entrypoint or API path from running.

These labels should be reread after implementation changes. Common blockers
are recorded in the cells: pinned boot-ROM/UF2 requirements and incomplete
hardware emulation for Thumbulator; unavailable machine APIs, Viper/assembly,
native semantics, companion staging, worker shutdown and save-state limits
for Tetracheilostoma.

| Game | Thumbulator | Tetracheilostoma |
| --- | --- | --- |
| 1nvader | Limited — title/start and sprite path verified; full gameplay and timing unverified | Limited — startup, sprite/title and input path has a runtime test |
| 2pddl42ppl | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| 3D_Cube | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| 3D_MAZE | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| 3GruboliMiloMove | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| 4Connect | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| 8bdungeon | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| A_Reboot | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Affirmations | Limited — direct machine/peripheral access; no game-level verification | Limited — machine.reset restarts the source; soft_reset ends the run |
| AlienInvasion | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Annelid | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| AppleTree | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| asteroids | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| AstroJumper | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| AstroSpace | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| BadApple | Limited — Viper/native-code semantics, direct machine/peripheral access; no game-level verification | Limited — Viper/assembly semantics are not production-supported; experimental `_thread`; shutdown/worker behavior incomplete; direct machine API coverage is incomplete |
| Battery | Limited — direct machine/peripheral access; no game-level verification | Limited — direct machine API coverage is incomplete |
| BatteryPet | Limited — direct machine/peripheral access; no game-level verification | Limited — direct machine API coverage is incomplete |
| BerryCatch | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| BlackThumb | Limited — direct machine/peripheral access; no game-level verification | Limited — direct machine API coverage is incomplete |
| Bouncer | Limited — direct machine/peripheral access; no game-level verification | Limited — machine.reset restarts the source; soft_reset ends the run |
| Bowling Days | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Brickd | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Bugdivers | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| BurnsBrickBreaker | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| BurnsCharade | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| ByteBlast | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| CalcPy | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Canvas | Limited — native decorator execution, Viper/native-code semantics; no game-level verification | Limited — Viper/assembly semantics are not production-supported; native functions run as bytecode; native semantics/speed are absent |
| ChaosGame | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| chunkIntercept | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| CircleGame | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Clucker | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Coinflip | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Limited — asset/sprite test |
| CosmicSurvivor | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Crawler | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Dance! | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| DarkEscape | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Limited — machine.reset restarts the source; soft_reset ends the run |
| DemoRT | Limited — native decorator execution, direct machine/peripheral access; no game-level verification | Limited — native functions run as bytecode; native semantics/speed are absent; unsupported machine APIs: machine.freq() |
| DiceRoll | Limited — direct machine/peripheral access; no game-level verification | Limited — machine.reset restarts the source; soft_reset ends the run |
| DiscDungeon | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| DonutClicker | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| DrCDice | Limited — direct machine/peripheral access; no game-level verification | Limited — machine.reset restarts the source; soft_reset ends the run |
| DVD-Corner-Remix | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| EscapeRoom | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Limited — experimental `_thread`; shutdown/worker behavior incomplete |
| EscapeRoom2 | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Fifteen | Limited — title/grid movement and audio verified; full gameplay unverified | Limited — title/grid move test |
| Fireplace | Limited — native decorator execution, Viper/native-code semantics, grayscale implementation, direct machine/peripheral access; no game-level verification | Limited — Viper/assembly semantics are not production-supported; experimental `_thread`; shutdown/worker behavior incomplete; native functions run as bytecode; native semantics/speed are absent; direct machine API coverage is incomplete; grayscale/helper compatibility requires validation |
| FishPond | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Flashlight | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| FlightSim | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Float | Limited — direct machine/peripheral access; no game-level verification | Limited — machine.reset restarts the source; soft_reset ends the run |
| Floppy | Limited — direct machine/peripheral access; no game-level verification | Limited — direct machine API coverage is incomplete |
| Flucht | Limited — direct machine/peripheral access; no game-level verification | Limited — direct machine API coverage is incomplete |
| Foxgine | Limited — native decorator execution, Viper/native-code semantics, grayscale implementation, direct machine/peripheral access; no game-level verification | Limited — Viper/assembly semantics are not production-supported; experimental `_thread`; shutdown/worker behavior incomplete; native functions run as bytecode; native semantics/speed are absent; direct machine API coverage is incomplete; grayscale/helper compatibility requires validation |
| GameOfLife | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| GardenGnomes | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| GeometryDash | Limited — direct machine/peripheral access; no game-level verification | Limited — direct machine API coverage is incomplete |
| Gravity | Limited — direct machine/peripheral access; no game-level verification | Limited — direct machine API coverage is incomplete |
| Grubol1Kapor3D | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Grubol4KeyboardTraveller | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Grubol5LessThan3 | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Grubol7PieRog | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Grubole2BaldChapSimulator | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| GuiguitteTribute | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| HelicopterRun | Limited — direct machine/peripheral access; no game-level verification | Limited — machine.reset restarts the source; soft_reset ends the run |
| HIT and BLOW | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| HollowSeeker | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| JetpackFrog | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Journey3Dg | Limited — native decorator execution, Viper/native-code semantics, grayscale implementation, direct machine/peripheral access; no game-level verification | Limited — Viper/assembly semantics are not production-supported; experimental `_thread`; shutdown/worker behavior incomplete; native functions run as bytecode; native semantics/speed are absent; direct machine API coverage is incomplete; grayscale/helper compatibility requires validation |
| Keyboard | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Kombine | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Langton | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Limited — exploratory launch |
| LCDGallery | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| LetterSetter | Limited — direct machine/peripheral access; no game-level verification | Limited — machine.reset restarts the source; soft_reset ends the run |
| LyteBykes | Limited — native decorator execution, Viper/native-code semantics, grayscale implementation, direct machine/peripheral access; no game-level verification | Limited — Viper/assembly semantics are not production-supported; experimental `_thread`; shutdown/worker behavior incomplete; native functions run as bytecode; native semantics/speed are absent; direct machine API coverage is incomplete; grayscale/helper compatibility requires validation |
| Magic8Ball | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Limited — runtime test |
| MagicEightBall | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| MaidDash2 | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Mandelbrot | Limited — Viper/native-code semantics; no game-level verification | Limited — Viper/assembly semantics are not production-supported |
| MazeSpeedRun | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| MelodyMaker | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| MemoryMatch | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Micro2048 | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| MicroGolf | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| MicroGradient | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| MicroMeows | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| MicroSquareRootCalc | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| MicroTank | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| MidiPlayer | Limited — native decorator execution, direct machine/peripheral access; no game-level verification | Limited — native functions run as bytecode; native semantics/speed are absent; unsupported machine APIs: machine.freq(), machine.Timer() |
| MineSweep | Limited — native decorator execution, Viper/native-code semantics, grayscale implementation, direct machine/peripheral access; no game-level verification | Limited — Viper/assembly semantics are not production-supported; experimental `_thread`; shutdown/worker behavior incomplete; native functions run as bytecode; native semantics/speed are absent; direct machine API coverage is incomplete; grayscale/helper compatibility requires validation |
| MongusEggs | Limited — direct machine/peripheral access; no game-level verification | Limited — machine.reset restarts the source; soft_reset ends the run |
| MULE | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Neko | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| ObliqueStrategies | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| OBS | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Orion_Trail_Beta | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| OSMods | Limited — direct machine/peripheral access; no game-level verification | Limited — direct machine API coverage is incomplete |
| OutThumb | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| PicoBomb! | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| PicoInvaders | Limited — direct machine/peripheral access; no game-level verification | Limited — unsupported machine APIs: machine.freq() |
| PicoPac | Limited — direct machine/peripheral access; no game-level verification | Limited — unsupported machine APIs: machine.freq() |
| PogoPicross | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| pokeclicker | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| PSdemo | Limited — native decorator execution, Viper/native-code semantics, direct machine/peripheral access; no game-level verification | Limited — Viper/assembly semantics are not production-supported; experimental `_thread`; shutdown/worker behavior incomplete; native functions run as bytecode; native semantics/speed are absent; unsupported machine APIs: machine.freq(), machine.Timer() |
| QuickQuest | Limited — direct machine/peripheral access; no game-level verification | Limited — direct machine API coverage is incomplete |
| RexyRunner | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| RocketCup | Limited — native decorator execution, Viper/native-code semantics, grayscale implementation, direct machine/peripheral access; no game-level verification | Limited — Viper/assembly semantics are not production-supported; experimental `_thread`; shutdown/worker behavior incomplete; native functions run as bytecode; native semantics/speed are absent; direct machine API coverage is incomplete; grayscale/helper compatibility requires validation |
| RockPaperScissors | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| SaurRun | Limited — direct machine/peripheral access; no game-level verification | Limited — direct machine API coverage is incomplete |
| Silicon8 | Limited — native decorator execution, Viper/native-code semantics, direct machine/peripheral access; no game-level verification | Limited — Viper/assembly semantics are not production-supported; native functions run as bytecode; native semantics/speed are absent; unsupported machine APIs: machine.Timer() |
| Simon | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Simple-Cookie-Clicker | Limited — direct machine/peripheral access; no game-level verification | Limited — unsupported machine APIs: machine.freq() |
| SlapAGnome | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| SlotMachine | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Snake | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| SnekePal | Limited — native decorator execution, Viper/native-code semantics, grayscale implementation, direct machine/peripheral access; no game-level verification | Limited — Viper/assembly semantics are not production-supported; experimental `_thread`; shutdown/worker behavior incomplete; native functions run as bytecode; native semantics/speed are absent; direct machine API coverage is incomplete; grayscale/helper compatibility requires validation |
| SongOfMorus | Limited — Viper/native-code semantics; no game-level verification | Limited — Viper/assembly semantics are not production-supported |
| SortingAlgorithms | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| SpaceDebris | Limited — Viper/native-code semantics, direct machine/peripheral access; no game-level verification | Limited — Viper/assembly semantics are not production-supported; direct machine API coverage is incomplete |
| SpaceEvader | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| SpaceHunters | Limited — direct machine/peripheral access; no game-level verification | Limited — machine.reset restarts the source; soft_reset ends the run |
| Stacker | Limited — native decorator execution, direct machine/peripheral access; no game-level verification | Limited — native functions run as bytecode; native semantics/speed are absent; direct machine API coverage is incomplete |
| StickmanMini | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Suits | Limited — direct machine/peripheral access; no game-level verification | Limited — direct machine API coverage is incomplete |
| SwordPlay | Limited — native decorator execution; no game-level verification | Limited — native functions run as bytecode; native semantics/speed are absent |
| TarGoal | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Tennis | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| TENNIS de DATE | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| TestCupymini | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| th-umb | Limited — native decorator execution, Viper/native-code semantics, grayscale implementation, direct machine/peripheral access; no game-level verification | Limited — Viper/assembly semantics are not production-supported; experimental `_thread`; shutdown/worker behavior incomplete; native functions run as bytecode; native semantics/speed are absent; direct machine API coverage is incomplete; grayscale/helper compatibility requires validation |
| Thario | Limited — grayscale implementation, direct machine/peripheral access; no game-level verification | Limited — machine.freq() changes are restricted; machine.reset restarts the source; soft_reset ends the run; grayscale/helper compatibility requires validation |
| Thasteroids | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Thelda | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| TheTowers | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Thexecutor | Blocked — no canonical `<name>.py` entrypoint | Blocked — no canonical `<name>.py` entrypoint |
| ThimZardly | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Thlap | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Thoom | Limited — native decorator execution, Viper/native-code semantics; no game-level verification | Limited — Viper/assembly semantics are not production-supported; native functions run as bytecode; native semantics/speed are absent |
| ThumbCommander | Limited — native decorator execution, direct machine/peripheral access; no game-level verification | Limited — native functions run as bytecode; native semantics/speed are absent; direct machine API coverage is incomplete |
| Thumbdoku | Limited — experimental grayscale path verified; full gameplay unverified | Limited — grayscale runtime test |
| ThumBird | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Thumbius | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| ThumbMat | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Thumbs Run | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Thumbthello | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| ThumbWeb | Blocked — no canonical `<name>.py` entrypoint | Blocked — no canonical `<name>.py` entrypoint |
| Thumby Surf | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| thumby_smash | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| ThumbyAI | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| ThumbyBasic | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| ThumbyCommand | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Thumgeon | Limited — direct machine/peripheral access; no game-level verification | Limited — direct machine API coverage is incomplete |
| TicTac | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| TimePlanner | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Blocked — local launch stopped at unavailable `/lib/font3x5.bin` |
| Tiny_Monster_Trainer | Limited — direct machine/peripheral access; no game-level verification | Limited — machine.reset restarts the source; soft_reset ends the run |
| TinyBlocks | Limited — title, score HUD, game-over and restart path verified; broad gameplay unverified | Limited — libretro integration/frame test |
| TinyBuzzer | Blocked — no canonical `<name>.py` entrypoint | Blocked — no canonical `<name>.py` entrypoint |
| TinyCalc | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Limited — runtime test |
| TinyCity | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| TinyEdit | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| TinyFreddy | Limited — native decorator execution, direct machine/peripheral access; no game-level verification | Limited — native functions run as bytecode; native semantics/speed are absent; unsupported machine APIs: machine.freq(), machine.Timer() |
| TinyFrog | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| TinyGolf | Limited — native decorator execution, Viper/native-code semantics, grayscale implementation, direct machine/peripheral access; no game-level verification | Limited — Viper/assembly semantics are not production-supported; experimental `_thread`; shutdown/worker behavior incomplete; native functions run as bytecode; native semantics/speed are absent; direct machine API coverage is incomplete; grayscale/helper compatibility requires validation |
| TinyHeli | Limited — direct machine/peripheral access; no game-level verification | Limited — direct machine API coverage is incomplete |
| tinymem | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Tinymine | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Limited — experimental `_thread`; shutdown/worker behavior incomplete |
| Tinynvaders | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| TinyRogue | Limited — direct machine/peripheral access; no game-level verification | Limited — direct machine API coverage is incomplete |
| TinySh | Limited — direct machine/peripheral access; no game-level verification | Limited — machine.unique_id() is explicitly unsupported |
| TinySkylines | Limited — direct machine/peripheral access; no game-level verification | Limited — unsupported machine APIs: machine.freq() |
| TinySort | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| TinyTimbers | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| TinyTimer | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| TinyTraffic | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| TinyTunes | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| TopThumb | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| TreeTasker | Limited — native decorator execution, Viper/native-code semantics, grayscale implementation, direct machine/peripheral access; no game-level verification | Limited — Viper/assembly semantics are not production-supported; experimental `_thread`; shutdown/worker behavior incomplete; native functions run as bytecode; native semantics/speed are absent; direct machine API coverage is incomplete; grayscale/helper compatibility requires validation |
| Umby&Glow | Limited — native decorator execution, Viper/native-code semantics, direct machine/peripheral access; no game-level verification | Limited — Viper/assembly semantics are not production-supported; experimental `_thread`; shutdown/worker behavior incomplete; native functions run as bytecode; native semantics/speed are absent; direct machine API coverage is incomplete |
| VirtualPet | Limited — direct machine/peripheral access; no game-level verification | Limited — direct machine API coverage is incomplete |
| vpoker | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| WallRacer | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| WhackASnake | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| WhiteBlack | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Wolfram | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Wordly | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| WORIDII | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| XirbysDreamland | Limited — direct machine/peripheral access; no game-level verification | Limited — unsupported machine APIs: machine.freq() |
| yatzy | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| YurisGame | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
| Zig | Theoretical — pinned ROM/UF2 + companion staging required; no runtime test | Theoretical — no runtime test; API, assets and timing unknown |
