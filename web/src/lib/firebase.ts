import { initializeApp, type FirebaseApp } from 'firebase/app'
import { connectDatabaseEmulator, getDatabase, type Database } from 'firebase/database'

/** `npm run dev:emulators` runs Vite in this mode: local emulators, demo project, no real data. */
export const usingEmulators = import.meta.env.MODE === 'emulator'
export const EMULATOR_PROJECT_ID = 'demo-people-counting-gate'

// Config comes only from web/.env (VITE_FIREBASE_*), see web/.env.example.
const config = usingEmulators
  ? {
      apiKey: 'demo-key',
      projectId: EMULATOR_PROJECT_ID,
      databaseURL: `http://127.0.0.1:9000/?ns=${EMULATOR_PROJECT_ID}`,
      appId: 'demo-app',
    }
  : {
      apiKey: import.meta.env.VITE_FIREBASE_API_KEY,
      authDomain: import.meta.env.VITE_FIREBASE_AUTH_DOMAIN,
      databaseURL: import.meta.env.VITE_FIREBASE_DATABASE_URL,
      projectId: import.meta.env.VITE_FIREBASE_PROJECT_ID,
      appId: import.meta.env.VITE_FIREBASE_APP_ID,
    }

/** False when web/.env is missing values; the UI then shows a setup message instead of crashing. */
export const firebaseConfigured = Boolean(config.apiKey && config.databaseURL && config.appId)

export const app: FirebaseApp | null = firebaseConfigured ? initializeApp(config) : null

export const db: Database | null = app ? getDatabase(app) : null
if (db && usingEmulators) connectDatabaseEmulator(db, '127.0.0.1', 9000)
// Firebase Auth lives in ./auth.ts, which only the (lazy-loaded) admin page imports.
