// Local demo without the real Firebase project or hardware. Run with `npm run dev:emulators`,
// which starts the Realtime Database + Auth emulators and then this script. It:
//   1. creates a demo admin account and a few rooms,
//   2. starts Vite in "emulator" mode (the app connects to the emulators),
//   3. pretends to be the devices: every 2 s a heartbeat, and it applies admin count
//      corrections (`command`) the way the ESP32 + STM32 will.
// Sign in on /admin with admin@demo.example / demo-password.
import { spawn } from 'node:child_process'

const PROJECT = 'demo-people-counting-gate'
const DB = `http://127.0.0.1:9000`
const AUTH = `http://127.0.0.1:9099/identitytoolkit.googleapis.com/v1`
const ADMIN = { email: 'admin@demo.example', password: 'demo-password' }
const OFFLINE_ROOM = 'hall-a' // never sends a heartbeat, so it shows Offline
const SERVER_TIME = { '.sv': 'timestamp' }

async function dbRequest(path, method, body) {
  const res = await fetch(`${DB}/${path}.json?ns=${PROJECT}`, {
    method,
    headers: { Authorization: 'Bearer owner', 'Content-Type': 'application/json' },
    body: body === undefined ? undefined : JSON.stringify(body),
  })
  if (!res.ok) throw new Error(`${method} ${path}: ${res.status} ${await res.text()}`)
  return res.json()
}

async function adminUid() {
  for (const op of ['accounts:signUp', 'accounts:signInWithPassword']) {
    const res = await fetch(`${AUTH}/${op}?key=demo-key`, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ ...ADMIN, returnSecureToken: true }),
    })
    if (res.ok) return (await res.json()).localId
  }
  throw new Error('Could not create the demo admin in the Auth emulator')
}

const now = Date.now()
const uid = await adminUid()
await dbRequest('', 'PUT', {
  admins: { [uid]: true },
  rooms: {
    'room-101': { name: 'Room 101', capacity: 3, count: 2, lastEvent: 'IN', updatedAt: now - 12_000, lastSeen: now },
    'lab-204': { name: 'Lab 204', capacity: 30, count: 0, lastEvent: 'OUT', updatedAt: now - 3_600_000, lastSeen: now },
    'meeting-1': { name: 'Meeting room 1', capacity: 6, count: 6, lastEvent: 'IN', updatedAt: now - 95_000, lastSeen: now },
    library: { name: 'Library', capacity: 0, count: 14, lastEvent: 'IN', updatedAt: now - 40_000, lastSeen: now },
    [OFFLINE_ROOM]: { name: 'Hall A', capacity: 120, count: 37, lastEvent: 'SYNC', updatedAt: now - 300_000, lastSeen: now - 300_000 },
  },
})
console.log(`Seeded demo data. Admin sign-in: ${ADMIN.email} / ${ADMIN.password}`)

async function deviceTick() {
  const rooms = (await dbRequest('rooms', 'GET')) ?? {}
  for (const [id, room] of Object.entries(rooms)) {
    if (id === OFFLINE_ROOM) continue
    if (room.command?.type === 'setCount') {
      await dbRequest(`rooms/${id}`, 'PATCH', {
        count: room.command.value,
        lastEvent: 'SET',
        updatedAt: SERVER_TIME,
        command: null,
      })
    }
    await dbRequest(`rooms/${id}/lastSeen`, 'PUT', SERVER_TIME)
  }
}
setInterval(() => deviceTick().catch((e) => console.error(e.message)), 2_000)

const vite = spawn('npx vite --mode emulator', { stdio: 'inherit', shell: true })
vite.on('exit', (code) => process.exit(code ?? 0))
