import type { ArenaGame } from './types'
export const colors: string[]
export class Board {
  constructor(canvas: HTMLCanvasElement)
  draw(frame: ArenaGame['frame'], previous: ArenaGame['frame'] | undefined,
       images: HTMLImageElement[], phase: number, now: number, human: number): void
}
