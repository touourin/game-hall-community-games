export type Point = [number, number]
export interface Game {
  stage: 'select' | 'countdown' | 'active' | 'paused' | 'finished'
  roster: Record<string, string>
  unit: number
  captain: boolean
  members: (string | null)[]
  opponents: string[]
  ally: string
  interval: number
  turn: number
  message: string
  countdown: number
  score: number[]
  frame: Frame
}

export interface Frame {
  units: { pos: Point; cd: number }[]
  ball: Point
  reset: boolean
}

export function status(game: Game, i: number) {
  const u = game.frame.units[i]
  if (u.cd) return `冷却 ${u.cd}`
  const [x, y] = game.frame.ball
  return Math.hypot(u.pos[0] - x, u.pos[1] - y) <= 500 ? '可踢球' : ''
}
