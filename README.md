# Amuslate

Amuslate is a portable, refrigerator-mountable 7.5-inch E-Ink tabletop gaming device built on the ESP32 platform. It is designed for ultra-low power operation, silent tactile feedback, and solo, local peer-to-peer, and cloud multiplayer play.

## Hardware and architecture

- **Display:** 7.5-inch, 800×480 E-Ink display with four grayscale levels and fast 1-bit partial refreshes.
- **Controller:** ESP32-WROOM-32D (firmware platform configured in `firmware/platformio.ini`).
- **Input and feedback:** Capacitive touch and DRV2605L-driven LRA haptics; no speakers or audible buzzer.
- **Storage:** RTC memory for tiny, short-lived checkpoints; LittleFS for durable local game state and settings; optional U3-rated microSD for larger or extended history/content.
- **Connectivity:** Offline play, ESP-NOW local peer-to-peer sessions, and asynchronous cloud multiplayer through Supabase.
- **Power:** Deep-sleep-first operation with short wake/synchronize bursts and guarded dual-partition OTA updates.

See [docs/architecture.md](docs/architecture.md), [hardware specifications](docs/hardware-specs.md), [wiring](hardware/wiring-diagram.md), and [UI/UX guidelines](docs/ui-ux-guidelines.md) for implementation constraints.

## Repository layout

- `firmware/` — ESP32 PlatformIO firmware, drivers, and game engines.
- `hardware/` — BOM and wiring references.
- `enclosure/` — enclosure CAD and fabrication documentation.
- `prototypes/` — browser-based HTML/UI prototypes.
- `docs/` — architecture, hardware, UX, and game documentation.
- `supabase/migrations/` — versioned PostgreSQL schema migrations.
- `supabase/functions/` — Supabase Edge Functions.

## Firmware development setup

1. Install [Visual Studio Code](https://code.visualstudio.com/) and the PlatformIO IDE extension, or install the PlatformIO Core CLI.
2. Clone this repository and open the `firmware/` directory as the PlatformIO project.
3. Review `firmware/platformio.ini` for the configured ESP32 environment and dependencies.
4. Copy `firmware/include/secrets.h.example` to the local secrets header expected by the firmware (if applicable), then fill in local values. Never commit real Wi-Fi credentials, tokens, or private keys.
5. Build before connecting hardware; then upload and monitor using PlatformIO.
6. Keep device-specific secrets out of source control. Use unmistakable placeholders in examples and rotate any credential that was ever committed.

## Supabase project setup

1. Create a project at [Supabase](https://supabase.com/dashboard). Choose a strong database password and store it in a password manager; do not put it in this repository.
2. In the project dashboard, open **Project Settings → API** (or **Data API / API Keys**, depending on the dashboard layout). Copy the **Project URL** and the publishable key, or legacy **anon** key, for client configuration.
3. Configure the Project URL and publishable/anon key as local build-time settings. These client keys are designed for use with Row-Level Security (RLS); they are not substitutes for authorization policies.
4. **Never place the `service_role` key or any Supabase secret key in browser code, firmware, a mobile app, or any other client/device.** Those keys bypass RLS. Keep them only in trusted server-side secret storage when truly needed.
5. Apply `supabase/migrations/20261205000001_amuslate_initial_schema.sql` using the SQL Editor as described below, or use the Supabase CLI migration workflow once the project is linked.
6. In **Authentication → Users**, create a test account and copy its Auth user UUID. The initial migration does not install an Auth-user profile-creation trigger, so first create the profile explicitly in SQL Editor (choose a unique display name):

   ```sql
   insert into public.profiles (id, display_name)
   values ('REPLACE_WITH_TEST_AUTH_USER_UUID', 'Amuslate Test Admin')
   on conflict (id) do nothing;
   ```

7. Promote only that known test account using its exact Auth UUID:

   ```sql
   update public.profiles
   set role = 'admin'
   where id = 'REPLACE_WITH_TEST_AUTH_USER_UUID';
   ```

   Run these administrative statements as the project owner in SQL Editor. Confirm the UUID and affected row count. The client API intentionally cannot update the `role` column.

### Applying a migration in Supabase SQL Editor

1. Open **SQL Editor → New query** in the Supabase dashboard.
2. Open the migration file locally and copy the entire SQL file into the editor. It is ordered by dependency; if you need to split it, split only at the clearly marked section boundaries and run sections in order.
3. Run the SQL. If the editor reports an error, stop and resolve it before running later sections. Do not blindly rerun non-idempotent policy creation statements or skip failed statements.
4. Verify the eleven tables, eight indexes, two private helper functions, grants, and RLS policies in **Database → Table Editor / Policies** and **Database → Functions**.
5. Keep the migration file in Git as the canonical schema history. For future changes, add a new timestamped migration rather than editing an already-applied migration.

## Security and data-access rules

- RLS is enabled on every table created in the initial migration.
- The `profiles.pin_hash` column is not granted to client roles; do not expose PIN hashes through views, RPCs, logs, or client responses.
- The private helper functions use tightly scoped `SECURITY DEFINER` execution with an empty search path and explicit execute grants.
- Grant only the minimum table/column privileges required; RLS controls rows, while SQL grants control whether a role can reach objects/columns.
- Admin and match-participant checks must be enforced by database-side helper functions and policies, not by trusting client-provided metadata.
- Keep privileged keys and database passwords out of Git, firmware binaries, logs, and screenshots.
- Treat device firmware as an untrusted client: all cloud authorization must be enforced by PostgreSQL grants and RLS.

## Game library and roadmap

Playable baselines and prototypes include Chess, Checkers, Othello, and Connect Four; Battleship and Go are early prototypes. The broader backlog is tracked in [docs/game-roadmap.md](docs/game-roadmap.md). The Prohibition Bootlegger concept is documented in [docs/game-design/prohibition-bootlegger.md](docs/game-design/prohibition-bootlegger.md).
