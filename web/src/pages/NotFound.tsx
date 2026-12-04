import { Link } from 'react-router'

export function NotFound() {
  return (
    <div className="max-w-[62ch]">
      <h1 className="text-[36px] sm:text-[48px]">Page not found</h1>
      <p className="mt-3 text-[18px] text-muted">
        This address has no page.{' '}
        <Link to="/" className="link text-ink">
          See all rooms
        </Link>
        .
      </p>
    </div>
  )
}
