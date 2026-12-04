import { useState, type FormEvent } from 'react'
import { friendlyError } from '../../lib/errors'
import { createRoom } from '../../lib/rooms'
import { parseWholeNumber, ROOM_ID_PATTERN } from '../../lib/status'
import { Notice } from '../Notice'

/** "Room 101 (Lab)" -> "room-101-lab" */
function slugify(name: string): string {
  return name
    .toLowerCase()
    .replace(/[^a-z0-9]+/g, '-')
    .replace(/^-+|-+$/g, '')
    .slice(0, 32)
}

export function AddRoomForm({ existingIds }: { existingIds: string[] }) {
  const [name, setName] = useState('')
  const [idDraft, setIdDraft] = useState<string | null>(null) // null = follow the name
  const [capacity, setCapacity] = useState('')
  const [busy, setBusy] = useState(false)
  const [message, setMessage] = useState<{ tone: 'info' | 'error'; text: string } | null>(null)

  const id = idDraft ?? slugify(name)

  async function submit(e: FormEvent) {
    e.preventDefault()
    const trimmed = name.trim()
    const cap = capacity.trim() === '' ? 0 : parseWholeNumber(capacity)
    if (!trimmed || trimmed.length > 50) return setMessage({ tone: 'error', text: 'Enter a name of 1 to 50 characters.' })
    if (!ROOM_ID_PATTERN.test(id))
      return setMessage({ tone: 'error', text: 'The room ID can only use a–z, 0–9 and dashes (at most 32).' })
    if (existingIds.includes(id)) return setMessage({ tone: 'error', text: `A room with the ID "${id}" already exists.` })
    if (cap === null) return setMessage({ tone: 'error', text: 'Capacity must be a whole number from 0 to 10000.' })

    setBusy(true)
    setMessage(null)
    try {
      await createRoom(id, trimmed, cap)
      setName('')
      setIdDraft(null)
      setCapacity('')
      setMessage({ tone: 'info', text: `Added ${trimmed}. Set ROOM_ID to "${id}" on its ESP32.` })
    } catch (err) {
      setMessage({ tone: 'error', text: friendlyError(err) })
    } finally {
      setBusy(false)
    }
  }

  return (
    <form className="card" onSubmit={submit} noValidate>
      <h2 id="add-room" className="text-[28px]">
        Add a room
      </h2>
      <div className="mt-6 grid grid-cols-1 gap-5 md:grid-cols-[2fr_2fr_1fr_auto] md:items-end">
        <div>
          <label htmlFor="new-name" className="label">
            Name
          </label>
          <input
            id="new-name"
            className="field"
            maxLength={50}
            value={name}
            onChange={(e) => setName(e.target.value)}
          />
        </div>
        <div>
          <label htmlFor="new-id" className="label">
            Room ID (a–z, 0–9, dashes)
          </label>
          <input
            id="new-id"
            className="field font-mono"
            maxLength={32}
            spellCheck={false}
            autoCapitalize="none"
            value={id}
            onChange={(e) => setIdDraft(e.target.value.toLowerCase())}
          />
        </div>
        <div>
          <label htmlFor="new-capacity" className="label">
            Capacity
          </label>
          <input
            id="new-capacity"
            className="field tabular-nums"
            inputMode="numeric"
            placeholder="0 = not set"
            value={capacity}
            onChange={(e) => setCapacity(e.target.value)}
          />
        </div>
        <button type="submit" className="btn btn-primary w-full md:w-auto" disabled={busy || !name.trim()}>
          {busy ? 'Adding…' : 'Add room'}
        </button>
      </div>
      {message && (
        <div className="mt-5">
          <Notice tone={message.tone}>{message.text}</Notice>
        </div>
      )}
    </form>
  )
}
