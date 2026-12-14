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
  units: { pos: Point | null; hp: number; level: number; respawn: number }[]
  board: string[]
  faces: string[]
  shots: [number, number, string, number][]
  stars: Point[]
  impacts: Point[]
}

export function status(game: Game, i: number) {
  const u = game.frame.units[i]
  return u.pos ? `Lv.${u.level} · ${u.hp} 血` : `重生 ${Math.max(0, u.respawn - game.turn)}`
}
