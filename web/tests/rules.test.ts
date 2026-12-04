import { readFileSync } from 'node:fs'
import {
  assertFails,
  assertSucceeds,
  initializeTestEnvironment,
  type RulesTestEnvironment,
} from '@firebase/rules-unit-testing'
import { afterAll, beforeAll, beforeEach, describe, it } from 'vitest'

const ADMIN = 'admin-uid'
const DEVICE = 'device-101-uid'
const OTHER_DEVICE = 'device-202-uid'
const STRANGER = 'stranger-uid'
const SERVER_TIME = { '.sv': 'timestamp' }

let env: RulesTestEnvironment

beforeAll(async () => {
  env = await initializeTestEnvironment({
    projectId: 'demo-people-counting-gate',
    database: { rules: readFileSync('database.rules.json', 'utf8') },
  })
})

afterAll(async () => {
  await env.cleanup()
})

beforeEach(async () => {
  await env.clearDatabase()
  await env.withSecurityRulesDisabled(async (ctx) => {
    await ctx.database().ref().set({
      admins: { [ADMIN]: true },
      // A device lists the rooms it may write: one gate can count several rooms (B1 switches).
      devices: { [DEVICE]: { 'room-101': true, 'room-102': true }, [OTHER_DEVICE]: { 'room-202': true } },
      rooms: {
        'room-101': { name: 'Room 101', capacity: 3, count: 1 },
        'room-102': { name: 'Room 102', capacity: 5, count: 0 },
        'room-202': { name: 'Room 202', capacity: 0, count: 0 },
      },
    })
  })
})

const db = (uid?: string) =>
  (uid ? env.authenticatedContext(uid) : env.unauthenticatedContext()).database()

describe('reading', () => {
  it('anyone can read rooms', async () => {
    await assertSucceeds(db().ref('rooms').get())
  })
  it('nobody can read the device map', async () => {
    await assertFails(db(ADMIN).ref('devices').get())
  })
  it('a user can read only their own admin flag', async () => {
    await assertSucceeds(db(ADMIN).ref(`admins/${ADMIN}`).get())
    await assertSucceeds(db(STRANGER).ref(`admins/${STRANGER}`).get())
    await assertFails(db(STRANGER).ref(`admins/${ADMIN}`).get())
    await assertFails(db(ADMIN).ref('admins').get())
  })
})

describe('admin', () => {
  it('can create a room with name + capacity', async () => {
    await assertSucceeds(
      db(ADMIN).ref().update({ 'rooms/lab-1/name': 'Lab 1', 'rooms/lab-1/capacity': 10 }),
    )
  })
  it('cannot create a room with a bad id', async () => {
    await assertFails(db(ADMIN).ref().update({ 'rooms/Bad Id/name': 'X', 'rooms/Bad Id/capacity': 1 }))
  })
  it('cannot create a room without a name', async () => {
    await assertFails(db(ADMIN).ref('rooms/lab-2/capacity').set(5))
  })
  it('can rename a room and set its capacity', async () => {
    await assertSucceeds(db(ADMIN).ref('rooms/room-101/name').set('Big Hall'))
    await assertSucceeds(db(ADMIN).ref('rooms/room-101/capacity').set(30))
  })
  it('cannot set a negative or fractional capacity', async () => {
    await assertFails(db(ADMIN).ref('rooms/room-101/capacity').set(-1))
    await assertFails(db(ADMIN).ref('rooms/room-101/capacity').set(2.5))
  })
  it('can send a setCount command', async () => {
    await assertSucceeds(db(ADMIN).ref('rooms/room-101/command').set({ type: 'setCount', value: 0 }))
  })
  it('cannot send a malformed command', async () => {
    await assertFails(db(ADMIN).ref('rooms/room-101/command').set({ type: 'reboot', value: 0 }))
    await assertFails(db(ADMIN).ref('rooms/room-101/command').set({ type: 'setCount' }))
  })
  it('can delete a room', async () => {
    await assertSucceeds(db(ADMIN).ref('rooms/room-101').remove())
  })
  it('cannot write count or the device fields (FR-20)', async () => {
    await assertFails(db(ADMIN).ref('rooms/room-101/count').set(5))
    await assertFails(db(ADMIN).ref('rooms/room-101/lastSeen').set(SERVER_TIME))
    await assertFails(db(ADMIN).ref('rooms/room-101').update({ count: 5 }))
  })
  it('cannot overwrite a whole room (that would also write count)', async () => {
    await assertFails(db(ADMIN).ref('rooms/room-101').set({ name: 'Room 101', capacity: 3, count: 9 }))
  })
  it('cannot add unknown fields', async () => {
    await assertFails(db(ADMIN).ref('rooms/room-101/notes').set('hi'))
  })
})

describe('device', () => {
  it('can write its own room count, last event and timestamps', async () => {
    await assertSucceeds(
      db(DEVICE).ref('rooms/room-101').update({ count: 2, lastEvent: 'IN', updatedAt: SERVER_TIME }),
    )
    await assertSucceeds(db(DEVICE).ref('rooms/room-101/lastSeen').set(SERVER_TIME))
  })
  it('cannot write a negative count or an unknown event', async () => {
    await assertFails(db(DEVICE).ref('rooms/room-101/count').set(-1))
    await assertFails(db(DEVICE).ref('rooms/room-101/lastEvent').set('JUMP'))
  })
  it("cannot write another room's count", async () => {
    await assertFails(db(DEVICE).ref('rooms/room-202/count').set(1))
  })
  it('cannot change name or capacity', async () => {
    await assertFails(db(DEVICE).ref('rooms/room-101/name').set('Mine'))
    await assertFails(db(DEVICE).ref('rooms/room-101/capacity').set(99))
  })
  it('can delete a command but not create one', async () => {
    await env.withSecurityRulesDisabled(async (ctx) => {
      await ctx.database().ref('rooms/room-101/command').set({ type: 'setCount', value: 0 })
    })
    await assertFails(db(DEVICE).ref('rooms/room-101/command').set({ type: 'setCount', value: 7 }))
    await assertSucceeds(db(DEVICE).ref('rooms/room-101/command').remove())
  })
  it('cannot re-create a deleted room', async () => {
    await env.withSecurityRulesDisabled(async (ctx) => {
      await ctx.database().ref('rooms/room-101').remove()
    })
    await assertFails(db(DEVICE).ref('rooms/room-101/lastSeen').set(SERVER_TIME))
  })
  it('cannot delete the room', async () => {
    await assertFails(db(DEVICE).ref('rooms/room-101').remove())
  })
  it('can write every room it lists, and only those', async () => {
    await assertSucceeds(db(DEVICE).ref('rooms/room-102').update({ count: 3, lastEvent: 'IN', updatedAt: SERVER_TIME }))
    await assertSucceeds(db(DEVICE).ref('rooms/room-102/lastSeen').set(SERVER_TIME))
    await assertFails(db(DEVICE).ref('rooms/room-202/lastSeen').set(SERVER_TIME))
  })
})

describe('sensor status', () => {
  const good = { ldr: 3000, ldrState: 'clear', us: 30, usState: 'clear', at: SERVER_TIME }

  it('anyone can read it', async () => {
    await env.withSecurityRulesDisabled(async (ctx) => {
      await ctx.database().ref('rooms/room-101/sensors').set({ ...good, at: 1 })
    })
    await assertSucceeds(db().ref('rooms/room-101/sensors').get())
  })
  it('the device writes it for each of its rooms', async () => {
    await assertSucceeds(db(DEVICE).ref('rooms/room-101/sensors').set(good))
    await assertSucceeds(db(DEVICE).ref('rooms/room-102/sensors').set({ ...good, ldrState: 'blocked', us: -1, usState: 'noecho' }))
  })
  it('but not for another room', async () => {
    await assertFails(db(DEVICE).ref('rooms/room-202/sensors').set(good))
  })
  it('admins and others cannot write it', async () => {
    await assertFails(db(ADMIN).ref('rooms/room-101/sensors').set(good))
    await assertFails(db().ref('rooms/room-101/sensors').set(good))
    await assertFails(db(STRANGER).ref('rooms/room-101/sensors').set(good))
  })
  it('rejects bad values', async () => {
    const bad = [
      { ...good, ldr: 5000 },
      { ...good, ldr: 1.5 },
      { ...good, ldrState: 'dark' },
      { ...good, us: -2 },
      { ...good, usState: 'misaligned' },
      { ...good, extra: 1 },
      { ldr: 3000, ldrState: 'clear' },
    ]
    for (const value of bad) await assertFails(db(DEVICE).ref('rooms/room-101/sensors').set(value))
  })
})

describe('signed-out users and non-admins', () => {
  it('cannot write anything', async () => {
    await assertFails(db().ref('rooms/room-101/name').set('Hacked'))
    await assertFails(db().ref('rooms/room-101/command').set({ type: 'setCount', value: 0 }))
    await assertFails(db(STRANGER).ref('rooms/room-101/count').set(0))
    await assertFails(db(STRANGER).ref('rooms/room-101').remove())
    await assertFails(db(STRANGER).ref(`admins/${STRANGER}`).set(true))
  })
})
