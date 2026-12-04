import type { RoomStatus } from '../lib/types'

const STYLES: Record<Exclude<RoomStatus, 'count-only'>, { label: string; className: string }> = {
  empty: { label: 'Empty', className: 'border border-line-strong text-empty-ink' },
  available: { label: 'Available', className: 'bg-available-bg text-available-ink' },
  full: { label: 'Full', className: 'bg-full-bg text-full-ink' },
  offline: { label: 'Offline', className: 'bg-ink text-bg' },
}

export function StatusChip({ status }: { status: RoomStatus }) {
  if (status === 'count-only') return null
  const { label, className } = STYLES[status]
  return (
    <span
      className={`inline-flex h-7 shrink-0 items-center rounded-full px-3 text-[13px] font-medium ${className}`}
    >
      {label}
    </span>
  )
}
