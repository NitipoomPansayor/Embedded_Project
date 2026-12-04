import { Link } from 'react-router'
import { NotConfigured, Notice } from '../components/Notice'
import { RoomCard } from '../components/RoomCard'
import { useRooms } from '../hooks/useRooms'
import { useServerNow } from '../hooks/useServerNow'
import { firebaseConfigured } from '../lib/firebase'
import { isOffline } from '../lib/status'

export function Dashboard() {
  const { rooms, loading, error } = useRooms()
  const now = useServerNow()

  const online = rooms.filter((r) => !isOffline(r, now))
  const people = online.reduce((sum, r) => sum + r.count, 0)
  const offlineCount = rooms.length - online.length

  return (
    <>
      <div className="max-w-[62ch]">
        <h1 className="text-[36px] sm:text-[48px]">Room occupancy</h1>
        <p className="mt-3 text-[18px] text-muted">
          Live people count for each room, from the sensor gate on its door.
        </p>
        {!loading && !error && rooms.length > 0 && (
          <p className="mt-6 text-[16px]" aria-live="polite">
            <span className="font-medium tabular-nums">{people}</span> {people === 1 ? 'person' : 'people'} in{' '}
            {online.length} online {online.length === 1 ? 'room' : 'rooms'}
            {offlineCount > 0 && (
              <span className="text-muted">
                , {offlineCount} {offlineCount === 1 ? 'room' : 'rooms'} offline
              </span>
            )}
          </p>
        )}
      </div>

      <div className="mt-10 sm:mt-12">
        {!firebaseConfigured ? (
          <NotConfigured />
        ) : error ? (
          <Notice tone="error">Could not load the rooms. {error}</Notice>
        ) : loading ? (
          <p className="text-muted">Loading rooms…</p>
        ) : rooms.length === 0 ? (
          <Notice>
            No rooms yet. An admin can add rooms on the{' '}
            <Link to="/admin" className="link">
              Admin page
            </Link>
            .
          </Notice>
        ) : (
          <div className="grid grid-cols-1 gap-3 sm:grid-cols-2 sm:gap-6 xl:grid-cols-3">
            {rooms.map((room) => (
              <RoomCard key={room.id} room={room} now={now} />
            ))}
          </div>
        )}
      </div>
    </>
  )
}
