import { defineConfig } from 'vitest/config'

// Security-rules tests. They need the Realtime Database emulator, so run them with
// `npm run test:rules` (which starts the emulator), not plain `vitest`.
export default defineConfig({
  test: {
    include: ['tests/**/*.test.ts'],
    testTimeout: 15000,
  },
})
