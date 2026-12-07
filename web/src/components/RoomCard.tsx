import { formatAgo, roomStatus } from '../lib/status'
import type { Room, RoomSensors } from '../lib/types'
import { StatusChip } from './StatusChip'

const SENSOR_STATE = {
  clear: { label: 'Clear', className: 'border border-line-strong text-empty-ink' },
  blocked: { label: 'Blocked', className: 'bg-accent text-accent-ink' },
  misaligned: { label: 'Misaligned', className: 'bg-full-bg text-full-ink' },
  noecho: { label: 'No echo', className: 'bg-full-bg text-full-ink' },
} as const

function SensorCell({
  label,
  value,
  state,
}: {
  label: string
  value: string
  state?: keyof typeof SENSOR_STATE
}) {
  const s = state ? SENSOR_STATE[state] : undefined
  return (
    <div className="min-w-0">
      <div className="truncate text-[13px] text-muted">{label}</div>
      <div className="mt-1 flex flex-wrap items-center gap-x-2 gap-y-1">
        <span className="text-[16px] font-medium whitespace-nowrap tabular-nums">{value}</span>
        {s && (
          <span className={`inline-flex h-6 shrink-0 items-center rounded-full px-2.5 text-[13px] font-medium ${s.className}`}>
            {s.label}
          </span>
        )}
      </div>
    </div>
  )
}

/** Live LDR and ultrasonic readings. Only while the gate is online, so old values never look live. */
function SensorRow({ sensors, live }: { sensors?: RoomSensors; live: boolean }) {
  const show = live && sensors
  return (
    <div className="mt-5 grid grid-cols-2 gap-4 border-t border-line pt-4" aria-label="Sensors">
      <SensorCell
        label="Light (LDR)"
        value={show ? String(sensors.ldr) : '—'}
        state={show ? sensors.ldrState : undefined}
      />
      <SensorCell
        label="Ultrasonic"
        value={show ? (sensors.us < 0 ? 'no echo' : `${sensors.us} cm`) : '—'}
        state={show ? sensors.usState : undefined}
      />
    </div>
  )
}

const BAR_COLOUR = {
  empty: 'bg-transparent',
  available: 'bg-available-bar',
  full: 'bg-full-bar',
  offline: 'bg-muted',
  'count-only': 'bg-transparent',
} as const

export function RoomCard({ room, now }: { room: Room; now: number }) {
  const status = roomStatus(room, now)
  const offline = status === 'offline'
  const hasCapacity = room.capacity > 0
  const fill = hasCapacity ? Math.min(1, room.count / room.capacity) : 0

  return (
    <article className="card flex flex-col" aria-label={room.name}>
      <div className="flex items-start justify-between gap-4">
        <div className="min-w-0">
          <h2 className="truncate text-[20px] tracking-[-0.02em]">{room.name}</h2>
          <p className="mt-1 font-mono text-[13px] text-muted">{room.id}</p>
        </div>
        <StatusChip status={status} />
      </div>

      <p className={`mt-8 flex items-baseline gap-2 ${offline ? 'text-muted' : 'text-ink'}`}>
        <span className="text-[56px] leading-none font-medium tracking-[-0.04em] tabular-nums">
          {room.count}
        </span>
        {hasCapacity && (
          <span className="text-[24px] leading-none tracking-[-0.02em] text-muted tabular-nums">
            / {room.capacity}
          </span>
        )}
        <span className="ml-1 text-[16px] text-muted">{room.count === 1 ? 'person' : 'people'}</span>
      </p>

      {/* Kept (invisible) without a capacity so every card in a row has the same height. */}
      <div
        className={`mt-5 h-1 overflow-hidden rounded-full bg-line ${hasCapacity ? '' : 'invisible'}`}
        aria-hidden="true"
      >
        <div className={`h-full rounded-full ${BAR_COLOUR[status]}`} style={{ width: `${fill * 100}%` }} />
      </div>

      <SensorRow sensors={room.sensors} live={!offline} />

      <p className="mt-4 text-[13px] text-muted">
        {offline
          ? room.lastSeen === undefined
            ? 'No data from the device yet'
            : `Device last seen ${formatAgo(room.lastSeen, now)}. The count may be out of date.`
          : room.updatedAt === undefined
            ? 'Online, no people counted yet'
            : `Updated ${formatAgo(room.updatedAt, now)}`}
      </p>
    </article>
  )
}
