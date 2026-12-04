import { onValue, ref } from 'firebase/database'
import { useEffect, useState } from 'react'
import { db } from '../lib/firebase'

/**
 * The current time on the Firebase server, updated every second.
 * `lastSeen`/`updatedAt` are server timestamps, so comparing them with the viewer's own clock
 * would show rooms as Offline (or online) wrongly on a phone whose clock is off.
 */
export function useServerNow(): number {
  const [offset, setOffset] = useState(0)
  const [now, setNow] = useState(() => Date.now())

  useEffect(() => {
    if (!db) return
    return onValue(ref(db, '.info/serverTimeOffset'), (snap) => setOffset(Number(snap.val()) || 0))
  }, [])

  useEffect(() => {
    const id = window.setInterval(() => setNow(Date.now()), 1000)
    return () => window.clearInterval(id)
  }, [])

  return now + offset
}
