# Website

Public dashboard (`/`) with each room's live count and status, and an admin page (`/admin`) to manage rooms. React + Vite + TypeScript, Tailwind CSS, Firebase Realtime Database + Auth, hosted on Firebase Hosting. How it fits the rest of the system: [`docs/system_architecture.md`](../docs/system_architecture.md) sections 7 and 8.

## Setup

Needs Node 22+ (and Java 21+ for the Firebase emulators).

```bash
cd web
npm install
cp .env.example .env   # then fill in the values (below)
```

`.env` holds the Firebase **web app config**: Firebase console → Project settings → Your apps → Web app. It is gitignored; never commit it.

## Commands

| Command | What it does |
| ------- | ------------ |
| `npm run dev` | Dev server on http://localhost:5173 against the real Firebase project from `.env` |
| `npm run dev:emulators` | Dev server against local Firebase emulators with demo rooms and a simulated device. No `.env` needed. Admin sign-in: `admin@demo.example` / `demo-password` |
| `npm run build` | Type-check and build to `dist/` |
| `npm run lint` | oxlint |
| `npm test` | Unit tests (room status logic) |
| `npm run test:rules` | Security-rules tests against the Database emulator |
| `npm run deploy` | Build, then deploy Hosting + database rules to `people-counting-gate` |

The Firebase CLI is a dev dependency, so use `npx firebase …` (e.g. `npx firebase login` once before the first deploy).

## Firebase console setup (once)

1. **Authentication** → Sign-in method → enable **Email/Password**.
2. **Authentication** → Users → add an account for each admin and one for each device (e.g. `room-101@device.local`). Copy each user's **UID**.
3. **Realtime Database** → Data, add:
   - `admins/<admin UID>`: `true`
   - `devices/<device UID>`: `"room-101"` (the room id the device counts, same as `ROOM_ID` in `mcu/include/secrets.h`)
4. Create rooms on the admin page (or import `firebase/room-101.json` under `rooms/room-101`).

A signed-in account that is not in `admins` sees its UID on `/admin`, ready to copy into step 3.

## Rules in short

Anyone can read rooms. Admins can create, rename, set capacity, send a count correction (`command`) and delete rooms, but can never write `count`. Only a room's own device writes `count`, `lastEvent`, `updatedAt` and `lastSeen`. Details: [`database.rules.json`](database.rules.json), tested in [`tests/rules.test.ts`](tests/rules.test.ts).
