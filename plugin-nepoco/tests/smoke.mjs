// Run only through the hall's isolated release suite, never on a public service.
import assert from 'node:assert/strict'
import { setTimeout as wait } from 'node:timers/promises'

const key = 'plugin-nepoco'
const look = { hair: 4, dye: 5, skin: 5, coat: 3, cloth: 5 }

export async function smoke({ player, registered, emitAck }) {
  const accounts = [player]
  const states = new Map()
  const command = async (user, action, payload = {}, { allowFailure = false, before = states.get(user) } = {}) => {
    const reply = await user.socket.timeout(8000).emitWithAck('persistent:request', {
      game_key: key, action, payload, version: before?.version, space: before?.space,
    })
    if (!allowFailure) assert.ok(reply.ok, action + ': ' + reply.error)
    if (reply.ok && reply.snapshot) states.set(user, reply)
    return reply
  }
  const denial = async (user, action, payload) => {
    const r = await command(user, action, payload, { allowFailure: true })
    assert.equal(r.ok, false, action)
    assert.equal(r.snapshot, undefined)
  }
  const db = u => states.get(u).snapshot
  const id = u => db(u).current
  const me = u => db(u).users[id(u)]
  const company = u => db(u).companies[me(u).last]
  async function travel(user, kind, data = {}) {
    const reply = await command(user, 'move', { kind, ...data })
    const position = me(user).pos
    assert.equal(position.target, kind)
    for (const move of position.moves.filter(m => m.kind === 'walk')) {
      assert.ok(Math.abs(move.len + move.offset - (2 * move.path.length - 1) * .256) < 1e-6)
    }
    await wait(Math.max(0, position.at + position.duration * 1000 - reply.serverTime) + 40)
  }

  try {
    for (let i = 0; i < 4; i++) accounts.push(await registered())
    const [a, b, c, d, e] = accounts
    const ordinary = await emitAck(b.socket, 'arcade:create', { game_key: 'gomoku', options: { firstPlayer: 'host' } })
    const joined = await emitAck(a.socket, 'arcade:join', { game_key: 'gomoku', room_code: ordinary.roomCode })
    await emitAck(a.socket, 'arcade:ready', { ready: true })
    for (const u of accounts) {
      await command(u, 'open')
      assert.deepEqual(db(u).companies, {})
      assert.equal(me(u).look, undefined)
      await command(u, 'character', { look })
      await denial(u, 'character', { look })
    }
    const before = (await emitAck(b.socket, 'arcade:active')).snapshot
    assert.equal(before.hostId, ordinary.playerId)
    const seat = before.players.find(p => p.id === joined.playerId)
    assert.ok(seat.connected && seat.ready)
    await emitAck(b.socket, 'arcade:start')
    await command(a, 'create', { name: '临时验收公司' })
    const old = company(a).code
    const preview = (await command(b, 'preview', { code: old })).result
    assert.equal(preview.name, '临时验收公司')
    await command(a, 'rotate')
    assert.notEqual(company(a).code, old)
    await denial(b, 'join', { id: preview.id, code: old })
    assert.equal(me(b).last, null)
    const code = company(a).code
    for (const u of [b, c, d, e]) {
      const r = await command(u, 'preview', { code })
      assert.equal(r.result.id, preview.id)
    }
    const invite = { id: preview.id, code }
    await command(b, 'join', invite)
    await denial(b, 'rotate')
    assert.ok(!('code' in company(b)))
    await command(c, 'join', invite)
    const race = await Promise.all([d, e].map(u => command(u, 'join', invite, { allowFailure: true })))
    assert.equal(race.filter(r => r.ok).length, 1)
    await command(a, 'sync')
    assert.equal(company(a).members.length, 4)
    const outsider = race[0].ok ? e : d
    assert.equal(me(outsider).last, null)
    await denial(outsider, 'preview', { code })
    console.log('PASS plugin-nepoco: company capacity race, owner-only invitations, stale previews')

    await denial(a, 'check')
    const stale = states.get(a)
    const chair = { kind: 'seat', i: 0 }
    const chairs = await Promise.all([a, b].map(u => command(u, 'move', chair, { allowFailure: true })))
    assert.equal(chairs.filter(r => r.ok).length, 1)
    const worker = chairs[0].ok ? a : b
    const colleague = worker === a ? b : a
    const saved = me(worker).pos
    assert.equal(saved.seat, 0)
    assert.equal(saved.moves.at(-1).kind, 'sit')
    await denial(colleague, 'move', chair)
    if (worker === a) {
      const repeated = await command(a, 'move', { kind: 'door' }, { before: stale, allowFailure: true })
      assert.equal(repeated.errorCode, 'STALE')
    }
    await emitAck(b.socket, 'arcade:action', { action: 'place', payload: { row: 7, column: 7 } })
    const currentRoom = (await emitAck(a.socket, 'arcade:active')).snapshot
    assert.equal(currentRoom.game.board[7][7], 1)
    assert.equal(currentRoom.game.turnPlayerId, joined.playerId)
    assert.equal(currentRoom.phase, 'playing')
    assert.equal(currentRoom.self.id, joined.playerId)
    await emitAck(b.socket, 'arcade:action', { action: 'resign', payload: {} })
    for (const user of [a, b]) await emitAck(user.socket, 'arcade:leave')
    await command(worker, 'close')
    await command(colleague, 'sync')
    const offline = db(colleague).users[id(worker)]
    assert.equal(offline.online, false)
    assert.deepEqual(offline.pos, saved)
    await denial(colleague, 'move', chair)
    console.log('PASS plugin-nepoco: independent match, reserved seat, confirmed motion and offline presence')

    await Promise.all([travel(colleague, 'board'), travel(c, 'calendar')])
    await denial(colleague, 'give', { uid: id(outsider) })
    await denial(colleague, 'give', { uid: id(colleague) })
    await command(colleague, 'give', { uid: id(worker) })
    await denial(colleague, 'give', { uid: id(worker) })
    const version = states.get(c)
    await command(c, 'check')
    const reward = me(c).balance
    assert.ok([1, 2, 3, 5, 10, 20].includes(reward))
    await denial(c, 'check')
    assert.equal((await command(c, 'check', {}, { before: version, allowFailure: true })).errorCode, 'STALE')
    const oldSocket = worker.socket
    worker.socket = await worker.login()
    assert.equal(oldSocket.connected, false)
    await command(worker, 'open')
    assert.deepEqual(me(worker).pos, saved)
    assert.deepEqual(me(worker).look, look)
    assert.equal(me(worker).cards, 1)
    assert.equal((await command(worker, 'read')).result, 1)
    assert.equal((await command(worker, 'read')).result, 0)
    await command(colleague, 'sync')
    assert.equal(db(colleague).users[id(worker)].online, true)
    assert.ok(!('balance' in db(colleague).users[id(worker)]))
    await travel(c, 'door')
    await command(c, 'create', { name: '临时第二公司' })
    await command(a, 'sync')
    assert.equal(db(a).users[id(c)].pos, null)
    assert.equal(company(a).members.length, 4)
    const cycle = me(c).check
    await travel(c, 'calendar')
    await denial(c, 'check')
    assert.equal(me(c).balance, reward)
    assert.equal(me(c).check, cycle)
    await travel(c, 'door')
    await command(c, 'visit', { id: preview.id })
    assert.equal(me(c).last, preview.id)
    console.log('PASS plugin-nepoco: device takeover, card delivery, one daily reward, cross-company return')
  } finally {
    for (const u of accounts) u.socket.disconnect()
  }
}
