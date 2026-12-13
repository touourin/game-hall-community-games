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
  units: { pos: Point | null; hp: number; flag: number | null; respawn: number | null }[]
  board: string[]
  bases: Point[]
  spots: Point[]
  flags: Point[]
  attacks: Point[]
}

export function status(game: Game, i: number) {
  const u = game.frame.units[i]
  if (!u.pos) return `重生 ${Math.max(0, (u.respawn ?? game.turn) - game.turn)}`
  return `${u.flag != null ? '携旗 · ' : ''}${u.hp} 血`
}
