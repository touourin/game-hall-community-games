import { onBeforeUnmount, onMounted, watch, type ComputedRef } from 'vue'
import type { PluginGameActions } from '@game-hall/plugin-sdk'

const keys: Record<string, string> = {
  ArrowUp: 'U', ArrowDown: 'D', ArrowRight: 'R', ArrowLeft: 'L',
  KeyW: 'U', KeyS: 'D', KeyD: 'R', KeyA: 'L',
}

export function useControls(actions: PluginGameActions, enabled: ComputedRef<boolean>,
                            paused: ComputedRef<boolean>) {
  function press(direction: string) {
    if (enabled.value) void actions.rapidAction('input', { direction })
  }

  function pause() {
    if (enabled.value || paused.value) void actions.action(paused.value ? 'resume' : 'pause')
  }

  function keydown(event: KeyboardEvent) {
    if ((!enabled.value && !paused.value) || event.ctrlKey || event.metaKey || event.altKey) return
    if (event.target instanceof Element && event.target.closest('input,select,textarea,[contenteditable=true],[role=dialog],dialog')) return
    const code = event.code
    if (!keys[code] && code !== 'KeyP') return
    event.preventDefault()
    if (event.repeat) return
    if (code === 'KeyP') pause()
    else press(keys[code])
  }

  function blur() {
    if (enabled.value) void actions.action('pause')
  }

  onMounted(() => {
    window.addEventListener('keydown', keydown)
    window.addEventListener('blur', blur)
  })
  onBeforeUnmount(() => {
    window.removeEventListener('keydown', keydown)
    window.removeEventListener('blur', blur)
  })
  return { press, pause }
}
