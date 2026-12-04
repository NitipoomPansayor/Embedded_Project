import type { ReactNode } from 'react'

/** A message box for errors and setup problems. `tone="error"` is announced to screen readers. */
export function Notice({ tone = 'info', children }: { tone?: 'info' | 'error'; children: ReactNode }) {
  return (
    <div
      role={tone === 'error' ? 'alert' : 'status'}
      className={`rounded-[var(--radius-control)] border px-4 py-3 text-[16px] ${
        tone === 'error' ? 'border-full-bar/40 bg-full-bg text-full-ink' : 'border-line bg-surface text-ink'
      }`}
    >
      {children}
    </div>
  )
}

export function NotConfigured() {
  return (
    <Notice tone="error">
      Firebase is not configured. Copy <code className="font-mono text-[14px]">web/.env.example</code> to{' '}
      <code className="font-mono text-[14px]">web/.env</code>, fill in the web app config, then restart the dev
      server.
    </Notice>
  )
}
