import { createOffice } from './art.js'

export function mountOffice(window, client) {
const {document, performance, navigator, Event, FormData}=window;
const matchMedia=window.matchMedia.bind(window);
const getSelection=window.getSelection.bind(window);
const setTimeout=window.setTimeout.bind(window),clearTimeout=window.clearTimeout.bind(window);
let running=true,frameId,offset=performance.timeOrigin;
const now=()=>performance.now()+offset;
// Controls, icons and feedback
const $ = (query, root=document) => root.querySelector(query);
const all = (query, root=document) => Array.from(root.querySelectorAll(query));
const app = $('#app'), modal = $('#modal'), sky = $('#sky'), world = $('#world');
const esc = value => String(value ?? '').replace(/[&<>"']/g, char => ({'&':'&amp;', '<':'&lt;', '>':'&gt;', '"':'&quot;', "'":'&#39;'})[char]);
const clamp = (n,min,max) => Math.max(min,Math.min(max,n));
const reduced = matchMedia('(prefers-reduced-motion: reduce)');
const iconPaths = {
  back:'M10 5 3 12l7 7M3 12h18', arrow:'M14 5l7 7-7 7M3 12h18', left:'m15 5-7 7 7 7', right:'m9 5 7 7-7 7', down:'m5 9 7 7 7-7', close:'M5 5l14 14M19 5 5 19', tick:'M3 12l6 6L21 6',
  plus:'M12 4v16M4 12h16', minus:'M4 12h16', focus:'M3 9V4h6m6 0h6v5M3 15v5h6m6 0h6v-5M12 9a3 3 0 1 0 .1 0',
  reset:'M4 5v6h6M4 11a8.4 8.4 0 1 1 2.3 7.2', edit:'m4 15-1 6 6-1L21 8l-5-5L4 15Zm9-9 5 5', user:'M16 8a4 4 0 1 1-8 0 4 4 0 0 1 8 0ZM4 21v-2a5 5 0 0 1 5-5h6a5 5 0 0 1 5 5v2', users:'M13 8a4 4 0 1 1-8 0 4 4 0 0 1 8 0ZM2 20v-1a5 5 0 0 1 5-5h4a5 5 0 0 1 5 5v1M16 4q7 3 0 8m2 3q4 1 4 5',
  mail:'M2 5h20v14H2ZM3 6l9 7 9-7', copy:'M8 8h12v13H8zM4 16H3V3h12v1', info:'M22 12a10 10 0 1 1-20 0 10 10 0 0 1 20 0ZM12 11v6m0-10h.01',
  dice:'M3 6 18 2l4 16-16 4L2 6ZM7 9h.01M12 12h.01M17 15h.01M15 7h.01M9 17h.01',
  help:'M22 12a10 10 0 1 1-20 0 10 10 0 0 1 20 0ZM9 9a3 3 0 1 1 5 2l-2 2v1M12 17h.01',
};
function ico(id,size=20){
  return `<svg width="${size}" height="${size}" class="icon" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.3" stroke-linejoin="round" stroke-linecap="round" aria-hidden="true"><path d="${iconPaths[id]}"/></svg>`;
}
const pixels = {
  pad:['...iiiiiiiiii...', '..itttttttttti..','.ityyyyyyyyyyyi.','.ityyiiiyyyrryi.','.ityiyiyiyyrryi.','.ityyiiiyyggyyi.','.ityyyyyyyggyyi.','.iyyyiiiiiiiyyi.','iyyyi......iyyyi','irri........irri','.ii..........ii.'],
  heart:['.iii..iii.','itrrrirrri','itrrrrrrri','irrrrrrrri','.irrrrroi.','..irrroi..','...iroi...','....ii....'],
  mail:['.iiiiiiiiiiiiii.','iyyyyyyyyyyyyyyi','itittttttttttiti','ittittttttttitti','itttittttttittti','ittttitttrrrrtti','itttttirrrtrrrti','itttyttirrrrriti','ittyttttirrroiyi','ityttttttirioyyi','iyyyyyyyyyyyyyyi','.iiiiiiiiiiiiii.'],
  office:['.....iiiiiii....','....ibbbbbbi....','..iiitttttti....','..ittibibiti....','..itbitttttiiii.','..ittibibitittii','..itbitttttibiti','..ittibibitittii','..itbitttttibiti','..ittiggggitttii','..ibbiiggiibbbii','.iiiiiiiiiiiiiii'],
  coin:['...iiii...','..iyyyyi..','.iytttyoi.','iytyyyiyoi','iytyiyyoyi','iytyiyyoyi','iytyiyyoyi','.iyyyoyoi.','..iooooi..','...iiii...'],
  mug:['.....t...t....','....t...t.....','.....t...t....','..............','..iiiiiiiii...','.ittttttttti..','.ioooooooooii.','.itrrrrrrritti','.itrrrrrrri.ii','.itrrrrrrriii.','..iooooooi....','...iiiiii.....','.iyyyyyyyyyi..','..iiiiiiiii...'],
  monitor:['.iiiiiiiiiiii.','itttttttttttti','itibbbbbbbbiti','itibbbbtbbbiti','itibbbtbbbbiti','itibbbbbbbbiti','itiiiiiiiiiiti','iyyyyyyyyyyggi','.iiiiiiiiiiii.','.....iyyi.....','...iittttii...','...iiiiiiii...'],
  play:['ii.......','itii.....','ittyii...','itttyyii.','ittttyyyi','itttyyii.','ittyii...','itii.....','ii.......']
};
function pix(name,w=28){
  const rows=pixels[name], cs={i:'#193e3f',t:'#fff9dc',y:'#ffcf55',o:'#d8873e',r:'#f36e50',g:'#45ae80',b:'#68b3c2'};
  const shape={};
  rows.forEach((row,y)=>[...row].forEach((x,i)=>{if(cs[x])shape[x]=(shape[x]||'')+`M${i} ${y}h1v1h-1z`}));
  return `<svg class="pixel-icon" width="${w}" height="${Math.round(w*rows.length/rows[0].length)}" viewBox="0 0 ${rows[0].length} ${rows.length}" aria-hidden="true" shape-rendering="crispEdges">${Object.keys(shape).map(x=>`<path d="${shape[x]}" fill="${cs[x]}"/>`).join('')}</svg>`;
}
function btn(action,content,cls='quiet',label='',extra=''){
  return `<button type="button" class="${cls}" data-act="${action}" ${label?`aria-label="${esc(label)}"`:''} ${extra}>${content}</button>`;
}
function tiny(action,icon,label,style=''){
  return btn(action,ico(icon),'square '+style,label,`title="${esc(label)}"`);
}
let toastTimer;
function toast(message){
  const n=$('#notice'); clearTimeout(toastTimer);
  (modal.open?modal:document.body).append(n);
  n.hidden=false; n.textContent=message;
  toastTimer=setTimeout(()=>{n.hidden=true},2700);
}

// Character layers and animation
const names={
  hair:['碎发','短卷','马尾','齐肩','丸子头'],
  dye:['墨蓝','栗棕','姜橙','银白','雾紫','莓红'],
  skin:['瓷白','暖杏','小麦','蜜糖','棕褐','深棕'],
  coat:['夹克','卫衣','衬衫','背带裤'],
  cloth:['松绿','海蓝','柿红','琥珀','丁香','浅青']
};
const palette={
  dye:[['#27304a','#3c4863','#5d7490','#8bacb8'],['#552f31','#784339','#a15c41','#d08959'],['#9a452a','#d8692e','#f7923e','#ffd06a'],['#89899a','#bcb9bf','#e4dbcd','#fff1d3'],['#5d4675','#8969a4','#b08bcc','#e5badc'],['#793445','#b04a52','#e57766','#ffb180']],
  skin:[['#df9374','#f4c09f','#ffe0bd'],['#df875b','#ffbf8b','#ffda9e'],['#a15640','#bf7048','#e59960'],['#813c32','#a95735','#cc7947'],['#623533','#85462f','#ae6038'],['#45232b','#663936','#905440']],
  cloth:[['#254845','#326052','#468069','#80ac81'],['#1b3860','#2f5e99','#518edf','#8bbffa'],['#762c34','#bc4939','#ee6847','#ffab69'],['#864021','#be6d2c','#f4ac32','#ffe080'],['#4b355c','#715790','#9e7abb','#d6a4ed'],['#2c5963','#3b8e99','#60c7ca','#acebd6']]
};
const defaultLook = {hair:0,dye:3,skin:1,coat:0,cloth:0};
const looks = [
  defaultLook,
  {...defaultLook,hair:2,dye:0,coat:1,cloth:2,skin:0},
  {...defaultLook,hair:1,dye:1,coat:3,cloth:3,skin:2},
  {...defaultLook,hair:3,dye:4,coat:2,cloth:1}
];
function makeCanvas(w,h){
  const c=document.createElement('canvas'); c.width=w; c.height=h;return c;
}
function pixelContext(c){
  const g=c.getContext('2d');g.imageSmoothingEnabled=false;return g;
}
function box(g,x,y,w,h,color){ g.fillStyle=color;g.fillRect(Math.round(x),Math.round(y),w,h); }
function poly(g,pts,color){
  g.fillStyle=color;g.beginPath();for(const [x,y] of pts)g.lineTo(x,y);g.closePath();g.fill();
}
function blot(g,x,y,lines,colors){
  for(let i=0;i<lines.length;i++) for(let j=0;j<lines[i].length;j++){
    const key=lines[i][j]; if(colors[key])box(g,x+j,y+i,1,1,colors[key]);
  }
}
const Office=createOffice(window,sky,world,palette,pixelContext,now);
function head(look,cls='',type='head'){
  const dim=type==='coat'?'width="46" height="31"':'width="68" height="68"';
  return `<canvas class="portrait ${cls}" ${dim} data-image="${type}" data-look="${esc(JSON.stringify(look))}" aria-hidden="true"></canvas>`;
}
function renderPortraits(root){
  for(const cv of all('canvas[data-look]',root))Office.portrait(cv,JSON.parse(cv.dataset.look),cv.dataset.image);
}
function cloud(g,x,y,scale=1){
  g.save();g.translate(x,y);g.scale(scale,scale);
  const fill='#fff9e7', shade='#d2f1f0';
  for(const [a,b,w,h] of [[0,10,54,3],[5,8,44,3],[8,5,11,4],[17,4,20,4],[20,1,11,3],[23,0,5,1],[36,6,8,2],[52,12,6,1]])box(g,a,b,w,h,fill);
  for(const [a,b,w,h] of [[3,12,46,2],[19,11,16,1],[23,10,10,1],[37,9,7,3],[33,11,13,1],[54,12,4,1],[61,12,2,1]])box(g,a,b,w,h,shade);
  g.restore();
}
function titleArt(canvas){
  const g=pixelContext(canvas);
  const outline='#183d42',cream='#fff9df',yellow='#ffcb4b';
  const shapes=[
    [[10,0,5,5],[8,2,4,3],[6,4,4,3],[3,6,5,3],[0,8,5,3],[13,2,4,3],[15,4,4,3],[17,6,5,3],[20,8,5,3],[6,10,13,3],[11,12,3,11],[4,15,17,3],[1,21,23,3]],
    [[4,1,17,3],[4,3,3,4],[18,3,3,4],[4,6,17,3],[2,11,21,3],[2,13,3,7],[20,13,3,7],[11,16,3,4],[9,18,4,3],[6,20,5,3],[1,22,7,3],[14,19,4,3],[17,21,5,3],[21,22,3,3]],
    [[5,0,3,3],[7,2,3,3],[17,0,3,3],[15,2,3,3],[2,6,21,3],[11,7,3,8],[0,12,25,3],[9,15,4,3],[7,17,4,3],[4,19,5,3],[0,21,6,3],[13,15,4,3],[15,17,4,3],[17,19,5,3],[20,21,5,3]],
    [[15,0,7,2],[8,1,9,2],[2,2,8,2],[7,4,3,2],[5,5,3,2],[3,7,10,2],[17,4,3,2],[14,6,4,2],[11,8,5,2],[8,10,5,2],[5,12,5,2],[1,14,12,2],[13,13,9,2],[17,10,3,2],[19,11,3,3],[21,13,3,3],[11,15,3,9],[8,22,5,3],[5,17,4,2],[3,19,4,2],[0,21,5,2],[16,17,4,2],[18,19,4,2],[20,21,5,2]],
    [[9,0,4,3],[11,2,4,2],[4,5,19,3],[4,8,3,9],[20,8,3,8],[4,13,18,3],[3,16,4,4],[2,19,3,3],[0,21,4,3]]
  ];
  const glyphs=[[0,8,4],[1,37,4],[2,4,35],[3,33,35],[4,62,35]];
  const layer=(dx,dy,border,tone)=>{
    for(const [index,x,y] of glyphs)for(const [a,b,w,h] of shapes[index]){
      box(g,x+a+dx-border,y+b+dy-border,w+2*border,h+2*border,typeof tone==='string'?tone:tone[index<2?0:1]);
    }
  };
  layer(0,3,2,outline);layer(0,0,2,outline);layer(0,1,2,outline);
  layer(0,2,0,['#80b7a9','#c97635']);layer(0,1,0,['#b7dcd0','#ff9844']);layer(0,0,0,[cream,yellow]);
  const p={i:outline,t:cream,o:'#dc6337',r:'#f88247',y:yellow,b:'#975036'};
  g.save();g.translate(62,2);g.scale(2,2);blot(g,0,0,pixels.mug,p);g.restore();
  const mark=['...i...','..iyi..','.iytyi.','iytttyi','.iytyi.','..iyi..','...i...'];
  blot(g,0,3,mark,p);blot(g,85,20,mark,p);
  box(g,87,5,1,5,cream);box(g,85,7,5,1,cream);
}
const studio=makeCanvas(180,180);
function buildStudio(){
  const g=pixelContext(studio);
  box(g,0,0,180,180,'#3c665f');
  Office.studioBackground(g);
  box(g,0,0,180,106,'#a2e5ee30');
  cloud(g,18,38,.58);cloud(g,139,26,.6);
  for(const x of [19,59,117,158]){
    box(g,x,0,4,106,'#436a71');box(g,x+1,0,2,106,'#7b9995');box(g,x+3,0,1,106,'#eee6ba');
  }
  for(let x=-25;x<180;x+=90){
    poly(g,[[x,0],[x+18,0],[x-22,99],[x-40,99]],'#f4fbf129');
    poly(g,[[x+22,0],[x+25,0],[x-15,99],[x-18,99]],'#f4fbf129');
  }
  box(g,0,91,180,2,'#578494');box(g,0,94,180,1,'#d4ede1');box(g,0,99,180,2,'#f7e4af');box(g,0,101,180,3,'#995a38');
  box(g,0,104,180,22,'#9cbbad');box(g,0,105,180,18,'#c4d4be');box(g,0,123,180,2,'#426a64');
  box(g,0,126,180,54,'#e5ac70');
  for(let i=0;i<6;i++){
    const y=126+i*10;
    box(g,0,y,180,1,'#b87848');box(g,0,y+1,180,1,'#f3cb86');
    for(let x=(i%2)*22-8;x<180;x+=48){
      box(g,x,y+1,1,9,'#c98c55');box(g,x+4,y+3,9,1,'#d69c58');box(g,x+14,y+4,16,1,'#edbd7a');
    }
  }
  poly(g,[[0,126],[41,126],[126,180],[40,180]],'#ffea9c57');
  poly(g,[[53,126],[98,126],[179,180],[142,180]],'#ffea9c4f');
  Office.drawBackdropPlants(g);
  const rug=['#9d5634','#e5844c','#ffe8a2','#e7945b','#e4975f'];
  for(let i=0;i<5;i++){
    g.fillStyle=rug[i];g.beginPath();g.ellipse(90,149,48-i*2,14-i,0,0,Math.PI*2);g.fill();
  }
  for(let j=0;j<4;j++){box(g,0,j*4,180,3,'#edc87f');box(g,0,j*4+2,180,2,'#b8804a')}
  for(const x of [13,165]){box(g,x,0,1,22,'#6f523d');box(g,x-1,20,3,5,'#885237')}
  box(g,0,16,180,2,'#95633e44');
}
function paintStudio(t){
  const cv=$('#studio');if(!cv)return;
  const width=Math.max(180,Math.round(180*cv.clientWidth/Math.max(1,cv.clientHeight)));
  if(cv.width!==width)cv.width=width;
  const g=pixelContext(cv);g.save();
  if(width===180)g.drawImage(studio,0,0);
  else{
    const extra=width-180,offset=Math.round(extra/2);
    g.drawImage(studio,0,0,45,180,0,0,45,180);
    g.drawImage(studio,45,0,90,180,45,0,90+extra,180);
    g.drawImage(studio,135,0,45,180,width-45,0,45,180);
    g.translate(offset,0);
  }
  Office.studioHero(g,draft,rotation,pose,reduced.matches?.5:t/1000);
  g.restore();
}

// Only the hall supplies identity and durable progress.
const day=()=>new Date(now()+8*3600000).toISOString().slice(0,10);
const random=n=>Math.floor(Math.random()*n);
const normalize=s=>String(s||'').trim().replace(/\s+/gu,' ');
let db,current,ready=false,scene='home',draft={...defaultLook},pose='idle',rotation=0;
let pageType='choose',companySource='',joinPreview='',openPanel='',accountChoice='';
const me=()=>db.users[current];
const company=()=>db.companies[me()?.last];
const own=()=>company()?.owner===current;
const companyIds=()=>Object.keys(db.companies).filter(k=>db.companies[k].members.includes(current));
function here(uid){
  const u=db.users[uid];
  return u?.last===me().last ? u.pos : null;
}
function resumeCompany(){
  const c=company();
  return me()?.look && c?.members?.includes(current) ? c : null;
}
function enterGame(){
  if(!me().look){draft={...defaultLook};rotation=0;pose='idle';toScene('creator');return}
  if(!resumeCompany())return goCompanies('choose',false);
  toScene('office');
}
function reserved(p,index,t){
  return p.seat===index||p.leaving===index&&p.release>t;
}

let reading=false;
async function readCards(){
  if(reading||!me().unread||scene!=='office'||document.hidden)return;
  reading=true;
  try{
    const count=await client.command('read');
    if(count&&running){showHearts(current);toast('你收到了 '+count+' 张好人卡')}
  }catch{
    // Another active tab may have acknowledged the cards already.
  }finally{reading=false}
}
document.addEventListener('visibilitychange',()=>{heldKey='';intent=null;if(!document.hidden)readCards()});
function receive(state,serverTime){
  const old=db,previous=old?.users[current];
  offset=serverTime-performance.now();
  db=state;current=db.current;dirty=true;
  if(!old)return;
  if(me().name!==previous.name)updateIdentity();
  if(me().last!==previous.last){
    if(scene==='office'||companySource==='office'||(!pending&&scene==='company'))enterGame();
    else if(scene==='home')view();
    return;
  }
  if(scene==='home'&&!!previous.look!==!!me().look)view();
  if(scene==='creator'&&me().look&&!pending)enterGame();
  if(scene!=='office')return;
  const newcomer=company().members.find(k=>!old.companies[me().last]?.members.includes(k));
  if(newcomer)toast(db.users[newcomer].name+' 加入了公司');
  if(me().pos.at!==previous.pos.at && !moving){
    intent=null;
    if(modal.open)closeModal();
  }
  updateOfficeBar();
  if(!pending)refreshPanel();
  if(me().unread)readCards();
}

// Entry, creation and company views
function identity(){
  const u=me();
  return btn('account',`${u.look?head(u.look,'mini'):ico('user',18)}<span class="user-name">${esc(u.name)}</span>${ico('down',15)}`,'account-link','大厅账号');
}
function header(title=''){
  const home=scene==='home';
  const left=home?`<button class="brand" data-act="home" aria-label="返回社区游戏">${pix('pad',35)}<span>本体大厅</span><i></i><b>社区游戏</b></button>`:btn('back',`${ico('back',18)}<span>${esc(title||'社区游戏')}</span>`,'outline back');
  return `<header class="top">${left}<div class="toolbar"><div data-identity>${identity()}</div>${tiny('help','help','玩法说明','outline')}</div></header>`;
}
function updateIdentity(){
  for(const node of all('[data-identity]')){node.innerHTML=identity();renderPortraits(node)}
  for(const node of all('[data-name]'))node.textContent=me()?.name||'';
}
function coverPage(){
  const c=resumeCompany();
  const label=!me()?.look?'进入游戏':c?'继续游戏':'选择公司';
  return `${header()}
    <main class="hero">
      <div class="headline">
        <h1><canvas id="logo" width="92" height="66" aria-hidden="true"></canvas><span class="sr">全员关系户</span></h1>
        <div class="ribbon" lang="en"><i></i>NEPO &amp; CO.<i></i></div>
        ${c?`<p class="last-company">上次所在 · ${esc(c.name)}</p>`:''}
        ${btn('play',`${pix('play',23)}<span>${label}</span>${ico('right',20)}`,'primary start')}
        <div class="player-count">${ico('users',18)}<b>1–4 人</b><i></i><span>邀请码加入</span></div>
      </div>
    </main>
    <footer class="home-footer"><span><em></em>已连接大厅</span><span>进度自动保存</span></footer>`;
}
function steps(i){
  return `<div class="steps" aria-label="第 ${i} 步，共两步"><span class="${i===1?'active':'finish'}"><b>${i===1?'1':ico('tick',15)}</b>创建角色</span><i></i><span class="${i===2?'active':''}"><b>2</b>选择公司</span></div>`;
}
function selection(key,label){
  const sw=palette[key];
  return `<section class="edit-group ${key}"><h3>${label}</h3>
    <div class="choices ${sw?'colors':'styles'}" role="group" aria-label="${label}">${names[key].map((name,index)=>{
      const chosen=draft[key]===index;
      const style=sw?`style="--dye:${sw[index][key==='skin'?2:1]};--lite:${sw[index][2]};--dark:${sw[index][0]};--check:${(key==='skin'&&index<4)||(index===3&&key!=='skin')?'#244145':'#fffbdf'}"`:'';
      const body=sw?`<i>${ico('tick',17)}</i>`:`${head({...draft,[key]:index},'choice-pic',key==='coat'?'coat':'head')}<span>${name}</span>`;
      return btn('pick',body,'option',label+' · '+name,`aria-pressed="${chosen}" data-slot="${key}" data-index="${index}" title="${name}" ${style}`);
    }).join('')}</div></section>`;
}
function choiceGrid(){
  return [['hair','发型'],['dye','发色'],['skin','肤色'],['coat','服装'],['cloth','衣色']].map(([key,title])=>selection(key,title)).join('');
}
function creatorPage(){
  return `${header()}<main class="centred">
  <div class="creator wrap">
    ${steps(1)}
    <section class="card creator-card">
      <div class="preview">
        <div class="mirror"><canvas id="studio" width="180" height="180" aria-label="角色外观预览"></canvas>
          <span class="name-tag" data-name>${esc(me().name)}</span>
          ${tiny('turnLeft','left','向左转','rotate left')}${tiny('turnRight','right','向右转','rotate right')}
        </div>
        <div class="motions" role="group" aria-label="动作预览">${['站立','行走','工作'].map((label,i)=>btn('pose',label,'pose','',`aria-pressed="${pose===['idle','walk','work'][i]}" data-index="${i}"`)).join('')}</div>
      </div>
      <div class="controls">
        <div class="row title-row"><h1>创建角色</h1><div class="toolbar">${btn('random',ico('dice',19)+'随机搭配','pill')}${tiny('restore','reset','还原默认搭配','pill')}</div></div>
        <p class="sub">角色名与大厅昵称同步</p>
        <div class="pick-group" id="choices">${choiceGrid()}</div>
        ${btn('saveLook',`确认创建 ${ico('arrow',21)}`,'primary wide')}
      </div>
    </section>
  </div></main>`;
}
function updateChoices(focus){
  const host=$('#choices');host.innerHTML=choiceGrid();renderPortraits(host);paintStudio(performance.now());
  if(focus)$(`[data-slot="${focus}"][aria-pressed="true"]`,host)?.focus({preventScroll:true});
}
function companyPage(){
  const create=pageType==='create',join=pageType==='join';
  const user=me(),ownerMenu=companySource==='office';
  let content;
  if(!create&&!join){
    content=`<div class="company-lead">${head(user.look,'id-photo')}<h1>选择公司</h1>
      <p><strong data-name>${esc(user.name)}</strong>，想从哪里开始？</p></div>
      <div class="path-options">
        ${btn('newCompany',`<canvas data-stamp="company" width="126" height="76"></canvas><strong>创建公司 ${ico('right',19)}</strong><span>拥有自己的 4 人办公室</span>`,'path start-company')}
        ${btn('joinCompany',`<canvas data-stamp="mail" width="126" height="76"></canvas><strong>加入公司 ${ico('right',19)}</strong><span>用邀请码找到同事</span>`,'path find-company')}
      </div>`;
  }else{
    const explain=create?'公司成立后，你可以邀请 3 位同事。':'填写创建者发来的 6 位邀请码。';
    content=`<div class="row inline-heading">${tiny('chooseAgain','left',ownerMenu?'返回办公室':'返回选择','small-back')}<h1>${create?'创建公司':'加入公司'}</h1><span></span></div>
      <canvas class="stamp" data-stamp="${create?'company':'mail'}" width="126" height="76"></canvas>
      <p class="description">${explain}</p>
      <form id="company-form">
        <label for="company-field">${create?'公司名称':'邀请码'}</label>
        <div class="input-row">
          <input id="company-field" name="company" autocomplete="off" spellcheck="false" ${create?'maxlength="36" placeholder="例如，白日梦工作室"':'class="code-input" maxlength="12" autocapitalize="characters" placeholder="输入邀请码"'} required>
          ${create?'':btn('paste','粘贴','text-button')}
        </div>
        ${join?'<div id="company-check" aria-live="polite"></div>':''}
        <div class="error" role="alert" hidden></div>
        <button class="primary wide" type="submit">${create?'创建并进入':'查看公司'} ${ico('arrow')}</button>
      </form>`;
  }
  return `${header(ownerMenu?'返回办公室':'社区游戏')}<main class="centred">
    <div class="wrap company-wrap ${create||join?'form-wrap':''}">${ownerMenu?'':steps(2)}
      <section class="card company-card">${content}</section>
    </div></main>`;
}
function paintStamps(){
  for(const cv of all('[data-stamp]')){
    const g=pixelContext(cv);
    if(cv.dataset.stamp==='company'){
      g.fillStyle='#54684833';g.beginPath();g.ellipse(63,64,54,8,0,0,Math.PI*2);g.fill();
      Office.deskStamp(g);
    }else{
      g.fillStyle='#58669130';g.beginPath();g.ellipse(63,66,42,5,0,0,Math.PI*2);g.fill();
      g.save();g.translate(24,10);g.scale(5,5);
      blot(g,0,0,pixels.mail,{i:'#284050',t:'#fff9e4',y:'#ffc858',r:'#e65a46',o:'#b24730'});g.restore();
    }
    for(const [x,y] of [[21,15],[105,29],[96,8]]){
      box(g,x+2,y,2,7,'#fff7dc');box(g,x,y+2,6,2,'#fff7dc');
    }
  }
}
function goCompanies(tab='choose',fromOffice=scene==='office'){
  closeModal();companySource=fromOffice?'office':'';pageType=tab;joinPreview='';toScene('company');
  if(tab!=='choose'&&window.innerWidth>700)$('#company-field')?.focus({preventScroll:true});
}
function view(){
  document.body.dataset.scene=scene;
  app.innerHTML=scene==='home'?coverPage():scene==='creator'?creatorPage():scene==='company'?companyPage():officePage();
  document.title=({home:'社区游戏',creator:'创建角色',company:({create:'创建公司',join:'加入公司',choose:'选择公司'})[pageType],office:company()?.name})[scene]+' · 全员关系户';
  if(scene==='home')titleArt($('#logo'));
  if(scene==='creator')paintStudio(performance.now());
  if(scene==='company')paintStamps();
  if(scene==='office')updateOfficeBar();
  renderPortraits(app);
}
function showError(message){
  const area=$('.error',modal.open?modal:app);
  if(!area)return toast(message);
  area.hidden=false;area.textContent=message;
}
function closeModal(){
  const message=$('#notice');
  if(message?.parentElement===modal)document.body.append(message);
  if(modal.open)modal.close();
  openPanel='';modal.replaceChildren();
}
function panel(type,title,body,cls=''){
  if($('#notice')?.parentElement===modal)document.body.append($('#notice'));
  openPanel=type;modal.className='card dialog '+cls;
  modal.innerHTML=`<div class="row dialog-title"><h2 id="dialog-name">${title}</h2>${tiny('close','close','关闭','close')}</div>${body}`;
  renderPortraits(modal);
  if(!modal.open)modal.showModal();
  modal.scrollTop=0;
}
function accountPanel(){
  const u=me();
  panel('account','大厅账号',`
  <div class="summary-box"><div class="thumb">${u.look?head(u.look,'userpic'):ico('user',28)}</div>
  <div class="stack"><strong>${esc(u.name)}</strong><span>${u.look?'已创建角色 · 加入 '+companyIds().length+' 家公司 · 收到 '+u.cards+' 张好人卡':'尚未创建角色'}</span></div>
  </div><p class="local-note">昵称与大厅同步，可在大厅个人中心修改。</p>
  ${btn('home',ico('back',17)+'返回社区游戏','line-action')}`);
}
function help(){
  panel('help','玩法说明',`
    <div class="help-list">
    <div>${pix('pad',31)}<div><h3>从社区游戏出发</h3><p>用大厅账号创建角色。再回来时，角色会留在上次的位置。</p></div></div>
    <div>${pix('mail',29)}<div><h3>邀请同事</h3><p>创建者可以在公告板查看和重置邀请码。把六位码分享给已注册的同事，每家公司最多四人。</p></div></div>
    <div>${pix('monitor',29)}<div><h3>走动与工作</h3><p>点空地走动或起身，点椅子入座。点日历签到、点同事送卡、点大门切换公司。角色走到后才会交互。</p></div></div>
    <div>${ico("focus",29)}<div><h3>查看办公室</h3><p>拖动画面，滚轮或双指缩放。点右上角问号查看可点物品。键盘方向键移动，G 定位角色，0 恢复中景。</p></div></div>
    </div>
    <p class="info-note">离线后仍会保留工位。头顶带断网标识的同事也可以收到好人卡。</p>`);
}

// Only the initiating page opens a panel on arrival.
let intent=null,serial=0,hover=null,heldKey='',lastStep=0;
let hintUntil=0,seenGuide=false,lastCensus='',lastTitle='';
const {cam}=Office;
const visiblePeople=t=>company().members.flatMap(uid=>{
  const p=here(uid);
  return p?[{uid,p,look:db.users[uid].look,q:Office.frame(p,t)}]:[];
});
function companyState(k,t){
  const p=here(k);
  return !p?'不在场':!db.users[k].online?'离线':Office.occupied(p,t)?'工作中':Office.busy(p,t)?'移动中':'在线';
}
function officePage(){
  return `<main class="office-ui" aria-label="办公室">
    <div class="room-top">
      <button class="room-id" data-act="home" aria-label="返回社区游戏" title="返回社区游戏">
        ${head(me().look,'room-face')}
        <div><div class="room-name">${esc(company().name)}</div>
          <div class="room-stats">${ico('users',13)}<span id="census"></span><i></i>${pix('coin',13)}<b id="balance"></b></div>
        </div>
      </button>
      <div class="room-tools" aria-label="镜头与操作提示">
        ${tiny('zoomOut','minus','缩小') + btn('wide','1.5×','zoom-level','全景与初始中景') + tiny('zoomIn','plus','放大')}
        <i></i>${tiny('focus','focus','定位角色') + tiny('guide','help','提示可交互的物件')}
      </div>
    </div>
    <div id="presence"></div>
    <div id="targets"></div>
    <div id="emotes" aria-hidden="true"></div>
    <span id="motion-status" class="sr" role="status"></span>
  </main>`;
}
function updateOfficeBar(){
  if(scene!=='office'||!$('#census'))return;
  $('#census').textContent=company().members.length+'/4';
  $('#balance').textContent=me().balance;
  const level=$('.zoom-level');
  level.textContent=Number(cam.zoom.toFixed(2))+'×';
  $('[data-act=zoomIn]').disabled=cam.zoom>3.999;
  $('[data-act=zoomOut]').disabled=cam.zoom<1.001;
}
function guide(){
  if(now()<hintUntil){hintUntil=0;return}
  Office.wide();updateOfficeBar();
  hintUntil=now()+7000;
}

let moving=false,queued=null;
async function interact(target){
  if(!target||scene!=='office'||modal.open||!me()?.pos)return;
  if(moving){queued=target;return}
  const request=serial,cid=me().last;
  const {kind}=target;
  if(kind==='floor'&&me().pos.seat<0&&me().pos.x===target.p.x&&me().pos.y===target.p.y)return;
  if(intent?.target.kind===kind && (kind==='peer'?intent.target.uid===target.uid:!['floor','seat'].includes(kind)))return;
  const payload=kind==='floor'?{kind,x:target.p.x,y:target.p.y}:kind==='peer'?{kind,uid:target.uid}:
    kind==='seat'?{kind,i:target.i}:{kind};
  moving=true;
  try{
    await client.command('move',payload);
    if(!running||request!==serial||scene!=='office'||me().last!==cid)return;
    const command={target,cid,at:me().pos.at,uid:current};
    intent=command;hintUntil=0;hover=null;
    if(document.activeElement?.classList.contains('hotspot'))world.focus({preventScroll:true});
    $('#motion-status').textContent=command.target.label?'前往'+command.target.label:'移动中';
  }catch(error){if(running)toast(error.message)}
  finally{
    moving=false;
    const next=queued;queued=null;
    if(running&&next&&request===serial)interact(next);
  }
}
function finish(t){
  if(!intent||moving||Office.busy(me().pos,t))return;
  const {target,cid,at,uid}=intent;
  if(modal.open)return;
  intent=null;
  if(current!==uid||me().last!==cid||me().pos.at!==at)return;
  const p=me().pos;
  $('#motion-status').textContent=p.seat>=0?'工作中':'已到达';
  if(target.kind==='calendar')checkPanel();
  else if(target.kind==='board')membersPanel();
  else if(target.kind==='door')switchPanel();
  else if(target.kind==='peer'){
    const other=here(target.uid);
    if(!other||Office.busy(other,t)||Math.abs(other.x-p.x)+Math.abs(other.y-p.y)!==1){
      toast('同事移动了，轻点对方或到公告板查看。');return;
    }
    colleague(target.uid);
  }
}
function cancelMotionUI(){
  intent=null;hover=null;heldKey='';hintUntil=0;serial++;lastCensus='';lastTitle='';
  fingers.clear();drag=null;pinch=null;
}
function toScene(next){
  closeModal();cancelMotionUI();scene=next;
  if(next!=='company')companySource='';
  view();resizeScene(true);
  if(next==='office'&&!seenGuide){
    hintUntil=now()+6600;seenGuide=true;
  }
  if(next==='office')readCards();
  world.tabIndex=next==='office'?0:-1;
  world.setAttribute('aria-hidden',String(next!=='office'));
  window.scrollTo(0,0);
}
function membersPanel(){
  const c=company(),t=now();
  const entries=c.members.map(uid=>{
    const u=db.users[uid],self=uid===current;
    const status=companyState(uid,t);
    const details=`${head(u.look,'userpic')}<span class="stack"><strong>${esc(u.name)}${self?'（我）':''}</strong>
    <span>${uid===c.owner?'创建者':'成员'}</span></span>
    <b class="on-label ${u.online?'':'away'}">${status}</b>`;
    return self?`<div class="select-row">${details}</div>`:btn('person',details+ico('right',16),'select-row','',`data-key="${uid}"`);
  }).join('');
  panel('members','公司成员 · '+c.members.length+'/4',
    `<div class="select-list">${entries}</div>
    <p class="minor">${c.members.length>1?'选择同事可以送出好人卡，离线也能收到。':'邀请同事加入，一起坐下来工作。'}</p>
    ${own()?btn('invite',ico('mail',18)+'邀请同事','primary wide'):''}`);
}
function colleague(uid){
  if(!company()?.members.includes(uid)||uid===current)return;
  const u=db.users[uid],sent=me().gave===day(),state=companyState(uid,now());
  accountChoice=uid;
  panel('colleague','同事名片',`<div class="summary-box">
    ${head(u.look,'id-photo')}<div class="stack"><strong>${esc(u.name)}</strong>
    <span>${company().owner===uid?'创建者':'成员'} · ${state} · 已收到 ${u.cards} 张好人卡</span></div></div>
    ${sent?`<p class="description">今天的好人卡已送给${esc(db.users[me().recipient]?.name||me().recipientName)}，明天再来吧。</p>`:
    `<p class="description">感谢 ${esc(u.name)} 的帮助？每个角色每天只能送出一张。</p>${btn('give',pix('heart',20)+'送出好人卡','primary wide')}`}`);
}
function refreshPanel(){
  if(openPanel==='members')membersPanel();
  if(openPanel==='colleague')colleague(accountChoice);
  if(openPanel==='invite')invitePanel();
  if(openPanel==='switch')switchPanel();
}
function showHearts(uid){
  if(scene!=='office')return;
  const p=here(uid)??me().pos;
  const loc=cam.at(Office.project(Office.frame(p,now()).p,67));
  if(uid!==current&&!db.users[uid]?.online)loc.x+=48;
  const hearts=document.createElement('div');hearts.className='hearts';
  hearts.style.left=loc.x+'px';hearts.style.top=loc.y+'px';
  hearts.innerHTML=pix('heart',14)+pix('heart',21)+pix('heart',13);
  $('#emotes').append(hearts);setTimeout(()=>hearts.remove(),1600);
}
function switchPanel(){
  const list=companyIds().map(key=>{
    const c=db.companies[key],on=key===me().last;
    return btn('visit',`${pix('office',30)}<div class="stack"><strong>${esc(c.name)}</strong><span>${c.members.length}/4 人 · ${c.owner===current?'创建者':'成员'}</span></div>${on?'<b class="on-label">当前</b>':ico('right',18)}`,'select-row company-item','',`data-key="${key}" ${on?'disabled':''}`);
  }).join('');
  panel('switch','我的公司',`<div class="select-list">${list}</div><p class="minor">切换后仍是原公司的成员，个人进度随角色保留。</p>
    <div class="two-actions">${btn('newCompany',ico('plus',18)+'创建公司','secondary')}${btn('joinCompany',ico('mail',18)+'加入公司','primary')}</div>
    ${btn('home',ico('back',17)+'返回社区游戏','line-action')}`);
}
function invitePanel(){
  if(!own()){closeModal();return}
  const c=company();
  panel('invite','邀请同事',`
    <p class="description">${esc(c.name)} · ${c.members.length}/4 人</p>
    <div class="ticket">
      <span>公司邀请码</span><strong id="invite-code">${esc(c.code)}</strong>
      ${btn('copy',ico('copy',17)+'复制邀请码','primary wide')}
    </div>
    <p class="minor centre">${c.members.length>=4?'公司已满员，暂时无法加入。':'邀请码长期有效，重置后旧码立即失效。'}</p>
    <div class="invite-actions">${btn('resetCode',ico('reset',16)+'重置','text-button danger')}</div>`);
}
function confirmCode(){
  if(!own())return;
  panel('resetCode','重置邀请码？',`<p class="description">旧邀请码将立即失效。已经加入的同事可以照常进入公司。</p>
  <div class="two-actions">${btn('invite','取消','secondary')}${btn('confirmCode','确定重置','primary warning')}</div>`);
}
function checkPanel(){
  const u=me(),claimed=u.check===day(),reward=u.reward||0;
  panel('wheel','每日签到',`
  <div class="wheel-frame"><div id="wheel" style="--turn:${claimed?-(u.wedge||0)*45:0}deg">${db.wheel.map((v,i)=>`<span style="--n:${i}">$${v}</span>`).join('')}</div><i>${pix('coin',36)}</i></div>
  <p id="reward">${claimed?'今日已领取 $'+reward:'转动一次，领取今天的游戏币。'}</p>
  ${btn(claimed?'close':'spin',claimed?'知道了':'转动转盘','primary wide')}<p class="local-note">每天 1 次 · 所有公司共享</p>`,'wheel-dialog');
}
// Hints are temporary and anchored to the object. The only persistent controls are for the view.
function anchors(list,t){
  const free=Office.seats.map((s,i)=>i).filter(i=>!list.some(a=>reserved(a.p,i,t)));
  const allTargets=[...Office.fixtures,...free.map(Office.seatTarget)];
  for(const a of list){
    if(a.uid!==current)allTargets.push({...Office.actorTarget(a),label:db.users[a.uid].name});
    else if(a.p.seat>=0&&!Office.busy(a.p,t))allTargets.push({...Office.seatTarget(a.p.seat),label:'起身'});
  }
  return allTargets;
}
function targetKey(h){
  return h.kind==='seat'?'seat'+h.i:h.kind==='peer'?'peer'+h.uid:h.kind;
}
function placeHint(el,target,shown){
  const p=cam.at(target.at);
  const compact=cam.css<1.7||cam.at(Office.fixtures[1].at).y<137;
  const edge=window.innerWidth<650?34:48;
  let x=clamp(Math.round(p.x),edge,window.innerWidth-edge);
  const dy=target.kind==='peer'?33:target.kind==='seat'?23:target.h||16;
  let y=Math.round(p.y-dy*cam.css-7);
  if(target.kind==='peer'&&!db.users[target.uid]?.online)y-=24;
  let side='above',shift='-50%,-100%';
  if(compact&&target.kind==='board'){
    x=Math.round(p.x+Math.max(24,cam.css*target.w)+8);
    y=Math.max(77,Math.round(p.y));side='right';shift='0,-50%';
  }else if(compact&&target.kind==='door'){
    y=Math.round(p.y+target.h*cam.css+7);side='below';shift='-50%,0';
  }else if(compact&&target.kind==='calendar'){
    if(p.y<130){y=Math.round(p.y+target.h*cam.css+7);side='below';shift='-50%,0'}
    else y=Math.round(p.y-23);
  }
  el.dataset.side=side;
  el.classList.toggle('reveal',shown&&p.x>=0&&p.x<window.innerWidth&&y>34&&y<window.innerHeight-3);
  el.style.transform='translate3d('+x+'px,'+Math.max(32,y)+'px,0) translate('+shift+')';
}

function renderPresence(list){
  const root=$('#presence');
  const away=list.filter(a=>a.uid!==current&&!db.users[a.uid].online);
  const key=away.map(a=>a.uid+db.users[a.uid].name).join(',');
  if(root.dataset.members!==key){
    root.dataset.members=key;
    root.replaceChildren(...away.map(a=>{
      const el=document.createElement('span');
      el.className='offline';el.role='img';
      el.setAttribute('aria-label',db.users[a.uid].name+' 已离线');
      el.innerHTML='<svg viewBox="0 0 18 14" fill="none" stroke="currentColor" stroke-width="1.9" stroke-linecap="round"><path d="M2 4Q3 3 4 3M8 2Q13 1.5 16 4M4 7Q5 6 7 6M12 6L14 7M7 10Q9 8 11 10M9 12v.2M2 1L16 13"/></svg>';
      return el;
    }));
  }
  away.forEach((a,i)=>{
    const {x,y}=cam.at(Office.project(a.q.p,69-a.q.seat*7+a.q.rise));
    root.children[i].style.transform='translate3d('+Math.round(x-10)+'px,'+Math.round(y-21)+'px,0)';
  });
}
function renderHints(list,t){
  renderPresence(list);
  const currentLabels=anchors(list,t);
  const key=currentLabels.map(a=>targetKey(a)+'-'+a.label).join('|');
  if(key!==lastCensus){
    lastCensus=key;
    const root=$('#targets');
    root.replaceChildren();
    for(const hit of currentLabels){
      const el=document.createElement('button');
      el.className='hotspot '+hit.kind;el.type='button';el.textContent=hit.label;
      el.dataset.hit=targetKey(hit);
      if(hit.kind==='seat')el.setAttribute('aria-label',hit.label+' · 工位 '+(hit.i+1));
      el.targetInfo=hit;
      el.onclick=e=>{if(!e.detail)interact(hit)};
      el.onpointerenter=()=>{hover=hit};
      el.onpointerleave=()=>{hover=null};
      root.append(el);
    }
  }
  const guideOn=hintUntil>t;
  const target=hover?.kind==='floor'?'':hover?targetKey(hover):'';
  const buttons=$('#targets').children;
  const first=currentLabels.find(x=>x.i===1&&x.label==='入座')??currentLabels.find(x=>x.kind==='seat'&&x.label==='入座');
  for(let i=0;i<currentLabels.length;i++){
    const hit=currentLabels[i],el=buttons[i];
    const peerNearWall=hit.kind==='peer'&&Office.fixtures.some(f=>Math.hypot(f.at.x-hit.at.x,f.at.y-hit.at.y)*cam.css<135);
    const show=targetKey(hit)===target||(guideOn&&!peerNearWall&&
      (hit.kind!=='peer'||(cam.css>1.45&&db.users[hit.uid]?.online))&&(hit.kind!=='seat'||hit===first));
    if(show||el===document.activeElement)placeHint(el,hit,show);
    else el.classList.remove('reveal');
  }
  const title=list.map(a=>companyState(a.uid,t)).join();
  if(lastTitle!==title){
    lastTitle=title;
    if(openPanel==='members'||openPanel==='colleague')refreshPanel();
  }
}
function resizeScene(reset=false){
  if(scene==='office'||scene==='home'){
    Office.layout(scene==='home',reset);
    if(scene==='office'){
      updateOfficeBar();
    }
  }else{
    Office.extraSize(sky,window.innerWidth,window.innerHeight);Office.background(pixelContext(sky));
    if(scene==='creator')paintStudio(performance.now());
  }
  dirty=true;
}
function zoom(by,point){
  const target=(by>0?Office.ZOOMS.find(z=>z>cam.zoom+.001):Office.ZOOMS.filter(z=>z<cam.zoom-.001).pop())??cam.zoom;
  if(target===1)Office.wide();
  else if(point)cam.pin(target,point,cam.world(point));
  else if(target===1.5)Office.reset();
  else cam.set(target,by>0?Office.project(Office.frame(me().pos,now()).p,27):cam.p);
  updateOfficeBar();hover=null;dirty=true;
}
function centerPlayer(){
  cam.set(Math.max(1.5,cam.zoom),Office.project(Office.frame(me().pos,now()).p,26));
  updateOfficeBar();dirty=true;
}
function mapAt(point,touch){
  return Office.pick(point,visiblePeople(now()),current,touch);
}
const fingers=new Map(),coords=e=>({x:e.clientX,y:e.clientY});
const gap=(a,b)=>Math.hypot(b.x-a.x,b.y-a.y);
const middle=(a,b)=>({x:(a.x+b.x)/2,y:(a.y+b.y)/2});
let drag=null,pinch=null,wheelTime=0;
document.addEventListener('pointerdown',e=>{
  if(scene!=='office'||modal.open||e.button!==0)return;
  const target=e.target.closest('.hotspot')?.targetInfo;
  if(e.target!==world&&!target)return;
  const p=coords(e);
  e.preventDefault();world.focus({preventScroll:true});
  world.setPointerCapture(e.pointerId);fingers.set(e.pointerId,p);
  if(fingers.size===1)drag={start:p,world:cam.world(p),moved:false,target};
  else{
    const [a,b]=fingers.values();
    pinch={world:cam.world(middle(a,b)),distance:Math.max(1,gap(a,b)),z:cam.zoom};drag=null;
  }
});
world.addEventListener('pointermove',e=>{
  if(scene!=='office'||modal.open)return;
  const p=coords(e);
  if(!fingers.has(e.pointerId)){
    if(e.pointerType!=='touch'&&!fingers.size){
      hover=mapAt(p,false);
      world.style.cursor=hover?(hover.kind==='floor'?'crosshair':'pointer'):'grab';
      dirty=true;
    }
    return;
  }
  fingers.set(e.pointerId,p);
  if(pinch&&fingers.size>1){
    const [a,b]=fingers.values();
    cam.pin(pinch.z*gap(a,b)/pinch.distance,middle(a,b),pinch.world);updateOfficeBar();
  }else if(drag){
    if(!drag.moved&&gap(drag.start,p)<(e.pointerType==='touch'?8:5))return;
    drag.moved=true;cam.pin(cam.zoom,p,drag.world);
  }
  hover=null;hintUntil=0;dirty=true;world.style.cursor='grabbing';
});
world.addEventListener('pointerleave',e=>{
  if(!fingers.size&&!e.relatedTarget?.closest?.('.hotspot'))hover=null;
});
function pointerEnd(e){
  if(!fingers.delete(e.pointerId))return;
  const p=coords(e),touch=e.pointerType==='touch';
  if(drag&&!drag.moved&&e.type==='pointerup'&&gap(drag.start,p)<(touch?8:5)){
    const hit=drag.target??mapAt(p,touch);
    if(hit)interact(hit);
    else hintUntil=0;
  }
  if(!fingers.size){
    drag=pinch=null;hover=null;world.style.cursor='grab';
  }else if(fingers.size===1){
    const [start]=fingers.values();pinch=null;drag={start,world:cam.world(start),moved:true};
  }
  dirty=true;
}
for(const name of ['pointerup','pointercancel','lostpointercapture'])world.addEventListener(name,pointerEnd);
document.addEventListener('wheel',e=>{
  if(scene!=='office'||modal.open||e.target!==world&&!e.target.closest('.hotspot'))return;
  hintUntil=0;
  e.preventDefault();
  const t=now(),p=coords(e);
  if(e.ctrlKey){
    cam.pin(cam.zoom*Math.exp(-clamp(e.deltaY,-30,30)*.015),p,cam.world(p));updateOfficeBar();dirty=true;
  }else if(t-wheelTime>100&&Math.abs(e.deltaY)>=1){
    zoom(-Math.sign(e.deltaY),p);wheelTime=t;
  }
},{passive:false});
const keys={arrowup:[-1,-1],arrowright:[1,-1],arrowdown:[1,1],arrowleft:[-1,1]};
function step(t,force=false){
  if(moving||!heldKey||(!force&&(t-lastStep<160||Office.busy(me().pos,t))))return;
  lastStep=t;
  const pos=me().pos,[dx,dy]=keys[heldKey],cell=Office.locationFor(Office.frame(pos,t).p);
  const free=(x,y)=>Office.isClear({x,y})&&!company().members.some(uid=>{
    const p=uid!==current&&here(uid);
    return p&&p.x===x&&p.y===y;
  });
  const x=cell.x+dx,y=cell.y+dy,h=free(x,cell.y),v=free(cell.x,y);
  if(h&&v&&free(x,y))interact({kind:'floor',p:{x,y}});
  else if(h)interact({kind:'floor',p:{x,y:cell.y}});
  else if(v)interact({kind:'floor',p:{x:cell.x,y}});
  else if(Office.occupied(pos,t))interact(Office.seatTarget(pos.seat));
}
window.addEventListener('keydown',e=>{
  if(scene!=='office'||modal.open||e.ctrlKey||e.metaKey||e.altKey)return;
  let k=e.key.toLowerCase();
  k=({a:'arrowleft',d:'arrowright',w:'arrowup',s:'arrowdown'})[k]||k;
  if(keys[k]){
    e.preventDefault();
    if(!e.repeat){heldKey=k;step(now(),true)}
  }else if(k==='g')centerPlayer();
  else if(k==='0'){Office.reset();updateOfficeBar();dirty=true}
  else if(k==='-'||k==='='||k==='+')zoom(k==='-'?-1:1);
  else if(k==='?'||k==='h')guide();
  else if(k==='escape'){hintUntil=0;hover=null}
});
window.addEventListener('keyup',e=>{if(/^(arrow|[wasd]$)/i.test(e.key))heldKey=''});
window.addEventListener('blur',()=>{heldKey=''});
window.addEventListener('resize',()=>{if(ready)resizeScene()});
// Cover figures have no profile, company or saved state.
const coverActors=[
  Office.placed({x:11,y:6}),Office.placed(Office.seats[0],1,0),
  Office.placed(Office.seats[3],3,3),Office.placed({x:4,y:6},0)
];
let dirty=true,lastDraw=-1e4,lastStudio=0;
function tick(ms){
  frameId=window.requestAnimationFrame(tick);
  if(scene==='creator'){
    if(ms-lastStudio>=1000/40&&!reduced.matches){paintStudio(ms);lastStudio=ms}
    return;
  }
  if(scene!=='home'&&scene!=='office')return;
  const t=now(),cover=scene==='home';
  if(!cover){
    if(!me()?.pos)return;
    if(!modal.open)step(t);else heldKey='';
    finish(t);
  }
  const active=!cover&&company().members.some(k=>{
    const p=here(k);return p&&Office.busy(p,t);
  });
  if(!dirty&&!active&&ms-lastDraw<(cover?(reduced.matches?1000:70):40))return;
  const list=cover?coverActors.map((p,i)=>({q:Office.frame(p,reduced.matches?p.at+720:t),look:looks[i]})):visiblePeople(t);
  const dest=cover||!Office.busy(me().pos,t)?null:me().pos;
  Office.render(list,t/1000);
  Office.paint(pixelContext(world),hover?.kind==='floor'?hover.p:null,dest);
  if(!cover)renderHints(list,t);
  lastDraw=ms;dirty=false;
}
// Input handlers and startup
let pending=false;
async function submitForm(form){
  const data=new FormData(form);
  if(form.id!=='company-form')return;
  const text=normalize(data.get('company'));
  if(pageType==='create'){
    await client.command('create',{name:text});
    if(scene!=='office')toScene('office');
    toast('公司已成立，可以邀请同事了！');
    return;
  }
  const code=text.toUpperCase().replace(/\s/g,'');
  if(!/^[A-Z0-9]{6}$/.test(code))return showError('请输入 6 位字母或数字。');
  if(!joinPreview){
    const c=await client.command('preview',{code});
    if(!form.isConnected||code!==$('#company-field').value)return;
    joinPreview=c.id;
    $('#company-check').innerHTML=`<div class="summary-box">${pix('office',33)}<div class="stack"><strong>${esc(c.name)}</strong><span>${c.count}/4 人 · 创建者 ${esc(c.creator)}</span></div></div>`;
    $('button[type=submit]',form).innerHTML=(c.exists?'进入办公室':'确认加入')+' '+ico('arrow');
    return;
  }
  try{
    await client.command('join',{code,id:joinPreview});
    if(scene!=='office')toScene('office');
    toast('欢迎来到'+company().name);
  }catch(error){clearJoinPreview();throw error}
}
function clearJoinPreview(){
  if(!$('#company-check'))return;
  joinPreview='';$('#company-check').innerHTML='';$('#company-form button[type=submit]').innerHTML='查看公司 '+ico('arrow');
}
function setCode(code){
  const input=$('#company-field');if(!input)return;
  input.value=code;input.dispatchEvent(new Event('input',{bubbles:true}));input.focus();
}
async function copyCode(){
  if(!own()||!$('#invite-code'))return;
  const code=$('#invite-code').textContent;
  try{await navigator.clipboard.writeText(code);toast('邀请码已复制');return}catch{}
  if(!$('#invite-code'))return;
  const r=document.createRange();r.selectNodeContents($('#invite-code'));
  const s=getSelection();s.removeAllRanges();s.addRange(r);
  try{if(document.execCommand('copy')){s.removeAllRanges();toast('邀请码已复制');return}}catch{}
  toast('已选中邀请码，请手动复制');
}
async function spin(){
  const uid=current,button=$('[data-act=spin]');if(!button)return;button.disabled=true;
  try{await client.command('check')}catch(error){button.disabled=false;throw error}
  const {wedge:n,reward:amount}=me();
  const wheel=$('#wheel');if(!wheel)return;
  $('#reward').textContent='转盘转动中…';
  button.textContent='抽取中…';wheel.style.setProperty('--turn',(1440-45*n)+'deg');
  setTimeout(()=>{
    if(current!==uid)return;
    if(scene==='office')updateOfficeBar();
    if(openPanel==='wheel'&&wheel.isConnected){
      $('#reward').textContent=`签到成功，游戏币 +$${amount}！`;
      button.disabled=false;button.dataset.act='close';button.textContent='收下';
    }else toast(`签到成功，游戏币 +$${amount}`);
  },reduced.matches?40:2160);
}
async function act(el){
  const action=el.dataset.act,key=el.dataset.key,ix=Number(el.dataset.index);
  if(action==='close')return closeModal();
  if(action==='play')return enterGame();
  if(action==='home')return client.exit();
  if(action==='account')return accountPanel();
  if(action==='help')return help();
  if(action==='back'||action==='chooseAgain'){
    if(companySource==='office'){toScene('office');if(action==='chooseAgain')switchPanel();return}
    if(action==='chooseAgain')return goCompanies('choose',false);
    return toScene('home');
  }
  if(action==='pick'){
    draft[el.dataset.slot]=ix;updateChoices(el.dataset.slot);return;
  }
  if(action==='pose'){
    pose=['idle','walk','work'][ix];for(const b of all('.pose'))b.setAttribute('aria-pressed',String(b===el));paintStudio(performance.now());return;
  }
  if(action==='turnLeft'||action==='turnRight'){rotation=(rotation+(action==='turnLeft'?1:3))%4;paintStudio(performance.now());return}
  if(action==='random'||action==='restore'){
    draft=action==='restore'?{...defaultLook}:Object.fromEntries(Object.entries(names).map(([k,values])=>[k,random(values.length)]));
    if(action==='restore'){rotation=0;pose='idle';for(const b of all('.pose'))b.setAttribute('aria-pressed',String(b.dataset.index==='0'))}
    updateChoices();return;
  }
  if(action==='saveLook'){
    await client.command('character',{look:draft});
    return enterGame();
  }
  if(action==='newCompany'||action==='joinCompany')return goCompanies(action==='newCompany'?'create':'join');
  if(action==='paste'){
    try{setCode(await navigator.clipboard.readText())}catch{$('#company-field')?.focus();showError('请在输入框中手动粘贴邀请码。')}
    return;
  }
  if(scene!=='office')return;
  if(action==='invite')return invitePanel();
  if(action==='copy')return copyCode();
  if(action==='resetCode')return confirmCode();
  if(action==='confirmCode'){
    await client.command('rotate');
    invitePanel();toast('新邀请码已生效');return;
  }
  if(action==='visit'){
    if(key===me().last)return closeModal();
    await client.command('visit',{id:key});
    if(scene!=='office')toScene('office');
    toast('已切换到'+company().name);
    return;
  }
  if(action==='spin')return spin();
  if(action==='give'){
    const target=accountChoice;
    await client.command('give',{uid:target});
    closeModal();showHearts(target);updateOfficeBar();toast('好人卡已送给'+db.users[target].name);
    return;
  }
  if(action==='person')return colleague(key);
  if(action==='zoomIn'||action==='zoomOut')zoom(action==='zoomIn'?1:-1);
  if(action==='guide')guide();
  if(action==='focus')centerPlayer();
  if(action==='wide'){
    if(cam.zoom>1.001)Office.wide();else Office.reset();
    updateOfficeBar();hover=null;dirty=true;
  }
}
async function guard(fn){
  if(pending)return;
  pending=true;
  try{await fn()}catch(error){if(running)showError(error.message||'操作未完成，请稍后再试。')}finally{pending=false}
}
document.addEventListener('click',e=>{
  const el=e.target.closest('button[data-act]');if(el&&!el.disabled)guard(()=>act(el));
});
document.addEventListener('submit',e=>{
  e.preventDefault();const form=e.target;
  const error=$('.error',form);if(error)error.hidden=true;
  guard(()=>submitForm(form));
});
document.addEventListener('input',e=>{
  const input=e.target;if(!input.form)return;
  const error=$('.error',input.form);if(error)error.hidden=true;
  if(input.id==='company-field'&&pageType==='join'){
    input.value=input.value.replace(/\s/g,'').toUpperCase();clearJoinPreview();
  }
});
modal.addEventListener('cancel',e=>{e.preventDefault();closeModal()});
modal.addEventListener('click',e=>{
  if(e.target!==modal)return;
  const rect=modal.getBoundingClientRect();
  if(e.clientX<rect.left||e.clientX>rect.right||e.clientY<rect.top||e.clientY>rect.bottom)closeModal();
});

buildStudio();
const unsubscribe=client.subscribe(receive);
ready=true;
toScene('home');
frameId=window.requestAnimationFrame(tick);
return ()=>{
  running=false;
  serial++;
  unsubscribe();
  window.cancelAnimationFrame(frameId);
};
}
