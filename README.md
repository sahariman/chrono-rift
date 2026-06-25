# Chrono Rift

A multi-process, turn-based tactical RPG built in C++17 for an Operating Systems course — a playable game that's also a working demonstration of inter-process communication, multithreading, signal handling, deadlock detection, and memory management.

A human-controlled party of up to 4 characters fights through waves of 2–9 randomly generated enemies in a stamina-based active-time battle system, rendered live with SFML.

![Ultimate ability active, stun mechanic, artifact status in HUD](docs/screenshots/ultimate-ability-and-stun.png)

## Architecture

The game runs as **three separate processes**, communicating only through a single POSIX shared memory segment — no pipes anywhere in the project.

```
┌─────────────────┐        shared memory        ┌──────────────────┐
│   Human          │   (/chrono_rift_shm)        │  Automated        │
│   Interfacing    │◄────────────────────────────►  Strategic        │
│   Process (hip)  │                              │  Process (asp)    │
│                  │                              │                   │
│  1 pthread per   │                              │  1 pthread per    │
│  player char     │                              │  NPC enemy        │
└────────┬─────────┘                              └─────────┬─────────┘
         │                                                   │
         │           forwards actions only                  │
         ▼                                                   ▼
                    ┌───────────────────────┐
                    │     Game Arbiter       │
                    │  (arbiter — central    │
                    │   authority)           │
                    │                        │
                    │  • scheduler loop      │
                    │  • stamina tick thread │
                    │  • deadlock detector   │
                    │  • SFML render thread  │
                    └───────────────────────┘
```

| Process | Executable | Role |
|---|---|---|
| Game Arbiter | `arbiter/arbiter` | Central authority — owns the scheduler, applies all actions, enforces rules, manages all IPC primitives |
| Human Interfacing Process (HIP) | `hip/hip` | Captures player input; spawns one pthread per player character; forwards actions to the Arbiter via shared memory |
| Automated Strategic Process (ASP) | `asp/asp` | Drives all NPC decisions; spawns one pthread per enemy entity; reads shared state and submits actions |

Neither HIP nor ASP ever modify the shared `GameState` directly — they only submit actions through a bounded buffer, and the Arbiter is the sole writer of game state.

### Threads

| Process | Thread | Purpose |
|---|---|---|
| Arbiter | Main thread | Runs the scheduler loop |
| Arbiter | Stamina tick thread | Adds `speed` to every alive, non-stunned entity's stamina once per real second |
| Arbiter | Deadlock detector thread | Scans artifact ownership for circular waits every 500 ms |
| Arbiter | Render thread | Snapshots shared memory and drives the SFML window at 30 fps |
| HIP | One thread per player character | Blocks on a per-entity semaphore until the Arbiter grants that character a turn |
| ASP | One thread per enemy | Blocks on a per-entity semaphore; runs AI decision logic when woken |

Every entity — player or NPC — has its own dedicated thread; nothing is handled sequentially inside a shared loop.

## IPC and synchronization

All three processes attach to one `GameState` struct in shared memory (`shm_open` + `mmap`). Coordination is entirely semaphore/mutex based:

- **Bounded action buffer (capacity 1)** — `action_empty` / `action_mutex` / `action_full` semaphores let the active HIP/ASP thread hand a single action to the Arbiter at a time, enforcing strictly serial execution even though stamina accumulates concurrently for everyone.
- **Global state mutex** — guards the full `GameState` outside the action-buffer protocol; the render thread only holds it briefly while copying a snapshot, never while drawing.
- **Artifact mutex** — guards the shared artifact ownership table.

## Stamina scheduling

Every entity fills stamina at its own `speed` per tick; the first entity to reach `max_stamina` gets to act, and its stamina resets to 0 (or half, on a Skip). The full turnaround-time derivation — arrival-time formulas, a step-by-step multi-entity trace, and the effect of stuns and the Ultimate Ability freeze on turnaround time — is in [`docs/report.pdf`](docs/Chrono_Rift_Report.pdf), Section 6.

## Signals

- **Stun** — `SIGUSR1` tells the target process to set a stunned flag; `alarm(3)` + `SIGALRM` clears it 3 seconds later. Multiple simultaneous stuns are tracked in parallel arrays so a second stun never overwrites the first one's recovery timer.
- **Ultimate Ability** — `SIGSTOP` freezes the ASP process for 10 seconds; `alarm(10)` + `SIGALRM` sends `SIGCONT` to resume it. No flags or pipes are involved in this transition — it's signals only, as required.
- **NPC turn timeout** — a 3-second `SIGALRM` guard auto-skips a turn if ASP doesn't respond in time, so a stuck or slow ASP can never freeze the game.

## Inventory: first-fit allocator

The 20-slot primary inventory is managed with a first-fit contiguous allocator. If there isn't a contiguous free block big enough for an incoming weapon, the allocator swaps out just enough existing weapons to long-term storage to make room — never more than necessary. The 2-slot Splinter Stick is specifically there to create fragmentation edge cases the allocator has to handle correctly.

## Deadlock prevention and detection

Three global artifacts (Solar Core, Lunar Blade, and the dynamically-introduced Eclipse Relic) are tracked in a shared artifact table. Two layers of defense:

1. **Resource ordering** — any entity attempting to pick up artifacts always tries them in a fixed index order and stops at the first one it doesn't already hold, which prevents circular wait by construction.
2. **Active detection** — a background thread in the Arbiter scans for genuine circular waits every 500 ms regardless, and force-releases an artifact from one of the deadlocked entities if a cycle is ever found, so the game can't actually freeze.

## Graphical interface

SFML rendering runs in its own dedicated thread, reading a snapshot of shared memory under the state mutex (never held while drawing) at 30 fps. The 1600×900 window shows live HP/stamina bars, a color-coded scrolling action log, per-entity stats, inventory and artifact ownership, and a targeting indicator for the active entity.

![Enemy attacks, weapon pickup, enemy respawn](docs/screenshots/enemy-attack-and-pickup.png)

## Building and running

### With Docker (recommended — this is how it was developed and tested)
```bash
docker build -t chrono_rift .
docker run -it --rm chrono_rift bash
make
./arbiter/arbiter
```

### Native (Linux, with SFML installed)
```bash
make
./arbiter/arbiter
```
The Arbiter forks HIP and ASP automatically — you only ever run `arbiter/arbiter` directly.

## Configuration

Entity stats are deterministically derived from a roll-number seed per the course spec (HP, damage, and speed formulas), so a given seed always produces the same baseline stats. See [`docs/report.pdf`](docs/Chrono_Rift_Report.pdf) Section 10 for the full weapon/stat tables.

## Project structure

```
chrono-rift/
├── arbiter/         # Game Arbiter — scheduler, state, signals, artifacts, renderer
├── asp/              # Automated Strategic Process — NPC AI, one thread per enemy
├── hip/              # Human Interfacing Process — player input, one thread per character
├── Makefile
├── Dockerfile
├── requirements.txt
└── docs/
    ├── Chrono_Rift_Report.pdf   # full report: architecture, turnaround-time analysis, screenshots
    └── screenshots/
```

## Built for

CS 2006 — Operating Systems, Spring 2026.

## Team

- Sahar e Iman — 24i-0625
- Mashood Aman — 24i-0645

## License

MIT — see [LICENSE](LICENSE). Sprite/font assets are included as used in the original coursework submission; if you reuse this project, double-check the licensing of any third-party art assets in `arbiter/` before redistributing them separately.
