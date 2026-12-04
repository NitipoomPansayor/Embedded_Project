import { connectAuthEmulator, getAuth, type Auth } from 'firebase/auth'
import { app, usingEmulators } from './firebase'

// Kept out of firebase.ts so the public dashboard doesn't download the Auth SDK.
export const auth: Auth | null = app ? getAuth(app) : null
if (auth && usingEmulators) connectAuthEmulator(auth, 'http://127.0.0.1:9099', { disableWarnings: true })
