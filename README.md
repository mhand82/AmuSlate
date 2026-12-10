# Amuslate OS & Backend

Repository for **Amuslate**—a portable, refrigerator-mountable tabletop gaming device with an 800×480, four-level grayscale E-Ink display, ESP32 firmware, modular game packs, and Supabase-backed asynchronous multiplayer.

## Repository Layout
- `supabase/migrations/` — PostgreSQL schema, helper functions, Row-Level Security (RLS) policies, and indexes
- `supabase/functions/` — Trusted device check-in and location-alert Edge Functions
- `docs/backend-deployment.md` — Device provisioning, RPC usage, secrets, and deployment steps
- `docs/` — Architecture, hardware, UI/UX, and game design documentation
- `prototypes/` — Browser-based HTML/UI prototypes targeting the 800×480 display
- `web-portal/` — Public website, browser Tic-tac-toe, getting started, and support
- `web/` — Authenticated browser device setup and operator provisioning
- `firmware/` — ESP32 PlatformIO firmware, drivers, and game engines
- `hardware/` — Bill of materials and wiring references
- `enclosure/` — Enclosure CAD and fabrication documentation

## Quick Setup (Supabase)
1. Create a project in the [Supabase Dashboard](https://supabase.com/dashboard).
2. Copy the **Project URL** and **publishable key** (or legacy **anon** key) from the project API settings.
3. Open **SQL Editor** and run both migrations in timestamp order: `20261205000001_amuslate_initial_schema.sql`, then `20261205000002_device_security_location_and_match_rpcs.sql`. For linked CLI deployment, follow `docs/backend-deployment.md`.
4. Under **Authentication → Users**, create a test account and copy its Auth user UUID.
5. The initial migration does not automatically create a `profiles` row. As the project owner, create the profile in SQL Editor:

   ```sql
   insert into public.profiles (id, display_name)
   values ('YOUR-USER-UUID-HERE', 'Amuslate Test Admin')
   on conflict (id) do nothing;
   ```

6. Promote that test account to admin using the same UUID:

   ```sql
   update public.profiles
   set role = 'admin'
   where id = 'YOUR-USER-UUID-HERE';
   ```

   Confirm the UUID and that exactly one row was updated. The client API cannot change the `role` column.

**Security:** Never put the Supabase `service_role` key, secret keys, database password, Wi-Fi credentials, or other private credentials in browser code, ESP32 firmware, or Git. Client publishable/anon keys are intended to be used with RLS; they do not replace database authorization policies.

## Firmware Setup
1. Install [Visual Studio Code](https://code.visualstudio.com/) and the PlatformIO IDE extension (or PlatformIO Core CLI).
2. Open the `firmware/` directory as the PlatformIO project and review `firmware/platformio.ini`.
3. Use `firmware/include/secrets.h.example` as the template for local credentials, if needed. Keep the real local secrets file untracked.
4. Build and verify the firmware before uploading it to connected hardware.

See `docs/backend-deployment.md` for the second migration, device provisioning, Edge Function secrets/deployment, website RPCs, and match RPCs. See `docs/lost-device-check-in.md` for the lost-device privacy and behavior contract.

Apply the migrations in timestamp order. Do not apply the second migration or deploy the Edge Functions until you have reviewed the deployment guide and configured a development Supabase project. The initial and second migrations are committed to the repository; they have not been applied to a hosted project.

See `docs/architecture.md`, `docs/hardware-specs.md`, `docs/ui-ux-guidelines.md`, and `docs/game-roadmap.md` for project constraints and plans.
