<script setup lang="ts">
import { computed, onBeforeUnmount, ref, watch } from 'vue'
import { ArrowDown, ArrowLeft, ArrowRight, ArrowUp, Check, Expand, Pause, Play, Shuffle, Shrink } from '@lucide/vue'
import {
  PluginButton, PluginIconButton, PluginSelect, usePluginFullscreen,
  usePluginGameActions, type ArcadeSnapshot,
} from '@game-hall/plugin-sdk'
import { avatar, colors, makeBoard } from './board'
import { useControls } from './controls'
import { status, type Game, type Frame } from './types'

const props = defineProps<{ snapshot: ArcadeSnapshot }>()
const actions = usePluginGameActions()
const game = computed(() => props.snapshot.game as unknown as Game)
const root = ref<HTMLElement | null>(null)
const canvas = ref<HTMLCanvasElement | null>(null)
const full = usePluginFullscreen(root)
const watching = computed(() => props.snapshot.viewer?.mode === 'spectator' || game.value.unit < 0)
const playing = computed(() => props.snapshot.actions.canAct && !watching.value)
const captain = computed(() => playing.value && game.value.captain)
const enabled = computed(() => playing.value && ['countdown', 'active'].includes(game.value.stage))
const paused = computed(() => game.value.stage === 'paused')
const { down, push, release, tap } = useControls(actions, enabled)
const directions = [
  { code: 'L', label: '向左', icon: ArrowLeft }, { code: 'U', label: '向上', icon: ArrowUp },
  { code: 'D', label: '向下', icon: ArrowDown }, { code: 'R', label: '向右', icon: ArrowRight },
]
const buttons = [{ code: 'main', text: '攻击', key: '空格' }, { code: 'alt', text: '丢旗', key: 'E' }]
const roles = ["一号位","二号位","三号位"]
const ally = ref('base')
const opponents = ref<string[]>([])
const pending = ref(false)
const options = computed(() => Object.entries(game.value.roster ?? {}).map(([value, label]) => ({ value, label })))
const vacant = computed(() => game.value.members.some(name => !name))

function pick(id: string) {
  if (opponents.value.includes(id)) opponents.value = opponents.value.filter(key => key !== id)
  else if (opponents.value.length < 14) opponents.value.push(id)
}

function randomize() {
  const pool = options.value.slice()
  const count = Math.max(1, opponents.value.length)
  opponents.value = Array.from({ length: count }, () => pool.splice(Math.floor(Math.random() * pool.length), 1)[0].value)
}

async function start() {
  if (!captain.value || pending.value || !opponents.value.length) return
  pending.value = true
  try {
    await actions.action('challenge', { opponents: [...opponents.value], ally: vacant.value ? ally.value : 'base' })
  } finally {
    pending.value = false
  }
}

let draw: ReturnType<typeof makeBoard> | undefined
let request = 0
let previous: Frame | undefined
let started = 0

function animate(now: number) {
  const g = game.value
  if (!draw || !g.frame) return
  const progress = g.stage === 'active' ? Math.min(1, Math.max(0, (now - started) / g.interval)) : 1
  draw(g, previous, progress)
  if (progress < 1) request = requestAnimationFrame(animate)
}

watch([canvas, game], ([el, next], [lastEl, last]) => {
  if (!el || !next.frame) {
    cancelAnimationFrame(request)
    draw = undefined
    return
  }
  if (el !== lastEl) {
    draw = makeBoard(el)
    root.value?.scrollIntoView?.({ block: 'nearest' })
  }
  // Input acknowledgements and teammate updates must not rewind a tween.
  if (el === lastEl && last?.turn === next.turn && last.stage === next.stage) return
  previous = last?.frame
  started = performance.now()
  cancelAnimationFrame(request)
  animate(started)
}, { flush: 'post' })

onBeforeUnmount(() => cancelAnimationFrame(request))
</script>

<template>
  <section ref="root" class="arena">
    <div v-if="game.stage === 'select'" class="selection">
      <aside class="panel setup">
        <div>
          <h3>我方阵容</h3>
          <p>{{ watching ? '观战中' : '点击位置换位，每人只控制一个单位。' }}</p>
        </div>
        <div class="seats">
          <button v-for="(role, i) in roles" :key="role" class="seat" :disabled="!playing || pending"
            :aria-pressed="!watching && i === game.unit" @click="actions.action('seat', { unit: i })">
            <b>{{ i + 1 }}</b>
            <span>{{ role }}</span>
            <strong>{{ !watching && game.unit === i ? '我' : game.members[i] || 'AI 补位' }}</strong>
          </button>
        </div>
        <PluginSelect v-if="vacant && captain" v-model="ally" label="补位 AI" :options="options" :disabled="pending" />
        <p>经过金旗自动拾取，带回蓝色基地得 1 分。400 回合后按分数排名。</p>
        <p>空格攻击附近敌人，攻击时不拾旗。携旗时不能攻击，按 E 放下旗子。</p>
      </aside>
      <div v-if="captain" class="panel selection-grid">
        <header>
          <div><h3>选择 AI 对手 · {{ opponents.length }} / 14</h3><p>选择 1–14 个 AI 阵营，每队三人。</p></div>
          <PluginButton compact :disabled="pending" @click="randomize"><Shuffle :size="15" /> 随机</PluginButton>
        </header>
        <div class="choices">
          <button v-for="opt in options" :key="opt.value" class="pick" :aria-pressed="opponents.includes(opt.value)"
            :disabled="pending || (opponents.length === 14 && !opponents.includes(opt.value))" @click="pick(opt.value)">
            <img :src="avatar(opt.label)" alt="" />
            <span>{{ opt.label }}</span>
            <Check v-if="opponents.includes(opt.value)" :size="14" />
          </button>
        </div>
        <PluginButton block variant="primary" :disabled="pending || !opponents.length" @click="start">
          <Play :size="16" />{{ pending ? '准备中…' : '开始实时对战' }}
        </PluginButton>
      </div>
      <div v-else class="panel waiting">
        <h3>等待队长选择对手</h3>
        <p>长按方向键或 WASD 连续移动，空格攻击，E 丢旗。</p>
      </div>
    </div>
    <div v-else-if="game.frame" class="match">
      <div class="field">
        <header>
          <strong>{{ watching ? '观战' : roles[game.unit] }} · {{ game.turn }} / 400</strong>
          <span>{{ game.score[0] }} : {{ Math.max(...game.score.slice(1)) }}{{ game.score.length > 2 ? "（最高对手）" : "" }}</span>
          <div class="tools">
            <PluginIconButton v-if="captain" :label="paused ? '继续' : '暂停'"
              @click="actions.action(paused ? 'resume' : 'pause')">
              <Play v-if="paused" :size="16" /><Pause v-else :size="16" />
            </PluginIconButton>
            <PluginIconButton v-if="full.isSupported.value" :label="full.isFullscreen.value ? '退出全屏' : '全屏'"
              @click="full.toggle()">
              <Shrink v-if="full.isFullscreen.value" :size="16" /><Expand v-else :size="16" />
            </PluginIconButton>
          </div>
        </header>
        <div class="stage">
          <canvas ref="canvas" width="1200" height="1200" aria-label="夺旗赛场" />
          <strong v-if="paused || game.countdown || game.stage === 'finished'" class="notice">
            {{ paused ? game.message || '已暂停' : game.countdown || snapshot.winReason }}
          </strong>
        </div>
        <div v-if="playing" class="controls" @contextmenu.prevent>
          <div class="dpad">
            <button v-for="dir in directions" :key="dir.code" :aria-label="dir.label" :class="dir.code"
              :aria-pressed="down.includes(dir.code)" :disabled="!enabled"
              @pointerdown.prevent="push($event, dir.code)" @pointerup="release($event.pointerId)"
              @pointercancel="release($event.pointerId)" @lostpointercapture="release($event.pointerId)"
              @click="tap($event, dir.code)">
              <component :is="dir.icon" :size="20" />
            </button>
          </div>
          <button v-for="b in buttons" :key="b.code" class="action" :aria-pressed="down.includes(b.code)"
            :disabled="!enabled"
            @pointerdown.prevent="push($event, b.code)" @pointerup="release($event.pointerId)"
            @pointercancel="release($event.pointerId)" @lostpointercapture="release($event.pointerId)"
            @click="tap($event, b.code)">
            {{ b.text }} <small>{{ b.key }}</small>
          </button>
        </div>
      </div>
      <aside class="panel stats">
        <header><h3>我方夺旗</h3><b>{{ game.score[0] }}</b></header>
        <div v-for="(role, i) in roles" :key="role" class="row" :class="{ mine: !watching && i === game.unit }">
          <img :src="avatar(game.members[i] ? ['Astra', 'Kimi', 'Grok'][i] : game.ally)" alt="" />
          <div><strong>{{ game.members[i] || game.ally }}</strong><p>{{ i + 1 }} · {{ role }} {{ status(game, i) }}</p></div>
          <b v-if="!watching && i === game.unit">我</b>
        </div>
        <h3>对手夺旗</h3>
        <div v-for="(name, i) in game.opponents" :key="name" class="row">
          <i :style="{ backgroundColor: colors[i + 1] }" />
          <span>{{ i + 1 }} · {{ name }}</span><b>{{ game.score[i + 1] }}</b>
        </div>
        <p v-if="!watching">长按方向键或 WASD 连续移动。空格攻击附近敌人，攻击时不拾旗。携旗时不能攻击，按 E 放下旗子。</p>
        <p>经过金旗自动拾取，带回蓝色基地得 1 分。400 回合后按分数排名。</p>
      </aside>
    </div>
  </section>
</template>

<style scoped src="./arena.css"></style>
