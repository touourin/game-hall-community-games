import { Board } from './board'
import type { ArenaGame } from './types'

const units: Record<string, string> = {
  'gpt-6.3-astra': new URL('./assets/units/gpt-6.3-astra.webp', import.meta.url).href,
  'gemini-4-carbon': new URL('./assets/units/gemini-4-carbon.webp', import.meta.url).href,
  'gemini-4-neon': new URL('./assets/units/gemini-4-neon.webp', import.meta.url).href,
  'opus-5.5': new URL('./assets/units/opus-5.5.webp', import.meta.url).href,
  'gpt-6-astra': new URL('./assets/units/gpt-6-astra.webp', import.meta.url).href,
  'gpt-6-sol': new URL('./assets/units/gpt-6-sol.webp', import.meta.url).href,
  'deepseek-v4.1-flash': new URL('./assets/units/deepseek-v4.1-flash.webp', import.meta.url).href,
  'kimi-k3': new URL('./assets/units/kimi-k3.webp', import.meta.url).href,
  'glm-5.3': new URL('./assets/units/glm-5.3.webp', import.meta.url).href,
  'qwen-3.8-max': new URL('./assets/units/qwen-3.8-max.webp', import.meta.url).href,
  'doubao-seed-2.1': new URL('./assets/units/doubao-seed-2.1.webp', import.meta.url).href,
  'mimo-v2.6-pro': new URL('./assets/units/mimo-v2.6-pro.webp', import.meta.url).href,
  'base': new URL('./assets/units/base.webp', import.meta.url).href,
  'human': new URL('./assets/units/human.webp', import.meta.url).href,
}

export function avatar(id: string) {
  return units[id]
}

export function sprites(lineup: string[]) {
  return lineup.map(id => {
    const image = new Image()
    image.src = avatar(id)
    return image
  })
}

// A miniature using the same floor, crates and pieces as the live board.
export async function drawBanner(canvas: HTMLCanvasElement) {
  const sheet = document.createElement('canvas')
  sheet.width = sheet.height = 1024
  const map = [
    '#########', '#..+..+.#', '#.#.#.#.#', '#.+..+..#', '#.......#',
    '#..+..+.#', '#.#.#.#.#', '#.+..+..#', '#########',
  ]
  const frame: ArenaGame['frame'] = {
    board: map, turn: 1, flames: [],
    players: [2, 6].map(x => ({ x, y: 4, alive: true, crates: 0 })),
    bombs: [{ x: 4, y: 4, owner: 0, explode_at: 4 }],
  }
  const images = sprites(['human', 'gpt-6.3-astra'])
  await Promise.allSettled(images.map(image => image.decode()))
  new Board(sheet).draw(frame, undefined, images, 1, 0, -1)
  canvas.getContext('2d')?.drawImage(sheet, 0, 330, 1024, 340, 0, 0, canvas.width, canvas.height)
}
