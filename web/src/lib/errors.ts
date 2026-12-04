/** Turns Firebase errors into a sentence a person can act on. */
export function friendlyError(error: unknown): string {
  const code = (error as { code?: string })?.code ?? ''
  const message = error instanceof Error ? error.message : String(error)
  switch (code) {
    case 'auth/invalid-credential':
    case 'auth/wrong-password':
    case 'auth/user-not-found':
    case 'auth/invalid-email':
      return 'Wrong email or password.'
    case 'auth/too-many-requests':
      return 'Too many attempts. Wait a minute, then try again.'
    case 'auth/network-request-failed':
      return 'No connection to Firebase. Check the internet connection.'
  }
  if (/permission[_ ]denied/i.test(code) || /permission[_ ]denied/i.test(message)) {
    return 'Permission denied. This account is not allowed to make that change.'
  }
  return message || 'Something went wrong. Try again.'
}
