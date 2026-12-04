import { useState, type FormEvent } from 'react'
import { useServerNow } from '../../hooks/useServerNow'
import { friendlyError } from '../../lib/errors'
import { deleteRoom, renameRoom, requestSetCount, setCapacity } from '../../lib/rooms'
import { parseWholeNumber, roomStatus } from '../../lib/status'
import type { Room } from '../../lib/types'
import { Notice } from '../Notice'
import { StatusChip } from '../StatusChip'

type Message = { tone: 'info' | 'error'; text: string } | null

// Both form rows share this grid, so fields and buttons line up on the same edges.
// Phones: one column, buttons full width.
const ROW = 'grid grid-cols-1 gap-3 sm:grid-cols-[minmax(0,2fr)_minmax(0,1fr)_9rem_9rem] sm:items-end'

export function AdminRoomCard({ room }: { room: Room }) {
  const now = useServerNow()
  // Drafts are null until edited, so the fields follow live changes made elsewhere.
  const [nameDraft, setNameDraft] = useState<string | null>(null)
  const [capacityDraft, setCapacityDraft] = useState<string | null>(null)
  const [countDraft, setCountDraft] = useState('')
  const [confirmDelete, setConfirmDelete] = useState(false)
  const [busy, setBusy] = useState(false)
  const [message, setMessage] = useState<Message>(null)

  const name = nameDraft ?? room.name
  const capacity = capacityDraft ?? String(room.capacity)
  const nameChanged = name.trim() !== room.name
  const capacityChanged = capacity.trim() !== String(room.capacity)

  async function run(action: () => Promise<unknown>, done: string, after?: () => void) {
    setBusy(true)
    setMessage(null)
    try {
      await action()
      after?.()
      setMessage({ tone: 'info', text: done })
    } catch (err) {
      setMessage({ tone: 'error', text: friendlyError(err) })
    } finally {
      setBusy(false)
    }
  }

  function saveDetails(e: FormEvent) {
    e.preventDefault()
    const trimmed = name.trim()
    const cap = parseWholeNumber(capacity)
    if (!trimmed || trimmed.length > 50) return setMessage({ tone: 'error', text: 'Enter a name of 1 to 50 characters.' })
    if (cap === null) return setMessage({ tone: 'error', text: 'Capacity must be a whole number from 0 to 10000.' })
    void run(
      () =>
        Promise.all([
          nameChanged ? renameRoom(room.id, trimmed) : null,
          capacityChanged ? setCapacity(room.id, cap) : null,
        ]),
      'Saved.',
      () => {
        setNameDraft(null)
        setCapacityDraft(null)
      },
    )
  }

  function sendCount(value: number | null) {
    if (value === null) return setMessage({ tone: 'error', text: 'The count must be a whole number from 0 to 10000.' })
    void run(
      () => requestSetCount(room.id, value),
      `Sent. The device sets the count to ${value} the next time it syncs.`,
      () => setCountDraft(''),
    )
  }

  const id = (field: string) => `${room.id}-${field}`

  return (
    <article className="card flex flex-col gap-6" aria-label={room.name}>
      <div className="flex items-start justify-between gap-4">
        <div className="min-w-0">
          <h3 className="truncate text-[20px] tracking-[-0.02em]">{room.name}</h3>
          <p className="mt-1 font-mono text-[13px] text-muted">{room.id}</p>
        </div>
        <div className="flex shrink-0 items-center gap-3">
          <span className="text-[16px] tabular-nums">
            <span className="font-medium">{room.count}</span>
            {room.capacity > 0 && <span className="text-muted"> / {room.capacity}</span>}
          </span>
          <StatusChip status={roomStatus(room, now)} />
        </div>
      </div>

      <form className={ROW} onSubmit={saveDetails} noValidate>
        <div>
          <label htmlFor={id('name')} className="label">
            Name
          </label>
          <input
            id={id('name')}
            className="field"
            maxLength={50}
            value={name}
            onChange={(e) => setNameDraft(e.target.value)}
          />
        </div>
        <div>
          <label htmlFor={id('capacity')} className="label">
            Capacity (0 = not set)
          </label>
          <input
            id={id('capacity')}
            className="field tabular-nums"
            inputMode="numeric"
            value={capacity}
            onChange={(e) => setCapacityDraft(e.target.value)}
          />
        </div>
        <button
          type="submit"
          className="btn btn-secondary w-full sm:col-span-2"
          disabled={busy || (!nameChanged && !capacityChanged)}
        >
          Save changes
        </button>
      </form>

      <form
        className={ROW}
        onSubmit={(e) => {
          e.preventDefault()
          sendCount(parseWholeNumber(countDraft))
        }}
        noValidate
      >
        <div className="sm:col-span-2">
          <label htmlFor={id('count')} className="label">
            Correct the count (now {room.count})
          </label>
          <input
            id={id('count')}
            className="field tabular-nums"
            inputMode="numeric"
            value={countDraft}
            onChange={(e) => setCountDraft(e.target.value)}
          />
        </div>
        <div className="grid grid-cols-2 gap-3 sm:contents">
          <button type="submit" className="btn btn-secondary w-full" disabled={busy || countDraft.trim() === ''}>
            Set count
          </button>
          <button type="button" className="btn btn-secondary w-full" disabled={busy} onClick={() => sendCount(0)}>
            Reset to 0
          </button>
        </div>
      </form>

      {room.command && (
        <p className="text-[13px] text-muted" role="status">
          Waiting for the device to set the count to {room.command.value}.
        </p>
      )}
      {message && <Notice tone={message.tone}>{message.text}</Notice>}

      <div className="border-t border-line pt-6">
        {confirmDelete ? (
          <div className="flex flex-col gap-4 sm:flex-row sm:items-center sm:justify-between">
            <p className="text-[16px]">Delete {room.name}? Its device stops updating it.</p>
            <div className="grid grid-cols-2 gap-3 sm:flex">
              <button
                type="button"
                className="btn btn-secondary btn-danger"
                disabled={busy}
                onClick={() => void run(() => deleteRoom(room.id), 'Room deleted.')}
              >
                Delete room
              </button>
              <button
                type="button"
                className="btn btn-secondary"
                disabled={busy}
                onClick={() => setConfirmDelete(false)}
              >
                Cancel
              </button>
            </div>
          </div>
        ) : (
          <button
            type="button"
            className="btn btn-secondary btn-danger w-full sm:w-auto"
            onClick={() => setConfirmDelete(true)}
          >
            Delete room
          </button>
        )}
      </div>
    </article>
  )
}
