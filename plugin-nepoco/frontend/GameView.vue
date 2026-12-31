<script setup lang="ts">
import { onBeforeUnmount, ref } from 'vue'
import type { PersistentClient } from '@game-hall/plugin-sdk'
import { mountOffice } from './office.js'
import styles from './office.css?inline'

const props = defineProps<{ client: PersistentClient }>()
const frame = ref<HTMLIFrameElement>()
// The frame isolates keyboard focus and the full-viewport pixel camera from the match underneath.
const shell = `<!doctype html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<meta name="theme-color" content="#9bd9e7">
<meta name="color-scheme" content="light">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; style-src 'unsafe-inline'; img-src data:; base-uri 'none'; form-action 'none'">
<title>全员关系户</title>
<style>${styles}</style>
</head>
<body data-scene="home">
<canvas id="sky" aria-hidden="true"></canvas>
<canvas id="world" aria-label="像素办公室。轻点空地行走、点击工位工作，拖动或缩放查看场景。" tabindex="-1"></canvas>
<div id="app"></div>
<dialog id="modal" aria-labelledby="dialog-name"></dialog>
<div id="notice" role="status" aria-live="polite" hidden></div>
</body></html>`
let dispose: (() => void) | undefined
function start() {
  if (!frame.value?.contentWindow) return
  dispose?.()
  dispose = mountOffice(frame.value.contentWindow, props.client)
}
onBeforeUnmount(() => dispose?.())
</script>

<template>
  <iframe ref="frame" title="全员关系户" :srcdoc="shell" allow="clipboard-read; clipboard-write" @load="start" />
</template>

<style scoped>
iframe { display: block; width: 100%; height: 100%; border: 0; }
</style>
