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

function box(c: Context, x: number, y: number, w: number, h: number, color: string, radius = .08) {
  c.fillStyle = color
  c.beginPath()
  c.roundRect(x, y, w, h, radius)
  c.fill()
}

function terrain(c: Context, frame: Frame) {
  for (const [y, row] of frame.board.entries()) {
    for (let x = 0; x < row.length; x++) {
      const tile = row[x]
      c.fillStyle = (x + y) % 2 === 0 ? '#20354b' : '#233950'
      c.fillRect(x, y, 1.01, 1.01)
      c.save()
      c.translate(x, y)
      obstacle(c, tile)
      c.restore()
    }
  }
}

export function makeBoard(canvas: HTMLCanvasElement) {
  const c = canvas.getContext('2d')!
  const floor = document.createElement('canvas')
  floor.width = floor.height = canvas.width
  let lastMap = ''
  return (game: Game, old: Frame | undefined, t: number) => {
    const f = game.frame
    const scale = canvas.width / f.board.length
    const map = f.board.join('')
    if (map !== lastMap) {
      const background = floor.getContext('2d')!
      background.setTransform(scale, 0, 0, scale, 0, 0)
      terrain(background, f)
      lastMap = map
    }
    c.drawImage(floor, 0, 0)
    c.save()
    c.scale(scale, scale)
    c.translate(.5, .5)
    objects(c, game, old, t)
    c.restore()
  }
}
function obstacle(c: Context, tile: string) {
  if (tile !== '#') return
  box(c, .015, .025, .97, .965, '#0e2032')
  box(c, .025, 0, .95, .84, '#536c88')
  box(c, .07, .025, .86, .09, '#829bb5')
  box(c, .15, .19, .7, .5, '#485f79')
}

function flag(c: Context, x: number, y: number) {
  c.save()
  c.translate(x, y)
  box(c, -.16, -.47, .08, .9, '#fff')
  c.fillStyle = '#ffcd35'
  c.fill(new Path2D('M-.08 -.47H.48L.29 -.21L.48 .02H-.08Z'))
  dot(c, -.12, -.47, .085, '#fff7c5')
  c.restore()
}

function objects(c: Context, game: Game, old: Frame | undefined, t: number) {
  const frame = game.frame
  frame.bases.forEach(([x, y], i) => {
    box(c, x - 1.5, y - 1.5, 3, 3, colors[i] + '55', .22)
    c.strokeStyle = colors[i]
    c.lineWidth = .08
    c.strokeRect(x - 1.43, y - 1.43, 2.86, 2.86)
    c.font = 'bold .88px sans-serif'
    c.textAlign = 'center'
    c.fillStyle = colors[i]
    c.fillText(i === 0 ? '家' : String(i), x, y + .32)
  })
  for (const [x, y] of frame.spots) {
    dot(c, x, y, .45, '#b6913d')
    dot(c, x, y, .38, '#453927')
  }
  for (const [x, y] of frame.flags) flag(c, x, y)
  for (const [i, j] of frame.attacks) {
    const a = frame.units[i].pos ?? old?.units[i]?.pos
    const b = frame.units[j].pos ?? old?.units[j]?.pos
    if (!a || !b) continue
    c.strokeStyle = '#ffcc65'
    c.lineWidth = .13 * (1 - t)
    c.beginPath()
    c.moveTo(...a)
    c.lineTo(...b)
    c.stroke()
  }
  frame.units.forEach((u, i) => {
    if (!u.pos) return
    const [x, y] = tween(old?.units[i]?.pos, u.pos, t)
    const team = Math.floor(i / 3)
    const name = team ? game.opponents[team - 1] : game.members[i] ? ['Astra', 'Kimi', 'Grok'][i] : game.ally
    player(c, x, y, .99, team, name, i === game.unit)
    if (u.flag != null) flag(c, x + .36, y - .46)
    box(c, x - .4, y + .37, .8, .11, '#09191f')
    box(c, x - .4, y + .37, .008 * u.hp, .11, colors[team])
  })
}
