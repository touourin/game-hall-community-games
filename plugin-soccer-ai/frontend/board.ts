import type { Frame, Game, Point } from './types'

type Context = CanvasRenderingContext2D
export const colors = ["#55caff","#ff726c","#a099ff","#8fe577","#ffac57","#f88bdb","#e1eec7","#51edc4","#8891fa","#fdd371","#d680ff","#e39878","#90bbb1","#cded6c","#c39b91"]
const images = new Map<string, HTMLImageElement>()
const portraits: Record<string, string> = {
  astra: new URL('./assets/avatars/astra.webp', import.meta.url).href,
  deepseek: new URL('./assets/avatars/deepseek.webp', import.meta.url).href,
  doubao: new URL('./assets/avatars/doubao.webp', import.meta.url).href,
  fable: new URL('./assets/avatars/fable.webp', import.meta.url).href,
  gemini: new URL('./assets/avatars/gemini.webp', import.meta.url).href,
  gemini_s: new URL('./assets/avatars/gemini_s.webp', import.meta.url).href,
  glm: new URL('./assets/avatars/glm.webp', import.meta.url).href,
  grok: new URL('./assets/avatars/grok.webp', import.meta.url).href,
  kimi: new URL('./assets/avatars/kimi.webp', import.meta.url).href,
  mimo: new URL('./assets/avatars/mimo.webp', import.meta.url).href,
  opus: new URL('./assets/avatars/opus.webp', import.meta.url).href,
  qwen: new URL('./assets/avatars/qwen.webp', import.meta.url).href,
  sol: new URL('./assets/avatars/sol.webp', import.meta.url).href,
}

export function avatar(label: string) {
  const name = label.toLowerCase()
  const model = Object.keys(portraits).find(k => name.includes(k))
  if (name.includes('neon') || name.includes('混元')) return portraits.gemini_s
  if (name.includes('豆包')) return portraits.doubao
  if (name.includes('阶跃') || name.includes('muse')) return portraits.qwen
  if (name.includes('terra')) return portraits.sol
  if (name.includes('minimax')) return portraits.mimo
  if (name.includes('haiku') || name.includes('sonnet')) return portraits.opus
  return portraits[model ?? 'fable']
}

function dot(c: Context, x: number, y: number, r: number, color: string) {
  c.beginPath()
  c.arc(x, y, r, 0, Math.PI * 2)
  c.fillStyle = color
  c.fill()
}

function marker(c: Context, x: number, y: number, size: number) {
  c.fillStyle = '#fff'
  c.strokeStyle = '#0a2847'
  c.lineWidth = size * 0.09
  c.beginPath()
  c.moveTo(x, y)
  c.lineTo(x - size * 0.35, y - size * 0.46)
  c.lineTo(x + size * 0.35, y - size * 0.46)
  c.closePath()
  c.stroke()
  c.fill()
}

function tween(from: Point | null | undefined, to: Point, t: number): Point {
  if (!from || t >= 1) return to
  return [from[0] * (1 - t) + to[0] * t, from[1] * (1 - t) + to[1] * t]
}

function player(c: Context, x: number, y: number, size: number, team: number, label: string, mine: boolean) {
  const url = avatar(label)
  let sprite = images.get(url)
  if (!sprite) {
    sprite = new Image()
    sprite.src = url
    images.set(url, sprite)
  }
  dot(c, x, y + size * .06, size * .52, '#061829aa')
  dot(c, x, y, size * .49, mine ? '#fff' : colors[team])
  dot(c, x, y, size * .41, colors[team])
  dot(c, x, y, size * .35, '#142337')
  if (sprite.naturalWidth) c.drawImage(sprite, x - size * .51, y - size * .63, size * 1.02, size * 1.02)
  if (mine) marker(c, x, y - size * .62, size * .86)
}

function pitch(c: Context) {
  c.fillStyle = '#102938'
  c.fillRect(-72, -64, 1344, 928)
  for (const side of [0, 1]) {
    c.fillStyle = colors[side] + '35'
    const x = side === 0 ? -58 : 1200
    c.fillRect(x, 300, 58, 200)
    c.fillStyle = '#bde7fa66'
    for (let i = 0; i < 6; i++) c.fillRect(x + i * 10, 300, 1.5, 200)
    for (let i = 0; i <= 20; i++) c.fillRect(x, 300 + i * 10, 58, 1.5)
  }
  const shape = new Path2D('M100 0H1100L1200 100V700L1100 800H100L0 700V100Z')
  c.strokeStyle = '#92c5ca'
  c.lineWidth = 22
  c.stroke(shape)
  c.save()
  c.clip(shape)
  for (let i = 0; i < 12; i++) {
    c.fillStyle = i % 2 ? '#157458' : '#196d54'
    c.fillRect(i * 100, 0, 100, 800)
  }
  c.strokeStyle = '#eefff2bb'
  c.lineWidth = 4
  c.stroke(shape)
  c.beginPath()
  c.moveTo(600, 0)
  c.lineTo(600, 800)
  c.stroke()
  c.beginPath()
  c.arc(600, 400, 118, 0, Math.PI * 2)
  c.stroke()
  dot(c, 600, 400, 7, '#ffffffbb')
  for (const x of [0, 1200]) {
    const sign = x ? -1 : 1
    c.strokeRect(x, 174, 184 * sign, 452)
    c.strokeRect(x, 252, 80 * sign, 296)
    dot(c, x + 125 * sign, 400, 5, '#ffffffbb')
  }
  c.restore()
  for (const x of [0, 1200]) {
    c.fillStyle = colors[x ? 1 : 0]
    c.fillRect(x - 9, 300, 18, 200)
    for (const y of [300, 500]) dot(c, x, y, 11, 'white')
  }
}

export function makeBoard(canvas: HTMLCanvasElement) {
  const c = canvas.getContext('2d')!
  const floor = document.createElement('canvas')
  floor.width = canvas.width
  floor.height = canvas.height
  const background = floor.getContext('2d')!
  background.translate(72, 64)
  pitch(background)
  return (game: Game, old: Frame | undefined, phase: number) => {
    c.drawImage(floor, 0, 0)
    c.save()
    c.translate(72, 64)
    const frame = game.frame
    const t = frame.reset ? 1 : phase
    frame.units.forEach((unit, i) => {
      const [x, y] = tween(old?.units[i]?.pos, unit.pos, t)
      const label = i >= 2 ? game.opponents[0] : game.members[i] ? ['Astra', 'Kimi'][i] : game.ally
      player(c, x / 10, y / 10, 64, Math.floor(i / 2), label, i === game.unit)
    })
    const [bx, by] = tween(old?.ball, frame.ball, t)
    c.translate(bx / 10, by / 10)
    dot(c, 0, 3, 18, '#09233688')
    dot(c, 0, 0, 16, '#fff')
    c.rotate((bx + by) / 165)
    dot(c, 0, 0, 5, '#233346')
    for (let i = 0; i < 5; i++) {
      c.rotate(2 * Math.PI / 5)
      dot(c, 12, 0, 3.7, '#233346')
    }
    c.restore()
  }
}
