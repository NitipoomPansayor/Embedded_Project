import { onAuthStateChanged, type User } from 'firebase/auth'
import { onValue, ref } from 'firebase/database'
import { useEffect, useState } from 'react'
import { auth } from '../lib/auth'
import { db } from '../lib/firebase'

interface AuthState {
  user: User | null
  /** True only if /admins/<uid> is true. */
  isAdmin: boolean
  loading: boolean
}

export function useAuth(): AuthState {
  const [user, setUser] = useState<User | null>(null)
  const [userLoading, setUserLoading] = useState(auth !== null)
  const [admin, setAdmin] = useState<{ uid: string; isAdmin: boolean } | null>(null)

  useEffect(() => {
    if (!auth) return
    return onAuthStateChanged(auth, (u) => {
      setUser(u)
      setUserLoading(false)
    })
  }, [])

  useEffect(() => {
    if (!db || !user) return
    const uid = user.uid
    return onValue(
      ref(db, `admins/${uid}`),
      (snap) => setAdmin({ uid, isAdmin: snap.val() === true }),
      () => setAdmin({ uid, isAdmin: false }),
    )
  }, [user])

  // The admin flag belongs to the user it was read for; until it arrives we are still loading.
  const adminKnown = user !== null && admin?.uid === user.uid
  return {
    user,
    isAdmin: adminKnown && admin.isAdmin,
    loading: userLoading || (user !== null && !adminKnown),
  }
}
