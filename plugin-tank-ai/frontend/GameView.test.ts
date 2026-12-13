import { mount } from '@vue/test-utils'
import { describe, expect, it, vi } from 'vitest'
import type { ArcadeSnapshot } from '@game-hall/plugin-sdk'
import GameView from './GameView.vue'

const { action, rapidAction } = vi.hoisted(() => ({
  action: vi.fn().mockResolvedValue(true),
  rapidAction: vi.fn().mockResolvedValue(true),
}))
vi.mock('@game-hall/plugin-sdk', async original => ({
  ...await original<typeof import('@game-hall/plugin-sdk')>(),
  usePluginGameActions: () => ({ action, rapidAction }),
}))
vi.mock('./board', () => ({ avatar: () => '', colors: [], makeBoard: () => vi.fn() }))
vi.mock('./types', () => ({ status: () => '' }))

function snapshot(mode = 'player', stage = 'select') {
  return {
    phase: 'playing', viewer: { mode }, actions: { canAct: mode === 'player' },
    game: {
      stage, unit: 0, captain: true, roster: { one: '选手甲', two: '选手乙', base: '陪练' },
      members: ['队长', null, null], opponents: ['选手甲'], score: [0, 0], frame: {}, interval: 160,
    },
  } as unknown as ArcadeSnapshot
}

describe('坦克大战 · 组队', () => {
  it('chooses the enemy team separately from AI teammates', async () => {
    const wrapper = mount(GameView, { props: { snapshot: snapshot() } })
    expect(wrapper.findAll('.seat')).toHaveLength(3)
    await wrapper.get('select').setValue('two')
    await wrapper.get('.pick').trigger('click')
    await wrapper.findAll('.selection-grid button').at(-1)!.trigger('click')
    expect(action).toHaveBeenCalledWith('challenge', { opponents: ['one'], ally: 'two' })
    wrapper.unmount()
  })

  it('keeps the newest direction while held and releases everything on blur', () => {
    const wrapper = mount(GameView, { props: { snapshot: snapshot('player', 'active') } })
    rapidAction.mockClear()
    window.dispatchEvent(new KeyboardEvent('keydown', { code: 'KeyA' }))
    window.dispatchEvent(new KeyboardEvent('keydown', { code: 'KeyA', repeat: true }))
    expect(rapidAction).toHaveBeenCalledTimes(1)
    window.dispatchEvent(new KeyboardEvent('keydown', { code: 'Space' }))
    window.dispatchEvent(new KeyboardEvent('keydown', { code: 'ArrowRight' }))
    expect(rapidAction).toHaveBeenLastCalledWith('input', { direction: 'R', button: 'main' })
    window.dispatchEvent(new KeyboardEvent('keyup', { code: 'ArrowRight' }))
    expect(rapidAction).toHaveBeenLastCalledWith('input', { direction: 'L', button: 'main' })
    window.dispatchEvent(new Event('blur'))
    expect(rapidAction).toHaveBeenLastCalledWith('input', { direction: 'S', button: '' })
    wrapper.unmount()
  })

  it('rejects spectator input even when watching the captain', () => {
    const wrapper = mount(GameView, { props: { snapshot: snapshot('spectator', 'active') } })
    expect(wrapper.find('.controls').exists()).toBe(false)
    rapidAction.mockClear()
    window.dispatchEvent(new KeyboardEvent('keydown', { code: 'KeyW' }))
    expect(rapidAction).not.toHaveBeenCalled()
    wrapper.unmount()
  })
})
