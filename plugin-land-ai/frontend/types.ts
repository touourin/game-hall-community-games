export interface ArenaGame {
  stage: 'select' | 'countdown' | 'active' | 'paused' | 'finished'
  roster: Record<string, string>
  human: number
  lineup: string[]
  names: string[]
  message: string
  countdown: number
  turn: number
  ranks: number[]
  config: { width: number; height: number; protect_radius: number; max_turns: number }
  spawns: [number, number][]
  areas: number[]
  kills: number[]
  deaths: number[]
  frame: {
    owners: string
    pos: [number, number, string][]
    trails: number[][]
    players: { out: boolean }[]
  }
}
