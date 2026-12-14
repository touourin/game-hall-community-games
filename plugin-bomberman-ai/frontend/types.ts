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
  config: { size: number; max_turns: number; capacity: number; shrink_start: number; shrink_every: number }
  points: number[]
  frame: {
    turn: number
    board: string[]
    players: { alive: boolean; x: number; y: number; crates: number }[]
    bombs: { owner: number; x: number; y: number; explode_at: number }[]
    flames: number[][]
  }
}
