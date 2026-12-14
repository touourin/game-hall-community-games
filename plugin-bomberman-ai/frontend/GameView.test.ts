import { mount } from '@vue/test-utils'
import { describe, expect, it, vi } from 'vitest'
import type { ArcadeSnapshot } from '@game-hall/plugin-sdk'
import GameView from './GameView.vue'

const action = vi.hoisted(() => vi.fn().mockResolvedValue(true))
vi.mock('@game-hall/plugin-sdk', async importOriginal => ({
  ...await importOriginal<typeof import('@game-hall/plugin-sdk')>(),
  usePluginGameActions: () => ({ action }),
}))
vi.mock('./art', () => ({ avatar: () => '', drawBanner: vi.fn() }))
vi.mock('./board', () => ({}))

const snapshot = {
  phase: 'playing',
  game: { stage: 'select', roster: { one: '选手甲', two: '选手乙', three: '选手丙' } },
  actions: { canAct: true },
} as unknown as ArcadeSnapshot

describe('bomberman AI 对战', () => {
  it('counts only opponents and sends the chosen human seat', async () => {
    const wrapper = mount(GameView, { props: { snapshot } })
    await wrapper.get('.pick').trigger('click')
    expect(wrapper.text()).toContain('1 / 1')
    await wrapper.get('select').setValue('1')
    await wrapper.findAll('.chooser button').at(-1)!.trigger('click')
    expect(action).toHaveBeenCalledWith('challenge', { seat: 1, opponents: ['one'] })
    await wrapper.findAll('.sizes button')[2].trigger('click')
    expect(wrapper.text()).toContain('1 / 3')
    expect(wrapper.findAll('.chooser button').at(-1)!.attributes('disabled')).toBeDefined()
    wrapper.unmount()
  })

  it('keeps the spectator read-only', () => {
    const spectator = { ...snapshot, viewer: { mode: 'spectator' } } as ArcadeSnapshot
    const wrapper = mount(GameView, { props: { snapshot: spectator } })
    expect(wrapper.get('.pick').attributes('disabled')).toBeDefined()
    expect(wrapper.text()).not.toContain('开始实时对战')
    wrapper.unmount()
  })
})
