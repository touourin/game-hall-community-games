<script setup lang="ts">
import { computed, ref, watch, onBeforeUnmount } from 'vue'
import { ArrowDown, ArrowLeft, ArrowRight, ArrowUp, Expand, Shrink, Pause, Play, Shuffle, Bomb } from '@lucide/vue'
import {
  PluginButton, PluginIconButton, PluginResultCard, PluginSelect,
  usePluginFullscreen, usePluginGameActions, type ArcadeSnapshot,
} from '@game-hall/plugin-sdk'
import { avatar, drawBanner, sprites } from './art'
import { Board, colors as playerColors } from './board'
import { useControls } from './controls'
import type { ArenaGame } from './types'

const props = defineProps<{ snapshot: ArcadeSnapshot }>()
const actions = usePluginGameActions()
const root = ref<HTMLElement | null>(null)
const banner = ref<HTMLCanvasElement | null>(null)
const canvas = ref<HTMLCanvasElement | null>(null)
const full = usePluginFullscreen(root)
const game = computed(() => props.snapshot.game as unknown as ArenaGame)
const watching = computed(() => props.snapshot.viewer?.mode === 'spectator')
const finished = computed(() => props.snapshot.phase === 'finished')
const canAct = computed(() => props.snapshot.actions.canAct && !watching.value)
const enabled = computed(() => canAct.value && ['countdown', 'active'].includes(game.value.stage))
const paused = computed(() => canAct.value && game.value.stage === 'paused')
const { press, pause, drop, release } = useControls(actions, enabled, paused)
const arrows = [
  { key: 'L', text: '向左', icon: ArrowLeft }, { key: 'U', text: '向上', icon: ArrowUp },
  { key: 'D', text: '向下', icon: ArrowDown }, { key: 'R', text: '向右', icon: ArrowRight },
]

const sizes = [2, 3, 4, 5, 6, 7, 8, 9, 10]
const size = ref(2)
const seat = ref('0')
const seats = computed(() => Array.from({ length: size.value }, (_, i) => ({
  value: String(i), label: 'P' + (i + 1),
})))
const selected = ref<string[]>([])
const needed = computed(() => size.value - 1)
const pending = ref(false)
const portraits = computed(() => {
  const ids = game.value.roster ? Object.keys(game.value.roster) : game.value.lineup
  return Object.fromEntries(ids.map(id => [id, avatar(id)]))
})

watch(banner, el => { if (el) void drawBanner(el) })
watch(size, () => {
  if (Number(seat.value) >= size.value) seat.value = '0'
  selected.value = selected.value.slice(0, needed.value)
})

function toggle(key: string) {
  const i = selected.value.indexOf(key)
  if (i >= 0) selected.value.splice(i, 1)
  else if (selected.value.length === needed.value) selected.value.splice(-1, 1, key)
  else selected.value.push(key)
}

function slot(key: string) {
  const i = selected.value.indexOf(key)
  return i < Number(seat.value) ? i + 1 : i + 2
}

function randomize() {
  const ids = Object.keys(game.value.roster)
  const picks: string[] = []
  while (picks.length < needed.value && ids.length) {
    picks.push(...ids.splice(Math.floor(Math.random() * ids.length), 1))
  }
  selected.value = picks
}

async function challenge() {
  if (!canAct.value || pending.value || selected.value.length !== needed.value) return
  pending.value = true
  try {
    await actions.action('challenge', { opponents: [...selected.value], seat: Number(seat.value) })
  } finally {
    pending.value = false
  }
}

let board: Board | undefined
let images: HTMLImageElement[] = []
let previous: ArenaGame['frame'] | undefined
let animation = 0
let movedAt = 0

function paint(now: number) {
  const g = game.value
  if (!board || !g.frame) return
  const phase = g.stage === 'active' ? Math.min(1, Math.max(0, (now - movedAt) / 115)) : 1
  board.draw(g.frame, previous, images, phase, now, g.human)
  if (g.stage === 'active' || phase < 1) animation = requestAnimationFrame(paint)
}

watch([canvas, game], ([el, current], [, old]) => {
  cancelAnimationFrame(animation)
  if (!el || !current.frame) {
    board = undefined
    return
  }
  if (!board) {
    board = new Board(el)
    images = sprites(current.lineup)
    const instance = board
    void Promise.allSettled(images.map(img => img.decode())).then(() => {
      if (board === instance && game.value.stage !== 'active') paint(performance.now())
    })
  }
  if (old?.turn !== current.turn) {
    previous = old?.frame
    movedAt = performance.now()
  }
  paint(performance.now())
}, { flush: 'post' })
onBeforeUnmount(() => { board = undefined; cancelAnimationFrame(animation) })

function stats(i: number) {
  const g = game.value
  if (finished.value) return g.points[i].toFixed(2) + ' 分'
  const player = g.frame.players[i]
  if (!player.alive) return '已淘汰'
  return '炸弹 ' + g.frame.bombs.filter(b => b.owner === i).length + '/' + g.config.capacity + ' · 破箱 ' + player.crates
}

function push(event: PointerEvent, direction: string) {
  if (event.button !== 0) return
  const button = event.currentTarget as HTMLElement
  button.setPointerCapture(event.pointerId)
  press(direction, event.pointerId)
}

const canDrop = computed(() => {
  const g = game.value
  const p = g.frame?.players[g.human]
  return p?.alive && !g.frame.bombs.some(b => b.x === p.x && b.y === p.y)
    && g.frame.bombs.filter(b => b.owner === g.human).length < g.config.capacity
})
</script>

<template>
  <section ref="root" class="arena">
    <div v-if="game.stage === 'select'" class="selection">
      <aside class="setup">
        <canvas ref="banner" class="banner" width="1360" height="400" aria-hidden="true" />
        <div class="settings">
          <h3>对战人数</h3>
          <div class="sizes">
            <button v-for="n in sizes" :key="n" :aria-pressed="size === n"
              :disabled="!canAct || pending" @click="size = n">{{ n }}</button>
          </div>
          <PluginSelect v-model="seat" label="我的席位" :options="seats" :disabled="!canAct || pending" />
          <p>在随机迷宫中放弹破箱，避开十字火焰与缩圈。木箱挡住当轮火焰，原格下一轮仍有残火。按生存分和击杀分排名。</p>
        </div>
      </aside>
      <div class="chooser">
        <header>
          <h3>选择 AI 对手 <span>{{ selected.length }} / {{ needed }}</span></h3>
          <PluginButton compact :disabled="!canAct || pending" @click="randomize">
            <Shuffle :size="15" /> 随机
          </PluginButton>
        </header>
        <div class="grid">
          <button v-for="(label, key) in game.roster" :key="key" class="pick" :disabled="!canAct || pending"
            :aria-pressed="selected.includes(key)" @click="toggle(key)">
            <img :src="portraits[key]" alt="" />
            <span>{{ label }}</span>
            <small v-if="selected.includes(key)">P{{ slot(key) }}</small>
          </button>
        </div>
        <PluginButton v-if="!watching" block variant="primary" :disabled="!canAct || pending || selected.length !== needed"
          @click="challenge"><Play :size="16" />{{ pending ? '准备中…' : selected.length === needed ? '开始实时对战' : '还需选择 ' + (needed - selected.length) + ' 个 AI' }}</PluginButton>
        <p v-else>等待玩家选择对手</p>
      </div>
    </div>

    <div v-else class="match">
      <div class="board-column">
        <header>
          <strong>{{ finished ? '已结束' : watching ? '观战中' : game.stage === 'paused' ? '已暂停' : '实时对战' }}</strong>
          <span>回合 {{ game.turn }} / {{ game.config.max_turns }}</span>
          <PluginIconButton v-if="full.isSupported.value" :label="full.isFullscreen.value ? '退出全屏' : '全屏'" @click="full.toggle()">
            <Shrink v-if="full.isFullscreen.value" :size="16" /><Expand v-else :size="16" />
          </PluginIconButton>
        </header>
        <div class="map">
          <canvas ref="canvas" width="1280" height="1280" aria-label="炸弹人地图" />
          <strong v-if="game.countdown || game.stage === 'paused'" class="notice">{{ game.countdown || '已暂停' }}</strong>
        </div>
        <div v-if="!watching && !finished" class="pad">
          <button v-for="a in arrows" :key="a.key" :aria-label="a.text" :disabled="!enabled || !game.frame.players[game.human].alive"
            @pointerdown.prevent="push($event, a.key)" @lostpointercapture="release($event.pointerId)"
            @click="!$event.detail && actions.rapidAction('input', { direction: a.key, tap: true })">
            <component :is="a.icon" :size="19" />
          </button>
          <button :disabled="!enabled || !canDrop" aria-label="放弹" @click="drop"><Bomb :size="18" /> 放弹</button>
          <button @click="pause" :aria-label="paused ? '继续' : '暂停'">
            <Play v-if="paused" :size="18" /><Pause v-else :size="18" />
          </button>
        </div>
        <p class="hint" role="status">{{ game.message || (watching ? '' : '方向键 / WASD 移动 · 空格放弹 · P 暂停') }}</p>
      </div>
      <aside class="scores">
        <PluginResultCard v-if="finished" eyebrow="本局结算" :title="'第 ' + game.ranks[game.human] + ' 名'"
          :description="snapshot.winReason" :can-restart="!watching && snapshot.actions.canRestart"
          restart-label="再来一局" :tone="snapshot.winnerPlayerIds.includes(snapshot.self.id) ? 'success' : 'neutral'"
          @restart="actions.restart()" />
        <div class="standings">
          <div v-for="(id, i) in game.lineup" :key="id" class="row" :style="{ '--seat': playerColors[i] }">
            <img :src="portraits[id]" alt="" />
            <div>
              <strong><b>P{{ i + 1 }}</b> {{ !watching && i === game.human ? '我' : game.names[i] }}</strong>
              <p>{{ stats(i) }}</p>
            </div>
            <span v-if="finished">第 {{ game.ranks[i] }} 名</span>
          </div>
        </div>
      </aside>
    </div>
  </section>
</template>

<style scoped src="./arena.css"></style>
