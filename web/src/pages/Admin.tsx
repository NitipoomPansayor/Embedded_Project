import { signInWithEmailAndPassword, signOut } from 'firebase/auth'
import { useState, type FormEvent } from 'react'
import { NotConfigured, Notice } from '../components/Notice'
import { AddRoomForm } from '../components/admin/AddRoomForm'
import { AdminRoomCard } from '../components/admin/AdminRoomCard'
import { useAuth } from '../hooks/useAuth'
import { useRooms } from '../hooks/useRooms'
import { friendlyError } from '../lib/errors'
import { auth } from '../lib/auth'
import { firebaseConfigured } from '../lib/firebase'

export default function Admin() {
  const { user, isAdmin, loading } = useAuth()

  if (!firebaseConfigured || !auth) return <NotConfigured />
  if (loading) return <p className="text-muted">Checking sign-in…</p>
  if (!user) return <SignIn />

  const signOutButton = (
    <button type="button" className="btn btn-secondary" onClick={() => auth && signOut(auth)}>
      Sign out
    </button>
  )

  if (!isAdmin) {
    return (
      <div className="max-w-[62ch]">
        <h1 className="text-[36px] sm:text-[48px]">Not an admin account</h1>
        <p className="mt-3 text-[18px] text-muted">
          You are signed in as {user.email}, but this account is not in the admin list. The project owner can add
          it in the Firebase console under <code className="font-mono text-[15px]">/admins</code> with this user ID:
        </p>
        <p className="mt-4 rounded-[var(--radius-control)] border border-line bg-surface px-4 py-3 font-mono text-[14px] break-all select-all">
          {user.uid}
        </p>
        <div className="mt-8">{signOutButton}</div>
      </div>
    )
  }

  return (
    <>
      <div className="flex flex-col gap-6 sm:flex-row sm:items-end sm:justify-between">
        <div className="max-w-[62ch]">
          <h1 className="text-[36px] sm:text-[48px]">Manage rooms</h1>
          <p className="mt-3 text-[18px] text-muted">
            Add rooms, set their capacity and correct a count. Signed in as {user.email}.
          </p>
        </div>
        <div className="[&>.btn]:w-full sm:[&>.btn]:w-auto">{signOutButton}</div>
      </div>
      <AdminRooms />
    </>
  )
}

function AdminRooms() {
  const { rooms, loading, error } = useRooms()
  return (
    <>
      <section className="mt-10 sm:mt-12" aria-labelledby="add-room">
        <AddRoomForm existingIds={rooms.map((r) => r.id)} />
      </section>
      <section className="mt-12 sm:mt-16" aria-labelledby="rooms-heading">
        <h2 id="rooms-heading" className="text-[28px]">
          Rooms
        </h2>
        <div className="mt-6">
          {error ? (
            <Notice tone="error">Could not load the rooms. {error}</Notice>
          ) : loading ? (
            <p className="text-muted">Loading rooms…</p>
          ) : rooms.length === 0 ? (
            <Notice>No rooms yet. Add the first one above.</Notice>
          ) : (
            <div className="grid grid-cols-1 gap-3 sm:gap-6">
              {rooms.map((room) => (
                <AdminRoomCard key={room.id} room={room} />
              ))}
            </div>
          )}
        </div>
      </section>
    </>
  )
}

function SignIn() {
  const [email, setEmail] = useState('')
  const [password, setPassword] = useState('')
  const [busy, setBusy] = useState(false)
  const [error, setError] = useState<string | null>(null)

  async function submit(e: FormEvent) {
    e.preventDefault()
    if (!auth) return
    setBusy(true)
    setError(null)
    try {
      await signInWithEmailAndPassword(auth, email.trim(), password)
    } catch (err) {
      setError(friendlyError(err))
      setBusy(false)
    }
  }

  return (
    <div className="mx-auto max-w-[420px]">
      <h1 className="text-[36px] sm:text-[48px]">Admin sign-in</h1>
      <p className="mt-3 text-[18px] text-muted">Sign in to add rooms, set capacity and correct counts.</p>
      <form className="card mt-8 flex flex-col gap-5" onSubmit={submit} noValidate>
        <div>
          <label htmlFor="email" className="label">
            Email
          </label>
          <input
            id="email"
            type="email"
            autoComplete="username"
            required
            className="field"
            value={email}
            onChange={(e) => setEmail(e.target.value)}
          />
        </div>
        <div>
          <label htmlFor="password" className="label">
            Password
          </label>
          <input
            id="password"
            type="password"
            autoComplete="current-password"
            required
            className="field"
            value={password}
            onChange={(e) => setPassword(e.target.value)}
          />
        </div>
        {error && <Notice tone="error">{error}</Notice>}
        <button type="submit" className="btn btn-primary w-full" disabled={busy || !email || !password}>
          {busy ? 'Signing in…' : 'Sign in'}
        </button>
      </form>
    </div>
  )
}
