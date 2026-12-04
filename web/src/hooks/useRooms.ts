import { onValue, ref } from 'firebase/database'
import { useEffect, useState } from 'react'
import { friendlyError } from '../lib/errors'
import { db } from '../lib/firebase'
import { toRooms } from '../lib/status'
import type { Room } from '../lib/types'

interface RoomsState {
  rooms: Room[]
  loading: boolean
  error: string | null
}

/** Live list of rooms (FR-18): re-renders on every change under /rooms. */
export function useRooms(): RoomsState {
  const [state, setState] = useState<RoomsState>({ rooms: [], loading: db !== null, error: null })

  useEffect(() => {
    if (!db) return
    return onValue(
      ref(db, 'rooms'),
      (snap) => setState({ rooms: toRooms(snap.val()), loading: false, error: null }),
      (err) => setState({ rooms: [], loading: false, error: friendlyError(err) }),
    )
  }, [])

  return state
}
