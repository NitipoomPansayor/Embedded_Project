import { describe, expect, it } from 'vitest'
import {
  formatAgo,
  isOffline,
  OFFLINE_AFTER_MS,
  occupancy,
  parseWholeNumber,
  roomStatus,
  toRooms,
  toSensors,
} from './status'
import type { Room } from './types'

describe('toSensors', () => {
  it('reads a complete snapshot', () => {
    expect(toSensors({ ldr: 3000, ldrState: 'clear', us: 30, usState: 'clear', at: 5 })).toEqual({
      ldr: 3000,
      ldrState: 'clear',
      us: 30,
      usState: 'clear',
      at: 5,
    })
    expect(toSensors({ ldr: 70, ldrState: 'blocked', us: -1, usState: 'noecho' })?.us).toBe(-1)
  })
  it('hides anything incomplete or unknown instead of guessing', () => {
    expect(toSensors(undefined)).toBeUndefined()
    expect(toSensors({ ldr: 3000, ldrState: 'clear' })).toBeUndefined()
    expect(toSensors({ ldr: '3000', ldrState: 'clear', us: 30, usState: 'clear' })).toBeUndefined()
    expect(toSensors({ ldr: 3000, ldrState: 'dark', us: 30, usState: 'clear' })).toBeUndefined()
  })
  it('is part of toRooms', () => {
    const [r] = toRooms({ a: { name: 'A', sensors: { ldr: 1, ldrState: 'clear', us: 2, usState: 'blocked' } } })
    expect(r.sensors?.usState).toBe('blocked')
  })
})

const NOW = 1_800_000_000_000

function room(over: Partial<Room> = {}): Room {
  return { id: 'room-101', name: 'Room 101', capacity: 3, count: 0, lastSeen: NOW - 1000, ...over }
}

describe('occupancy (FR-16)', () => {
  it('is empty at 0', () => expect(occupancy(room({ count: 0 }))).toBe('empty'))
  it('is available below capacity', () => expect(occupancy(room({ count: 2 }))).toBe('available'))
  it('is full at capacity', () => expect(occupancy(room({ count: 3 }))).toBe('full'))
  it('is full above capacity', () => expect(occupancy(room({ count: 4 }))).toBe('full'))
  it('is null when no capacity is set', () => {
    expect(occupancy(room({ capacity: 0, count: 0 }))).toBeNull()
    expect(occupancy(room({ capacity: 0, count: 7 }))).toBeNull()
  })
})

describe('isOffline (FR-17)', () => {
  it('is offline when the device was never seen', () => {
    expect(isOffline({ lastSeen: undefined }, NOW)).toBe(true)
  })
  it('is online at 59 s and exactly 60 s', () => {
    expect(isOffline({ lastSeen: NOW - 59_000 }, NOW)).toBe(false)
    expect(isOffline({ lastSeen: NOW - OFFLINE_AFTER_MS }, NOW)).toBe(false)
  })
  it('is offline at 61 s', () => expect(isOffline({ lastSeen: NOW - 61_000 }, NOW)).toBe(true))
})

describe('roomStatus', () => {
  it('offline wins over occupancy', () => {
    expect(roomStatus(room({ count: 3, lastSeen: NOW - 120_000 }), NOW)).toBe('offline')
  })
  it('shows the count only without a capacity', () => {
    expect(roomStatus(room({ capacity: 0, count: 5 }), NOW)).toBe('count-only')
  })
  it('passes occupancy through when online', () => {
    expect(roomStatus(room({ count: 1 }), NOW)).toBe('available')
  })
})

describe('toRooms', () => {
  it('returns [] for an empty database', () => {
    expect(toRooms(null)).toEqual([])
  })
  it('fills defaults and sorts by name with numbers in order', () => {
    const rooms = toRooms({
      'room-10': { name: 'Room 10', count: 2 },
      'room-9': { name: 'Room 9', capacity: 30, count: 4, lastSeen: 5 },
      'no-name': {},
    })
    expect(rooms.map((r) => r.name)).toEqual(['no-name', 'Room 9', 'Room 10'])
    expect(rooms[0]).toMatchObject({ id: 'no-name', capacity: 0, count: 0, lastSeen: undefined })
    expect(rooms[1]).toMatchObject({ capacity: 30, count: 4, lastSeen: 5 })
  })
  it('never shows a negative or non-numeric count', () => {
    const [r] = toRooms({ a: { name: 'A', count: -3, capacity: 'x' } })
    expect(r).toMatchObject({ count: 0, capacity: 0 })
  })
})

describe('formatAgo', () => {
  it.each([
    [2_000, 'just now'],
    [12_000, '12 s ago'],
    [3 * 60_000, '3 min ago'],
    [2 * 3_600_000, '2 h ago'],
    [24 * 3_600_000, '1 day ago'],
    [4 * 24 * 3_600_000, '4 days ago'],
  ])('%i ms → %s', (ago, text) => expect(formatAgo(NOW - ago, NOW)).toBe(text))
  it('treats a future timestamp (clock skew) as just now', () => {
    expect(formatAgo(NOW + 5_000, NOW)).toBe('just now')
  })
})

describe('parseWholeNumber', () => {
  it('accepts whole numbers in range', () => {
    expect(parseWholeNumber('0')).toBe(0)
    expect(parseWholeNumber(' 30 ')).toBe(30)
  })
  it('rejects anything else', () => {
    for (const bad of ['', '-1', '2.5', 'abc', '1e3', '10001']) expect(parseWholeNumber(bad)).toBeNull()
  })
})
