/** A pending admin request, deleted by the device once the STM32 has applied it. */
export interface RoomCommand {
  type: 'setCount'
  value: number
}

/** Live sensor snapshot written by the room's gate about once a second. */
export interface RoomSensors {
  /** LDR reading, 0-4095 */
  ldr: number
  ldrState: 'clear' | 'blocked' | 'misaligned'
  /** Ultrasonic distance in cm, -1 = no echo */
  us: number
  usState: 'clear' | 'blocked' | 'noecho'
  /** server time of the snapshot */
  at?: number
}

/** One room as stored under /rooms/<id> (docs/system_architecture.md section 7.1). */
export interface RoomData {
  name?: string
  capacity?: number
  count?: number
  lastEvent?: string
  updatedAt?: number
  lastSeen?: number
  command?: RoomCommand
  sensors?: unknown
}

export interface Room {
  id: string
  name: string
  /** 0 = not set */
  capacity: number
  count: number
  lastEvent?: string
  updatedAt?: number
  lastSeen?: number
  command?: RoomCommand
  sensors?: RoomSensors
}

export type Occupancy = 'empty' | 'available' | 'full'

/** What a room card shows. `count-only` = no capacity set, so only the number is shown. */
export type RoomStatus = Occupancy | 'count-only' | 'offline'
