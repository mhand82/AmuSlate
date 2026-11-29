# Prohibition Bootlegger — Game Design Specification

**Genre:** Resource Management, Route Survival & Turn-Based Tactical Ambush  
**Display Target:** 7.5" Capacitive E-Ink (`800 × 480` px, 1-bit gameplay / 4-level grayscale illustrations)  
**Feedback:** `DRV2605L` LRA Haptics Only (Zero Audio)  
**Persistence:** LittleFS save slots + RTC slow-memory session state  

---

## 1. High Concept
Inspired by *The Oregon Trail*, **Prohibition Bootlegger** puts players on the backroads of 1920s Appalachia and the Eastern Seaboard during Prohibition. Players balance vehicle mechanical wear, fuel, cargo integrity, and heat levels while running moonshine shipments past revenuers—or play as the federal prohibition agent hunting smugglers down.

---

## 2. Game Modes

### Mode 1: Solo Bootlegger (Smuggler Campaign)
* **Objective:** Transport illicit cargo across a multi-leg route from mountain stills to city speakeasies while maximizing cash payout and avoiding capture.
* **Core Loop:** Manage pace (Cruising vs. Night Run vs. Flat-Out), repair mechanical wear, bribe informants, and survive roadblocks or turn-based ambushes.
* **AI Opponent:** Federal Agent AI escalates roadblock density and patrol frequency based on the player's accumulated **Heat** rating.

### Mode 2: Solo Agent (Prohibition Bureau Campaign)
* **Objective:** Track, intercept, and seize contraband runs across a regional county map before smugglers reach safehouses within a fixed budget and calendar window.
* **Core Loop:** Allocate patrol fuel, set up roadblocks at chokepoints, interrogate informants for route clues, and execute tactical vehicle stops.
* **AI Opponent:** Bootlegger AI uses decoys, off-road bypasses, and high-speed night runs to evade checkpoints.

### Mode 3: Two-Player Asymmetric Duel
* **Connection Options:**
  * **Single Screen (Pass & Play):** Fog-of-war privacy curtain screen between turns with haptic handoff alert.
  * **Local Network (`ESP-NOW`):** Real-time simultaneous turn resolution between two nearby Amuslate units.
  * **Amuslate Network (`Supabase`):** Asynchronous turn-by-turn cat-and-mouse campaign synced to cloud room tables.
* **Asymmetric Roles:** Player 1 commands the Bootlegger coupe; Player 2 commands the Federal Interceptor squad.

---

## 3. Resource & Mechanical Wear Loop

Every travel leg consumes resources and rolls against mechanical reliability, weather, and patrol heat:

| Resource | Bootlegger Role | Agent Role | Depletion & Failure Consequences |
| :--- | :--- | :--- | :--- |
| **Fuel** | Gas tank capacity | Cruiser fuel allocation | Running dry forces a stranded roadside stop (high ambush risk). |
| **Mechanical Wear** | Suspension, radiator, tires, engine | Interceptor tires, engine, radio | High wear triggers breakdowns (blown tire, overheated radiator) requiring spare parts or lost days. |
| **Cargo / Evidence** | Crates of moonshine / whiskey | Seized contraband & warrants | Damaged crates reduce payout; losing all cargo ends the run. |
| **Cash / Budget** | Payouts, bribes, spare parts | Bureau funds, informant payouts | Zero funds prevents repairs or informant tips. |
| **Heat / Intel** | Suspicion level (`0–100%`) | Trail certainty (`0–100%`) | High Heat spawns coordinated roadblocks; high Intel reveals exact route nodes. |

---

## 4. Turn-Based Ambush & Roadblock Mechanic
When a Bootlegger hits a checkpoint or an Agent springs a trap, the screen transitions via a fast 1-bit partial refresh into a **Turn-Based Tactical Ambush**:

* **Turn Structure:** Alternating tactical choices without twitch reflexes—ideal for E-ink refresh cadence.
* **Bootlegger Actions:**
  * *Bootleg Turn (180° J-Turn):* High tire/suspension wear check to reverse direction and escape.
  * *Ram Barricade:* Heavy radiator/bumper damage check to punch through a wooden roadblock.
  * *Dump Cargo:* Drop crates to shed weight, increase speed, and distract pursuers.
  * *Bribe / Bluff:* Spend cash against the Agent's corruption/suspicion threshold.
* **Agent Actions:**
  * *Deploy Spike Strip:* Targets Bootlegger tire integrity.
  * *Box-In Maneuver:* Forces speed reduction and raises capture progress.
  * *Warning Shot / Engine Disable:* High-precision shot targeting radiator/engine block.
  * *Call Backup:* Locks down adjacent map exits on the next turn.

---

## 5. `800 × 480` E-Ink Screen Layout

Following Amuslate's UI standard, the layout fits strictly within `800 × 480` with **zero scrolling**, **left-aligned controls**, and **battery-only status HUD** (no hardware labels on screen).

```text
+-------------------------------------------------------------------------------+
| [AMUSLATE]  PROHIBITION BOOTLEGGER   LEG 3/8  |  HEAT: 45%      [BAT 88%]     |  <- 36px Status Bar
+-------------------+-----------------------------------------------------------+
| LEFT RAIL (180px) | MAIN VIEWPORT (620px x 444px)                             |
|                   |                                                           |
| [ Pace / Speed ]  |   +---------------------------------------------------+   |
| [ Map / Route  ]  |   |                                                   |   |
| [ Repair / Buy ]  |   |   1-Bit / 4-Grayscale Scene & Route Canvas        |   |
| [ Rest / Hide  ]  |   |   (Coupe silhouette, road conditions, checkpoints)|   |
|                   |   |                                                   |   |
| ----------------- |   +---------------------------------------------------+   |
| [ Event Log    ]  |                                                           |
| [ Save & Sleep ]  |   +---------------------------------------------------+   |
| [ Settings     ]  |   | FUEL: 72% | TIRES: 80% | ENGINE: 65% | CARGO: 12  |   |
| [ Quit         ]  |   | CASH: $420 | EVENT: Muddy ridge road slows pace.  |   |
|                   |   +---------------------------------------------------+   |
+-------------------+-----------------------------------------------------------+
#pragma once
#include <stdint.h>
#include "ui_config.h"

namespace BootleggerHaptics {

constexpr uint8_t EVENT_ACTION_TAP        = AmuslateUI::HAPTIC_TAP_LIGHT;    // Effect 1
constexpr uint8_t EVENT_ADVANCE_LEG       = AmuslateUI::HAPTIC_MOVE_CONFIRM; // Effect 14
constexpr uint8_t EVENT_BREAKDOWN_BLOCK   = AmuslateUI::HAPTIC_INVALID_MOVE; // Effect 47
constexpr uint8_t EVENT_AMBUSH_TURN_READY = AmuslateUI::HAPTIC_TURN_NOTIFY;  // Effect 10
constexpr uint8_t EVENT_RUN_OUTCOME       = AmuslateUI::HAPTIC_GAME_OVER;    // Effect 52

} // namespace BootleggerHaptics
