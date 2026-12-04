import type { Occupancy, Room, RoomData, RoomSensors, RoomStatus } from './types'

/** A room whose device has not been seen for longer than this is Offline (FR-17). */
export const OFFLINE_AFTER_MS = 60_000

export const ROOM_ID_PATTERN = /^[a-z0-9-]{1,32}$/
export const MAX_CAPACITY = 10_000

function asNumber(value: unknown): number | undefined {
  return typeof value === 'number' && Number.isFinite(value) ? value : undefined
}

const LDR_STATES = ['clear', 'blocked', 'misaligned'] as const
const US_STATES = ['clear', 'blocked', 'noecho'] as const

/** The sensor snapshot if it is complete and well-formed, otherwise undefined (not shown). */
export function toSensors(value: unknown): RoomSensors | undefined {
  if (!value || typeof value !== 'object') return undefined
  const v = value as Record<string, unknown>
  const ldr = asNumber(v.ldr)
  const us = asNumber(v.us)
  const ldrState = LDR_STATES.find((s) => s === v.ldrState)
  const usState = US_STATES.find((s) => s === v.usState)
  if (ldr === undefined || us === undefined || !ldrState || !usState) return undefined
  return { ldr, ldrState, us, usState, at: asNumber(v.at) }
}

/** Turns the /rooms snapshot into a list sorted by name, with safe defaults for missing fields. */
export function toRooms(value: unknown): Room[] {
  if (!value || typeof value !== 'object') return []
  return Object.entries(value as Record<string, RoomData>)
    .map(([id, data]) => ({
      id,
      name: typeof data?.name === 'string' && data.name ? data.name : id,
      capacity: Math.max(0, asNumber(data?.capacity) ?? 0),
      count: Math.max(0, asNumber(data?.count) ?? 0),
      lastEvent: typeof data?.lastEvent === 'string' ? data.lastEvent : undefined,
      updatedAt: asNumber(data?.updatedAt),
      lastSeen: asNumber(data?.lastSeen),
      command:
        data?.command && typeof data.command.value === 'number' ? data.command : undefined,
      sensors: toSensors(data?.sensors),
    }))
    .sort((a, b) => a.name.localeCompare(b.name, undefined, { numeric: true }))
}

export function isOffline(room: Pick<Room, 'lastSeen'>, nowMs: number): boolean {
  return room.lastSeen === undefined || nowMs - room.lastSeen > OFFLINE_AFTER_MS
}

/** FR-16. Null when no capacity is set: the card then shows the count only. */
export function occupancy(room: Pick<Room, 'count' | 'capacity'>): Occupancy | null {
  if (room.capacity <= 0) return null
  if (room.count <= 0) return 'empty'
  if (room.count >= room.capacity) return 'full'
  return 'available'
}

export function roomStatus(room: Room, nowMs: number): RoomStatus {
  if (isOffline(room, nowMs)) return 'offline'
  return occupancy(room) ?? 'count-only'
}

/** "just now", "12 s ago", "3 min ago", "2 h ago", "4 days ago". */
export function formatAgo(thenMs: number, nowMs: number): string {
  const s = Math.max(0, Math.floor((nowMs - thenMs) / 1000))
  if (s < 5) return 'just now'
  if (s < 60) return `${s} s ago`
  const min = Math.floor(s / 60)
  if (min < 60) return `${min} min ago`
  const h = Math.floor(min / 60)
  if (h < 24) return `${h} h ago`
  const days = Math.floor(h / 24)
  return days === 1 ? '1 day ago' : `${days} days ago`
}

/** Parses a whole number from a form field, or null if it isn't one in [0, max]. */
export function parseWholeNumber(text: string, max = MAX_CAPACITY): number | null {
  if (!/^\d+$/.test(text.trim())) return null
  const n = Number(text.trim())
  return n <= max ? n : null
}
