import { onBeforeUnmount, onMounted, ref, watch, type ComputedRef } from 'vue'
import type { PluginGameActions } from '@game-hall/plugin-sdk'

const keys: Record<string, string> = {
  ArrowUp: 'U', ArrowDown: 'D', ArrowLeft: 'L', ArrowRight: 'R',
  KeyW: 'U', KeyS: 'D', KeyA: 'L', KeyD: 'R', Space: 'main', KeyE: 'alt',
}

export function useControls(actions: PluginGameActions, enabled: ComputedRef<boolean>) {
  const sources = new Map<string | number, string>()
  const down = ref<string[]>([])

  // Send transitions only. Keep simultaneous action and movement independent.
  function publish() {
    down.value = Array.from(sources.values())
    const horizontal = down.value.filter(key => key === 'L' || key === 'R').at(-1) ?? ''
    const vertical = down.value.filter(key => key === 'U' || key === 'D').at(-1) ?? ''
    const direction = vertical + horizontal || 'S'
    const button = down.value.filter(key => key.length > 1).at(-1) ?? ''
    void actions.rapidAction('input', { direction, button })
  }

  function press(source: string | number, key: string) {
    if (!enabled.value || sources.has(source)) return
    sources.set(source, key)
    publish()
  }

  function release(source: string | number) {
    if (sources.delete(source) && enabled.value) publish()
  }

  function push(event: PointerEvent, key: string) {
    if (event.button !== 0 || !enabled.value) return
    const button = event.currentTarget as HTMLElement
    button.setPointerCapture(event.pointerId)
    press(event.pointerId, key)
  }

  function tap(event: MouseEvent, key: string) {
    if (event.detail !== 0) return
    press('accessible', key)
    release('accessible')
  }

  function keydown(event: KeyboardEvent) {
    if (!enabled.value || !keys[event.code] || event.ctrlKey || event.altKey || event.metaKey) return
    if (event.target instanceof Element && event.target.closest('input,textarea,select,[contenteditable=true],dialog,[role=dialog]')) return
    event.preventDefault()
    if (!event.repeat) press(event.code, keys[event.code])
  }

  function keyup(event: KeyboardEvent) {
    release(event.code)
  }

  function clear() {
    if (!sources.size) return
    sources.clear()
    down.value = []
    if (enabled.value) publish()
  }

  function visibility() {
    if (document.hidden) clear()
  }

  watch(enabled, clear)
  onMounted(() => {
    window.addEventListener('keydown', keydown)
    window.addEventListener('keyup', keyup)
    window.addEventListener('blur', clear)
    document.addEventListener('visibilitychange', visibility)
  })
  onBeforeUnmount(() => {
    clear()
    window.removeEventListener('keydown', keydown)
    window.removeEventListener('keyup', keyup)
    window.removeEventListener('blur', clear)
    document.removeEventListener('visibilitychange', visibility)
  })
  return { down, push, release, tap }
}
