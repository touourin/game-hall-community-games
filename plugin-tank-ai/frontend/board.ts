import type { Frame, Game, Point } from './types'

type Context = CanvasRenderingContext2D
export const colors = ["#55caff","#ff726c","#a099ff","#8fe577","#ffac57","#f88bdb","#e1eec7","#51edc4","#8891fa","#fdd371","#d680ff","#e39878","#90bbb1","#cded6c","#c39b91"]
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
  if (tile === '#') {
    box(c, .02, .03, .96, .94, '#673c35')
    for (let y = 0; y < 3; y++) {
      const split = y === 1 ? .64 : .33
      box(c, .04, .02 + y * .29, split - .06, .25, '#c17651', .03)
      box(c, split + .02, .02 + y * .29, .94 - split, .25, '#db8f63', .03)
      c.fillStyle = '#ffc99585'
      c.fillRect(.05, .025 + y * .29, .9, .04)
    }
  } else if (tile === '@') {
    box(c, .02, .02, .96, .96, '#455769')
    box(c, .03, .01, .94, .82, '#a2b7ca')
    box(c, .12, .1, .76, .67, '#738ba2')
    for (const x of [.22, .78]) for (const y of [.2, .65]) dot(c, x, y, .04, '#485e77')
  } else if (tile === '~') {
    c.fillStyle = '#17638b'
    c.fillRect(0, 0, 1, 1)
    for (const y of [.24, .62]) {
      box(c, y * .55, y, .5, .07, '#54aed2')
      box(c, y * .55 - .12, y + .07, .14, .07, '#54aed2')
    }
  } else if (tile === '0' || tile === '1') {
    box(c, .04, .04, .92, .92, colors[Number(tile)])
    box(c, .1, .1, .8, .8, '#172e48')
    c.fillStyle = colors[Number(tile)]
    c.fill(new Path2D('M.17 .28L.38 .47L.50 .19L.62 .47L.83 .28L.76 .73H.24Z'))
  }
}

const angle: Record<string, number> = { U: 0, R: Math.PI / 2, D: Math.PI, L: -Math.PI / 2 }

function vehicle(c: Context, index: number, face: string, level: number, mine: boolean) {
  const color = colors[Math.floor(index / 3)]
  const width = [.31, .34, .39][index % 3]
  dot(c, 0, .06, .47, '#0d1727af')
  if (mine) {
    box(c, -.49, -.49, .98, .98, '#ffffff')
    box(c, -.435, -.435, .87, .87, '#14283e')
    marker(c, 0, -.53, .68)
  }
  c.save()
  c.rotate(angle[face])
  for (const x of [-width, width]) {
    box(c, x - .1, -.37, .2, .76, '#0a1423')
    for (let i = 0; i < 5; i++) box(c, x - .09, -.33 + .15 * i, .18, .09, '#91a6b8', .02)
  }
  box(c, -width + .05, -.32, width * 2 - .1, .7, color)
  box(c, -.08, -.54, .16, .51, color, .03)
  box(c, -.045, -.49, .09, .34, '#fcffff', .02)
  dot(c, 0, .04, .23, '#1c3248')
  dot(c, 0, .04, .18, color)
  c.restore()
  c.fillStyle = '#082240'
  c.textAlign = 'center'
  c.font = 'bold .31px sans-serif'
  c.fillText(String(index % 3 + 1), 0, .15)
  for (let n = 0; n < level; n++) dot(c, -.32 + n * .17, .33, .065, '#ffdc70')
}

function objects(c: Context, game: Game, old: Frame | undefined, t: number) {
  const f = game.frame
  for (const [x, y] of f.stars) {
    c.save()
    c.translate(x, y)
    c.fillStyle = '#ffdb53'
    c.fill(new Path2D('M0 -.43L.13 -.14L.43 -.12L.21 .1L.25 .39L0 .24L-.25 .39L-.21 .1L-.43 -.12L-.13 -.14Z'))
    c.restore()
  }
  f.units.forEach((unit, i) => {
    if (!unit.pos) return
    const [x, y] = tween(old?.units[i]?.pos, unit.pos, t)
    c.save()
    c.translate(x, y)
    vehicle(c, i, f.faces[i], unit.level, i === game.unit)
    c.restore()
  })
  for (const [x, y, dir, owner] of f.shots) {
    c.save()
    c.translate(x, y)
    c.rotate(angle[dir])
    const dy = (1 - t) * 2
    box(c, -.08, dy, .16, .43, colors[Math.floor(owner / 3)])
    dot(c, 0, dy, .115, 'white')
    c.restore()
  }
  for (const [x, y] of f.impacts) {
    dot(c, x, y, .14 + .32 * t, '#ff9d3e92')
    dot(c, x, y, .28 * (1 - t), '#fffaba')
  }
}
