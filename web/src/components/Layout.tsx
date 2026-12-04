import type { ReactNode } from 'react'
import { NavLink } from 'react-router'

export function Layout({ children }: { children: ReactNode }) {
  return (
    <div className="flex min-h-dvh flex-col">
      <header className="sticky top-0 z-10 border-b border-line bg-bg">
        <div className="mx-auto flex h-14 max-w-[1440px] items-center justify-between px-6 sm:h-[72px] lg:px-20">
          <NavLink to="/" className="text-[20px] font-medium tracking-[-0.02em] text-ink no-underline">
            People Counting Gate
          </NavLink>
          <nav className="flex items-center gap-6" aria-label="Main">
            <NavLink to="/" end className="nav-link">
              Rooms
            </NavLink>
            <NavLink to="/admin" className="nav-link">
              Admin
            </NavLink>
          </nav>
        </div>
      </header>
      <main className="mx-auto w-full max-w-[1440px] flex-1 px-6 pt-10 pb-16 sm:pt-16 lg:px-20">
        {children}
      </main>
      <footer className="border-t border-line">
        <div className="mx-auto max-w-[1440px] px-6 py-6 text-[13px] text-muted lg:px-20">
          People Counting Gate, Embedded System Lab final project, Fall 2026
        </div>
      </footer>
    </div>
  )
}
