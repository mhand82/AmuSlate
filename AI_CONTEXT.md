# AI Context for AmuSlate

This file is an entry point for AI coding assistants and human contributors.

## Project overview
AmuSlate is an ESP32-based tabletop game device. The repository includes firmware and an intended Supabase-backed online multiplayer path. The companion website's user creation and login system is future work; it is not currently implemented in the inspected firmware snapshot.

## Start here
- [Authentication and companion website architecture notes](docs/architecture/authentication-and-companion-website.md) — verified current behavior, request flow, credentials/tokens, security gaps, unknown backend configuration, and a staged future design.
- [Project README](README.md) — project overview and setup.
- [Supabase client interface](firmware/src/network/supabase_client.h)
- [Supabase client implementation](firmware/src/network/supabase_client.cpp)
- [Firmware entry point](firmware/src/main.cpp)
- [Secrets template](firmware/include/secrets.h.example)
- [Git ignore rules](.gitignore)

## Instructions for AI assistants
1. Read this file and the authentication architecture note before proposing or implementing account, login, session, token, or companion-website changes.
2. Treat the architecture note's **Verified current state** section as observations about the repository at the commit where the note was authored. Re-check the referenced source files because implementation may have changed since then.
3. Keep **Verified**, **Not present / not verified**, and **Recommendations** distinct. Do not describe proposed features as existing behavior.
4. Do not assume Supabase Auth, Row Level Security (RLS), SQL policies, RPC authorization, or a website frontend are configured unless the repository or connected backend explicitly proves it.
5. Never copy, print, commit, or expose real secrets. Use placeholders in examples. The tracked secrets example should contain placeholders only.
6. Do not add authentication to the device or companion website until the project owner explicitly asks to begin that work.

## Scope
These notes are planning documentation only. They do not implement authentication, change runtime behavior, or assert that a particular website framework has been selected.
