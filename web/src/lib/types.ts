/** A pending admin request, deleted by the device once the STM32 has applied it. */
export interface RoomCommand {
  type: 'setCount'
  value: number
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
}

export type Occupancy = 'empty' | 'available' | 'full'

/** What a room card shows. `count-only` = no capacity set, so only the number is shown. */
export type RoomStatus = Occupancy | 'count-only' | 'offline'
