// Each bot keeps its own pixel portrait even when the standings change.
const skins = {
  'gpt-6.3-astra': ['#61ecbc', '#269c86', 'visor'],
  'gpt-6-astra': ['#77ddff', '#337eaf', 'stripe'],
  'gpt-6-sol': ['#ffd35c', '#cf832c', 'patch'],
  'gemini-4carbon': ['#a994ff', '#6255bc', 'mask'],
  'gemini-4neon': ['#68bcff', '#4464c5', 'star'],
  'deepseek-4.1f': ['#769bff', '#394ab5', 'mask'],
  'sonnet-5': ['#ff9a73', '#bc604f', 'stripe'],
  'opus-5.5': ['#f9bd94', '#c97950', 'visor'],
  'glm-5.3': ['#f091c5', '#bd5488', 'star'],
  'kimi-k3': ['#dae7ff', '#859ec7', 'patch'],
  'mimo-2.6-pro': ['#d7eb7c', '#74a551', 'stripe'],
  'mystery-model': ['#ff778e', '#ad466e', 'mask'],
  'anchor-greedy': ['#f9ce76', '#ac7940', 'visor'],
  'anchor-random': ['#bbc3d7', '#646d82', 'stripe'],
  'anchor-sparring': ['#aaee60', '#59a457', 'patch'],
};
const lime = ['#c0ff63', '#70b745', 'stripe'];
const violet = ['#ae95ff', '#6951c0', 'star'];

function paintCat(canvas, [fur, shade, mark]) {
  const c = canvas.getContext('2d');
  const ink = '#101323', light = '#fff9e4';
  const rect = (color, x, y, w, h) => {
    c.fillStyle = color;
    c.fillRect(x, y, w, h);
  };
  c.clearRect(0, 0, 20, 18);
  for (const side of [0, 1]) {
    c.save();
    if (side) { c.translate(20, 0); c.scale(-1, 1); }
    rect(ink, 1, 0, 4, 8);
    rect(ink, 5, 1, 1, 7);
    rect(ink, 6, 2, 1, 6);
    rect(fur, 2, 1, 3, 7);
    rect(fur, 5, 2, 1, 6);
    rect(fur, 6, 3, 1, 5);
    rect(shade, 3, 3, 1, 4);
    rect(shade, 4, 4, 1, 3);
    rect('#ffa3a5', 3, 4, 1, 2);
    c.restore();
  }
  rect(ink, 6, 3, 8, 1);
  rect(ink, 0, 7, 20, 8);
  rect(ink, 1, 15, 18, 1);
  rect(ink, 3, 16, 14, 1);
  rect(shade, 3, 14, 14, 2);
  rect(shade, 1, 12, 18, 2);
  rect(shade, 2, 14, 16, 1);
  rect(fur, 1, 8, 18, 5);
  rect(fur, 2, 6, 16, 8);
  rect(fur, 4, 5, 12, 10);
  rect(fur, 5, 4, 10, 2);
  rect('#ffffff55', 6, 4, 8, 1);
  rect('#ffffff55', 2, 1, 2, 1);
  rect('#ffffff55', 16, 1, 2, 1);
  if (mark === 'stripe') {
    rect(shade, 7, 4, 1, 2); rect(shade, 9, 4, 2, 3); rect(shade, 12, 4, 1, 2);
  } else if (mark === 'patch') {
    rect(shade, 3, 6, 5, 5); rect(shade, 4, 5, 3, 7);
    rect(light, 8, 11, 5, 4);
  } else if (mark === 'star') {
    rect(light, 9, 4, 1, 4); rect(light, 8, 5, 3, 2);
  } else if (mark === 'mask') {
    rect(shade, 2, 7, 16, 4);
    rect(light, 8, 10, 4, 5);
  }
  for (const x of [5, 13]) {
    rect(ink, x, 8, 2, 3);
    rect(light, x, 8, 1, 1);
  }
  if (mark === 'visor') {
    rect(ink, 2, 8, 16, 1);
    for (const x of [3, 11]) {
      rect(ink, x, 8, 6, 3);
      rect(ink, x + 1, 11, 4, 1);
      rect('#c4fcff', x + 1, 9, 2, 1);
    }
  }
  rect('#ff8d88', 3, 11, 2, 1); rect('#ff8d88', 15, 11, 2, 1);
  rect(ink, 9, 11, 2, 2);
  rect(ink, 7, 12, 1, 1); rect(ink, 12, 12, 1, 1);
  rect(ink, 8, 13, 1, 1); rect(ink, 11, 13, 1, 1);
}

function portrait(skin) {
  const canvas = document.createElement('canvas');
  canvas.width = 20;
  canvas.height = 18;
  paintCat(canvas, skin);
  return canvas;
}

export function avatar(id) {
  return portrait(skins[id] || lime).toDataURL();
}

// A miniature isometric arena, drawn locally at 2× resolution.
export function drawIsland(canvas) {
  const ctx = canvas.getContext('2d');
  ctx.scale(2, 2);
  ctx.imageSmoothingEnabled = false;
  const tileTypes = {
    slate: ['#202738', '#2c354a', '#121724', '#111522'],
    green: ['#46793d', '#619947', '#284934', '#1f3d2b'],
    purple: ['#544495', '#745fbc', '#382b67', '#30245a'],
    acid: ['#bcff62', '#e2ff9b', '#7fbe41', '#639432'],
    lilac: ['#ac8cff', '#d3b9ff', '#7155bd', '#5d45a9'],
  };
  const polygon = (color, points) => {
    ctx.fillStyle = color;
    ctx.beginPath();
    for (const [x, y] of points) ctx.lineTo(x, y);
    ctx.closePath();
    ctx.fill();
  };
  function tile(x, y, kind, rise) {
    const [top, edge, left, right] = tileTypes[kind];
    ctx.save();
    ctx.translate(x, y - rise);
    polygon(left, [[-19, 0], [0, 9.5], [0, 10 + rise], [-19, rise + .5]]);
    polygon(right, [[19, 0], [0, 9.5], [0, 10 + rise], [19, rise + .5]]);
    polygon(edge, [[0, -9.5], [19, 0], [0, 9.5], [-19, 0]]);
    polygon(top, [[0, -8], [17, .5], [0, 9], [-17, .5]]);
    ctx.restore();
  }
  function glow(x, y, r, color) {
    const gradient = ctx.createRadialGradient(x, y, 0, x, y, r);
    gradient.addColorStop(0, color);
    gradient.addColorStop(1, 'transparent');
    ctx.fillStyle = gradient;
    ctx.fillRect(x - r, y - r, 2 * r, 2 * r);
  }
  const greenPath = new Set(['-2,4', '-1,4', '0,4', '1,4', '1,3', '1,2', '2,2', '3,2', '4,2', '4,3', '4,4', '4,5', '5,5']);
  const purplePath = new Set(['3,-4', '2,-4', '1,-4', '0,-4', '0,-3', '0,-2', '0,-1', '-1,-1', '-2,-1', '-3,-1', '-3,-2', '-3,-3', '-4,-3', '-5,-3', '-6,-3']);
  for (let sum = -12; sum <= 13; sum++) {
    for (let i = -16; i <= 16; i++) {
      const j = sum - i;
      const x = 360 + (i - j) * 20, y = 99 + sum * 10;
      const key = i + ',' + j;
      let kind = 'slate', rise = 0;
      if (i >= -6 && i <= -2 && j >= 1 && j <= 6 && sum > -5 && sum < 4) {
        kind = 'green'; rise = 6;
      }
      if (i >= 3 && i <= 7 && j >= -6 && j <= -1 && sum > -3 && sum < 6) {
        kind = 'purple'; rise = 6;
      }
      if (greenPath.has(key)) { kind = 'acid'; rise = 9; }
      if (purplePath.has(key)) { kind = 'lilac'; rise = 9; }
      ctx.globalAlpha = kind === 'slate' ? 0.52 : 1;
      tile(x, y, kind, rise);
    }
  }
  ctx.globalAlpha = 1;
  function mascot(x, y, skin, facing) {
    ctx.save();
    ctx.translate(x, y);
    ctx.scale(facing, 1);
    glow(0, -25, 96, skin[0] + '47');
    ctx.fillStyle = '#06091780';
    ctx.beginPath();
    ctx.ellipse(0, 1, 53, 13, 0, 0, Math.PI * 2);
    ctx.fill();
    // Curled tail, paws, and a colored band below the head.
    for (const [color, pad] of [['#101323', 3], [skin[1], 0]]) {
      ctx.fillStyle = color;
      for (const [left, top, w, h] of [[-33,-14,18,8],[-39,-23,9,14],[-44,-30,10,10]]) {
        ctx.fillRect(left - pad, top - pad, w + pad * 2, h + pad * 2);
      }
    }
    ctx.fillStyle = '#101323'; ctx.fillRect(-25, -28, 48, 30);
    ctx.fillStyle = skin[1]; ctx.fillRect(-21, -22, 40, 21);
    ctx.fillStyle = skin[0]; ctx.fillRect(-11, -15, 30, 12);
    ctx.fillStyle = '#fffbdd'; ctx.fillRect(-1, -15, 13, 12);
    for (const dx of [-23, 7]) {
      ctx.fillStyle = '#101323'; ctx.fillRect(dx, -6, 19, 12);
      ctx.fillStyle = skin[0]; ctx.fillRect(dx + 3, -4, 13, 7);
    }
    ctx.drawImage(portrait(skin), -34, -75, 80, 72);
    ctx.restore();
  }
  mascot(220, 104, lime, 1);
  mascot(520, 127, violet, -1);
  function spark(x, y, size, color) {
    ctx.fillStyle = color;
    ctx.fillRect(x - size, y - 1.5, size * 2, 3);
    ctx.fillRect(x - 1.5, y - size, 3, size * 2);
    ctx.fillRect(x - 3, y - 3, 6, 6);
  }
  spark(266, 34, 7, '#d9ff97'); spark(143, 71, 5, '#9eeb62');
  spark(467, 72, 6, '#fbde84'); spark(576, 54, 5, '#c4a7ff');
  spark(373, 131, 5, '#ffeb90'); spark(595, 144, 6, '#a992ff');
  for (const [x, y] of [[156,37],[287,58],[294,145],[426,31],[447,83],[591,38],[388,111],[547,24]]) {
    ctx.fillStyle = '#ffffff9c';
    ctx.fillRect(x, y, 3, 3);
  }
}
