import { get, ref, remove, set, update } from 'firebase/database'
import { db } from './firebase'
import type { RoomCommand } from './types'

// Admin writes. The website never writes `count`: count changes go through `command`,
// which the ESP32 forwards to the STM32 (docs/system_architecture.md section 1).

function database() {
  if (!db) throw new Error('Firebase is not configured (web/.env).')
  return db
}

export async function createRoom(id: string, name: string, capacity: number): Promise<void> {
  const d = database()
  if ((await get(ref(d, `rooms/${id}/name`))).exists()) {
    throw new Error(`A room with the id "${id}" already exists.`)
  }
  await update(ref(d), { [`rooms/${id}/name`]: name, [`rooms/${id}/capacity`]: capacity })
}

export function renameRoom(id: string, name: string): Promise<void> {
  return set(ref(database(), `rooms/${id}/name`), name)
}

export function setCapacity(id: string, capacity: number): Promise<void> {
  return set(ref(database(), `rooms/${id}/capacity`), capacity)
}

export function requestSetCount(id: string, value: number): Promise<void> {
  const command: RoomCommand = { type: 'setCount', value }
  return set(ref(database(), `rooms/${id}/command`), command)
}

export function deleteRoom(id: string): Promise<void> {
  return remove(ref(database(), `rooms/${id}`))
}
