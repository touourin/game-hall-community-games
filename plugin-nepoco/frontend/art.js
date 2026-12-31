// Pixel surfaces, compositing and timed skeletal animation for the office.
export function createOffice(window,sky,world,palette,pixelContext,clock){
const {document}=window;
const matchMedia=window.matchMedia.bind(window);
// Pixel surfaces use straight alpha and little-endian RGBA. Static art is baked once.
const {abs,ceil,floor,round,min,max,sin,cos,sqrt,PI,hypot}=Math;
const TAU=PI*2, clamp=(v,a=0,b=1)=>min(b,max(a,v)), mix=(a,b,t)=>a+(b-a)*t;
const ease=t=>(t=clamp(t),t*t*(3-2*t)), smooth=(a,b,x)=>ease((x-a)/(b-a));
const V=(x,y)=>({x,y}), add=(a,b,s=1)=>V(a.x+b.x*s,a.y+b.y*s), sub=(a,b)=>V(a.x-b.x,a.y-b.y);
const blend=(a,b,t)=>V(mix(a.x,b.x,t),mix(a.y,b.y,t)), dist=(a,b)=>hypot(b.x-a.x,b.y-a.y);
function randomSequence(seed){
  let s=seed>>>0;
  return ()=>((s=(Math.imul(s,1664525)+1013904223)>>>0)/4294967296);
}
const rgba=(r,g,b,a=255)=>(round(r)|(round(g)<<8)|(round(b)<<16)|(round(a)<<24))>>>0;
const colors=Object.create(null);
function color(c){
  if(typeof c==='number') return c>>>0;
  if(colors[c]!==undefined) return colors[c];
  const n=parseInt(c,16);
  return colors[c]=rgba(n>>16,n>>8&255,n&255);
}
function tint(a,b,t){
  a=color(a);b=color(b);
  return rgba(mix(a&255,b&255,t),mix(a>>8&255,b>>8&255,t),mix(a>>16&255,b>>16&255,t));
}
function alpha(c,a){return ((color(c)&0xffffff)|round(clamp(a)*255)<<24)>>>0}
function over(src,dst){
  const a=src>>>24;if(a===255)return src;if(!a)return dst;
  const b=(dst>>>24)*(1-a/255),k=a/(a+b);
  return rgba(mix(dst&255,src&255,k),mix(dst>>8&255,src>>8&255,k),mix(dst>>16&255,src>>16&255,k),a+b);
}
class Surface {
  constructor(w,h,x=0,y=0,depth=false){
    this.w=w; this.h=h; this.x=x; this.y=y;
    this.data=new Uint32Array(w*h);
    if(depth)this.z=new Int16Array(w*h).fill(-30000);
    this.depth=-30000;
  }
  clear(c=0){this.data.fill(color(c));if(this.z)this.z.fill(-30000);return this}
  get(x,y){
    x=round(x)-this.x;y=round(y)-this.y;
    return x<0||x>=this.w||y<0||y>=this.h?0:this.data[x+y*this.w]
  }
  put(x,y,c,d=this.depth){
    x=round(x);y=round(y);
    const u=x-this.x,v=y-this.y;
    if(u<0||u>=this.w||v<0||v>=this.h)return;
    const i=v*this.w+u;
    if(this.z&&d!=null){
      const z=typeof d==='function'?d(x,y):d;
      if(z<this.z[i]-.501)return;
      this.z[i]=round(z);
    }
    c=color(c);
    this.data[i]=c>=0xff000000?c:over(c,this.data[i]);
  }
  rect(x,y,w,h,c,d=this.depth){
    let x1=min(this.x+this.w,round(x+w)),y1=min(this.y+this.h,round(y+h));
    c=color(c);x=max(this.x,round(x));y=max(this.y,round(y));
    if(x1<=x||y1<=y)return;
    if(c>=0xff000000&&!this.z){
      for(let j=y;j<y1;j++){const i=(j-this.y)*this.w-this.x; this.data.fill(c,i+x,i+x1)}
      return;
    }
    for(let j=y;j<y1;j++)for(let i=x;i<x1;i++)this.put(i,j,c,d);
  }
  line(x,y,u,v,c,d=this.depth){
    x=round(x);u=round(u);y=round(y);v=round(v);
    const n=max(abs(u-x),abs(v-y),1); c=color(c);
    for(let i=0;i<=n;i++)this.put(x+(u-x)*i/n,y+(v-y)*i/n,c,d);
  }
  path(c,...p){ for(let i=2;i<p.length;i+=2)this.line(p[i-2],p[i-1],p[i],p[i+1],c) }
  fill(pts,c,d=this.depth){
    let y0=Infinity,y1=-Infinity;
    for(let i=1;i<pts.length;i+=2){y0=min(y0,pts[i]);y1=max(y1,pts[i])}
    y0=max(this.y,ceil(y0));y1=min(this.h+this.y,ceil(y1)); c=color(c);
    const xs=[];
    for(let y=y0;y<y1;y++){
      xs.length=0;
      for(let i=0,j=pts.length-2;i<pts.length;j=i,i+=2){
        const a=pts[i+1],b=pts[j+1];
        if((a>y)!==(b>y))xs.push(pts[i]+(pts[j]-pts[i])*(y-a)/(b-a));
      }
      xs.sort((a,b)=>a-b);
      for(let j=0;j+1<xs.length;j+=2){
        const from=ceil(xs[j]),to=ceil(xs[j+1]);
        if(to>from)this.rect(from,y,to-from,1,c,d);
      }
    }
  }
  poly(c,...p){this.fill(p,c);this.path(c,...p,p[0],p[1])}
  oval(x,y,rx,ry,c,d=this.depth){
    c=color(c);
    const a=ceil(y-ry),b=floor(y+ry);
    for(let j=a;j<=b;j++){
      const w=rx*sqrt(max(0,1-((y-j)/(ry+.15))**2));
      this.rect(round(x-w),j,round(x+w)-round(x-w)+1,1,c,d);
    }
  }
  // Paste using world-space source cropping, nearest sampling and an optional depth mask.
  paste(src,x,y,sx=src.x,sy=src.y,w=src.w,h=src.h,scale=1,d=this.depth,mirror=false){
    x=round(x);y=round(y);sx=round(sx-src.x);sy=round(sy-src.y);
    const x0=max(0,this.x-x),x1=min(round(w*scale),this.x+this.w-x);
    const y0=max(0,this.y-y),y1=min(round(h*scale),this.y+this.h-y);
    for(let j=y0;j<y1;j++){
      const v=sy+floor((j+.5)/scale);
      if(v<0||v>=src.h)continue;
      const row=v*src.w;
      for(let i=x0;i<x1;i++){
        const col=floor((i+.5)/scale),u=sx+(mirror?w-1-col:col);
        if(u<0||u>=src.w)continue;
        const a=src.data[row+u];if(a>>>24)this.put(x+i,y+j,a,d)
      }
    }
  }
}
const tile=(x,y,z=0)=>V(24*(x-y),12*(x+y)-z);
const ground=(x,y)=>V(x/48+y/24,y/24-x/48);
const project=(p,z=0)=>tile(p.x,p.y,z);
function quad(p,x,y,w,h,z,c,d=p.depth){
  const a=tile(x,y,z),b=tile(x+w,y,z),e=tile(x+w,y+h,z),f=tile(x,y+h,z);
  p.fill([a.x,a.y,b.x,b.y,e.x,e.y,f.x,f.y],c,d);
}
// Parallel screenspace diagonals follow the two grid axes.
function box(p,x,y,w,h,z,H,top,left,right,edge=null,lit=null){
  const a=tile(x,y,z+H),b=tile(x+w,y,z+H),e=tile(x+w,y+h,z+H),f=tile(x,y+h,z+H);
  const prev=p.depth;
  const ld=(u,v)=>24*(y+h)+u*.5,rd=(u,v)=>24*(x+w)-u*.5,td=(u,v)=>v+z+H;
  if(H>0){
    p.fill([f.x,f.y,e.x,e.y,e.x,e.y+H,f.x,f.y+H],left,ld);
    p.fill([e.x,e.y,b.x,b.y,b.x,b.y+H,e.x,e.y+H],right,rd);
  }
  p.fill([a.x,a.y,b.x,b.y,e.x,e.y,f.x,f.y],top,td);
  if(edge){
    p.line(a.x,a.y,b.x,b.y,edge,td);p.line(a.x,a.y,f.x,f.y,edge,td);
    p.line(f.x,f.y,f.x,f.y+H,edge,ld);p.line(b.x,b.y,b.x,b.y+H,edge,rd);
    p.line(f.x,f.y+H,e.x,e.y+H,edge,ld);p.line(b.x,b.y+H,e.x,e.y+H,edge,rd);
    p.line(e.x,e.y,e.x,e.y+H,edge,ld);
  }
  if(lit||edge){
    p.line(f.x,f.y,e.x,e.y,lit||edge,td);p.line(e.x,e.y,b.x,b.y,lit||edge,td);
  }
  p.depth=prev;
  return {a,b,e,f,ld,rd,td};
}
function stub(p,x,y,a,b,c,width=1){
  const q=tile(x,y);
  p.rect(q.x-floor(width/2),q.y-b,width,b-a+1,c,q.y);
}
function planeLine(p,x,y,u,v,z,c){
  const a=tile(x,y,z),b=tile(u,v,z);p.line(a.x,a.y,b.x,b.y,c,(i,j)=>j+z);
}

// Distant Beijing. A cool morning inversion separates the mountain and tower layers.
function paintCity(){
  const p=new Surface(1152,928,-256,-360),R=randomSequence(10494);
  const I=n=>floor(R()*n), r=(a,b)=>mix(a,b,R());
  const stops=[[-360,'39759e'],[-65,'77b8d8'],[0,'8ac9e5'],[58,'b0dfeb'],[106,'ffe8bd'],[144,'d5e1d9'],[230,'8bb7c5'],[390,'5c8ba3'],[577,'315879']];
  for(let y=p.y;y<p.y+p.h;y++){
    let i=1;while(stops[i][0]<y)i++;
    const [a,c]=stops[i-1],[b,d]=stops[i], sky=tint(c,d,(y-a)/(b-a));
    p.rect(p.x,y,p.w,1,sky);
    if(y<-154||y>180)continue;
    for(let x=p.x;x<p.x+p.w;x++){
      const u=(x-495)/229,v=(y-40)/148,dist=u*u+v*v;
      if(dist<1.5)p.put(x,y,tint(sky,'fff6d5',.32*(1-dist/1.5)**2));
    }
  }
  function cloud(x,y,w,h,t){
    const base=tint('c1dfea','ffe7c4',t),bright=tint('eaf5ed','fffbde',t);
    const tones=[base,tint(base,bright,.45),tint(base,bright,.85),bright];
    const blobs=[];
    for(let i=0;i<24;i++){
      const u=r(-.45,.45),scale=(1-abs(u)*1.9);
      blobs.push([round(x+u*w),round(y-h*scale*R()*.64),w*r(.04,.17),h*scale*r(.12,.52)]);
    }
    for(let n=0;n<4;n++){
      for(const [u,v,r1,r2] of blobs){
        const cy=v+(2-n)*max(1,round(h*.055));
        for(let j=ceil(cy-r2);j<=min(y-n,cy+r2);j++){
          const f=r1*sqrt(max(0,1-((j-cy)/r2)**2));
          p.rect(floor((u-f)/2)*2,j,ceil(f)*2+1,1,tones[n]);
        }
      }
    }
    for(let i=0;i<10;i++)p.rect(x+(R()-.62)*w,y+I(5)-2,w*r(.02,.22),1,tones[I(3)]);
  }
  for(let i=0;i<15;i++)cloud(r(-245,885),r(-172,-62),r(36,164),r(4,22),r(.1,.6));
  for(const c of [[-112,39,231,34,.3],[1,29,119,17,.34],[142,17,101,17,.12],[222,64,292,20,.52],[370,21,129,11,.6],[495,31,96,8,.9],[660,15,170,39,.82],[784,54,171,28,.51],[36,71,240,22,.52],[434,65,184,15,.87],[627,70,162,24,.84]])cloud(...c);
  for(let i=0;i<82;i++)p.rect(r(-150,790),r(-48,79),r(3,33),1,alpha('fff8de',r(.22,.65)));
  p.path('fff2d9',379,35,438,12);p.path('fffdfa',435,12,440,12,437,10);
  for(let i=0;i<3;i++){
    let n=0;
    for(let x=p.x;x<p.x+p.w;x++){
      n=n*.96+r(-.8,.8);
      const y=round(74+i*11+5*sin(x*.016+i)+6*sin(x*.036+i*2)+3*sin(x*.103)+n);
      p.rect(x,y,1,150,['c2d9dc','b3ced7','a8c5d0'][i]);
    }
  }
  // Layered rooflines with varying glass modules, louvres and parapets.
  function tower(x,y,w,h,level,m=I(5)){
    const fog=['dbe4db','c4dfe1','acd0d6','8eb5c7','7098b4'][level],haze=[.77,.57,.42,.24,.13][level];
    const steel=tint(['427394','578da1','4b7796','336785','5d838e'][I(5)],fog,haze);
    const shade=tint(steel,'274366',.08+level*.025);
    const lit=tint(steel,'e2f0e4',r(.32,.59)),glint=tint(lit,'ffe2a4',.37),cap=tint(lit,'fff6da',.35);
    const flip=x<480;
    const w1=floor(w*r(.45,.74)),u=x+w1;
    p.rect(x,y,w,h,shade);p.rect(flip?u:x,y,flip?w-w1:w1,h,lit);
    p.rect(x,y,w,1,cap);
    const stride=level===0?2:level+1;
    if(m===1||m===2){
      for(let i=x+1;i<x+w-1;i+=max(2,stride-1)){
        p.rect(i,y+1,1,h-1,i>=u===flip?tint(lit,'ffffeb',.34):tint(steel,lit,.4));
      }
    }
    for(let j=y+2;j<y+h;j+=stride){
      if(m!==1)p.rect(x,j,w,1,alpha(shade,.47));
      if(h>60&&j>y+6&&(j-y-2)%(stride*11)===0)p.rect(x,j-1,w,2,alpha(shade,.58));
      if(level>0)for(let k=x+1;k<x+w-1;k+=max(2,stride-1)){
        const sun=(k>=u)===flip;
        if(R()<.5)p.rect(k,j,1+I(max(1,stride-2)),max(1,stride-2),alpha(R()<.07?glint:(sun?cap:lit),r(.17,.65)));
      }
    }
    p.rect(u,y,1,h,alpha(steel,.74));
    p.rect(flip?x+w-1:x,y,1,h,cap);
    if(m%2===0){
      const s=ceil(.55*w);
      p.rect(x+w-s-2,y-3,s,3,steel);p.rect(x+w-s-2,y-3,s,1,lit);
      if(w>13)p.rect(x+I(w-5)+2,y-7,1,6,steel)
    }
  }
  for(let x=-252;x<894;){
    const w=4+I(9);tower(x,76+I(23),w,75,0);x+=w-1+I(3);
  }
  for(let x=-252;x<897;){
    const w=6+I(16);tower(x,64+I(48),w,114,1);x+=w-2+I(8);
  }
  function zun(c,y,h){
    const curve=t=>round(11+6.7*(t-.47)**2*3.2+1.8*t);
    for(let j=0;j<h;j++){
      const t=j/h,w=curve(t),l=c-w,mid=c+round(w*.37);
      const hi=tint('80aec8','cee1d9',t*.52),lo=tint('507fa3','a3bfc5',t*.54);
      p.rect(l,y+j,2*w+1,1,lo);
      p.rect(mid,y+j,c+w-mid+1,1,hi);
      if(j%3===0)p.rect(l,y+j,2*w+1,1,alpha('d6ecf0',.28));
      if(j%20<2)p.rect(l,y+j,2*w+1,1,alpha('497591',.52));
      for(let k=1;k<9;k++)p.put(l+w*k*.22,y+j,alpha(k<6?'c8e7e8':'e6f9f1',.38));
      p.rect(l,y+j,1,1,'6899ae');
      p.rect(mid,y+j,2,1,'a6cdd7');
      p.rect(c+w,y+j,1,1,'f7e2b3');
      if(j<8)p.rect(l,y+j,2*w+1,1,alpha('9ac0cd',.5));
    }
    p.poly('d5e7df',c-16,y,c+3,y-3,c+16,y,c+6,y+3);
    p.path('6e9ab1',c-16,y,c+6,y+3,c+16,y);
    p.path('fff1c9',c-10,y-1,c+3,y-3,c+15,y);
  }
  function loop(x,y){
    const side='7da2b0',b='557e98',hi='a6c8cc',sun='f8dfb5';
    p.poly(b,x,y+3,x+17,y+2,x+29,y+68,x+11,y+68);
    p.poly(side,x+17,y+2,x+23,y+8,x+35,y+68,x+29,y+68);
    p.poly(hi,x+33,y+7,x+47,y+2,x+39,y+66,x+25,y+66);
    p.poly(side,x+47,y+2,x+54,y+7,x+46,y+66,x+39,y+66);
    p.poly(b,x,y+3,x+37,y-3,x+53,y+5,x+28,y+19,x+15,y+14);
    p.poly('a0bdc9',x,y+3,x+36,y-3,x+52,y+3,x+26,y+11);
    p.poly('7f9daa',x+26,y+11,x+53,y+4,x+50,y+13,x+28,y+20);
    for(let j=4;j<60;j+=5){
      p.line(x+1+round(j*.17),y+j,x+17+round(j*.17),y+j+5,alpha(hi,.71));
      p.line(x+18+round(j*.17),y+j,x+2+round(j*.17),y+j+6,alpha(hi,.5));
      if(j>13)p.line(x+33-round(j*.13),y+j+4,x+47-round(j*.13),y+j,alpha(b,.45));
    }
    p.path(sun,x+2,y+3,x+36,y-3,x+53,y+4,x+46,y+65);
    p.path(hi,x+1,y+4,x+12,y+66);
  }
  for(let x=-240;x<890;){
    const w=10+I(16);
    const y=89+I(36);
    tower(x,y,w,137,2);x+=w+I(8);
  }
  tower(20,54,26,152,2,1); tower(78,37,24,137,2,2);
  tower(103,66,20,108,2,4);tower(400,48,20,144,2,1);
  tower(430,67,17,160,2,2);tower(565,66,22,122,2,3);
  tower(610,44,27,150,2,1);zun(546,12,149);loop(466,60);
  for(let x=-247;x<889;){
    const w=11+I(28); tower(x,112+I(50),w,145,2);x+=w-4+I(8);
  }
  for(let x=-250;x<880;){
    const w=18+I(40);tower(x,165+I(58),w,179,3);x+=w-4+I(6);
  }
  for(let x=-250;x<880;){
    const w=36+I(40);tower(x,255+I(76),w,312,4);x+=w-4+I(7);
  }
  for(let y=62;y<225;y++)p.rect(-256,y,1152,1,alpha('fff0cf',max(0,.26-abs(138-y)*.0035)));
  for(let y=200;y<568;y++)p.rect(-256,y,1152,1,alpha('21486c',.65*smooth(200,545,y)));
  return p
}

const NX=20,NY=12,MAX_X=NX-.5,MAX_Y=NY-.5,HOME=V(78,98);
function shell(p){
  // Floor slab, flashing, window spandrels and alternate vertical mullions.
  for(const side of [-1,1]){
    const first=side<0?-24*NY:24*(NX-NY),last=side<0?24*(NX-NY):24*NX;
    const deep=side<0?'254456':'486778',slate=side<0?'526b75':'90a6a3',glass=side<0?'527c95':'91baca';
    for(let x=first;x<last;x++){
      const y=round(side<0?24*MAX_Y+x*.5:24*MAX_X-x*.5);
      p.rect(x,y,1,1290,deep);
      for(let j=0;j<17;j++){
        const t=y+19+j*76,m=(x-first)%48;
        const lit=.1+.08*sin(x/33+j);
        const b=tint(glass,'cce7e6',lit);
        p.rect(x,t,1,66,tint(b,'20405b',clamp(j*.081+m*.003,.02,.51)));
        if(m>8&&m<15)p.rect(x,t,1,66,alpha('a2d8e5',.09));
        p.rect(x,t,1,6,'284254');p.rect(x,t+6,1,3,alpha(deep,.6));
        p.rect(x,t+60,1,2,slate);p.rect(x,t+62,1,12,deep);
        p.rect(x,t+67,1,1,slate);p.rect(x,t+69,1,5,alpha('192839',.35));
        if(m>=43||m===0)p.rect(x,t,1,66,m===45?slate:deep);
      }
      p.rect(x,y,1,2,'24394b');p.rect(x,y+2,1,4,slate);
      p.rect(x,y+6,1,2,deep);p.rect(x,y+8,1,6,side<0?'86999c':'abb9af');
      p.rect(x,y+14,1,1,'ced7c8');p.rect(x,y+15,1,5,deep);
      if((x-first)%48<2)p.rect(x,y+8,1,6,deep);
    }
  }
}
function flooring(p){
  const R=randomSequence(9182);
  const f=(a,n)=>((a%n)+n)%n;
  const tileCount=(x,y)=>((Math.imul(floor(x),1439)^Math.imul(floor(y),29597))&127)/127;
  for(let v=-12;v<12*(NX+NY-1);v++)for(let u=-NY*24;u<NX*24;u++){
    const X=(2*v+u+24)/48,Y=(2*v-u+24)/48;
    if(X<0||Y<0||X>=NX||Y>=NY)continue;
    const s=X+.335*Y,g=tileCount(X/2,Y/2);
    const sunlit=s>1.08&&s<19.79&&Y<7.35;
    const window=f(s,3.2),d=min(window,3.2-window);
    const penumbra=.05+.015*Y;
    const patch=Y>7.43&&X<5.21;
    const gap=Y>6.27&&Y<6.58;
    const edge=min(X,Y,NX-X,NY-Y);
    const daylight=(!sunlit||gap?0:smooth(.065-penumbra,.135+penumbra,d))*smooth(7.35,6.93,Y)*smooth(.74,1.09,Y);
    const cast=daylight*(s<3.2||s>18.6?.6:1);
    const grit=R();
    let c;
    if(X>4.1&&X<11.2&&Y>1.9&&Y<8.4){
      const row=floor(Y*2),m=f((Y*2),1),boardX=(X+row*1.377)/3.8;
      const k=tileCount(boardX,row);
      c=tint('c38c63','edb976',.28+k*.6);
      c=tint(c,'977566',.2*(1-daylight));
      c=tint(c,'ffe49b',.44*cast);
      if(m<.083||f(boardX,1)<.012)c=tint(c,'92604e',.57);
      else if(m<.16||f(boardX,1)<.023)c=tint(c,'ffe8b3',.54);
      else if(sin(Y*135+sin(X*4)*1.4+cos(X*.8))>.78&&R()>.35)c=tint(c,'8a5737',.14);
      else if(grit<.055)c=tint(c,'fff8c5',.22);
      const e=min(X-4.1,11.2-X,Y-1.9,8.4-Y);
      if(e<.05)c='84604b';else if(e<.105)c='f2ca8a';else if(e<.15)c='b88c66';
    }else{
      c=tint('aec2c2','ddd5c3',.26+.26*g+.25*X/NX+.1*Y/NY);
      if(patch)c=tint(c,'acb4b2',.58);
      c=tint(c,'ffdfac',.57*cast);
      if(f(X,2)<.041||f(Y,2)<.041)c=tint(c,'827e76',.29);
      else if(f(X,2)<.082||f(Y,2)<.082)c=tint(c,'fff1cf',.46);
      else if(grit<.013)c=tint(c,'697783',.23);
      else if(grit>.98)c=tint(c,'fff8ed',.45);
      if(R()<.05)c=tint(c,'999280',.07);
      if((abs(X-5.21)<.04&&Y>=7.43)||(abs(Y-7.43)<.04&&X<=5.21))c='a1a69c';
    }
    if(min(X,Y)<1.2)c=tint(c,'425967',.42*(1-min(X,Y)/1.2)**2);
    if(edge<.355){
      c=edge<.046?'273d4b':edge<.095?'f2debb':edge<.273?(f(edge===NX-X?Y:X,2)<.06?'505d64':'859291'):edge<.306?'555f64':'edf0d8';
    }
    p.put(u,v,c);
  }
  for(let i=0;i<220;i++){
    const x=R()*18.8,y=R()*10.8;
    if(x>3.5&&x<10.8&&y>1.2&&y<8)continue;
    const a=tile(x,y);
    p.line(a.x,a.y,a.x+R()*4,a.y-1,alpha(R()>.4?'fff5d2':'556875',R()*.24));
  }
}
// Wall coordinates are distances along a back wall and heights above the slab.
function wall(p,dir){
  const map=(s,z)=>[dir*round(s),round(s*.5)-12-round(z)];
  function pl(c,...a){const pts=[];for(let i=0;i<a.length;i+=2)pts.push(...map(a[i],a[i+1]));p.poly(c,...pts)}
  function ln(c,...a){const pts=[];for(let i=0;i<a.length;i+=2)pts.push(...map(a[i],a[i+1]));p.path(c,...pts)}
  function block(x,z,w,h,c){
    for(let i=x;i<x+w;i++){const [u,v]=map(i,z+h-1);p.rect(u,v,1,h,c)}
  }
  return {pl,ln,block,map};
}
function windowWall(p){
  const {pl,ln,block:b}=wall(p,1),N=NX*24;
  const frame='304a55',gasket='263e49',rail='6c9295',shine='e1dfbb';
  for(let i=0;i<N;i++){
    const y=round(i*.5)-12;
    p.rect(i,y-83,1,81,alpha('a2d9dc',.31));
    p.rect(i,y-79,1,63,alpha('f7f7d9',.115));
    p.rect(i,y-82,1,11,alpha('497d95',.19));
    p.rect(i,y-22,1,13,alpha('e8f2db',.15));
  }
  for(let s=0;s<N;s+=77){
    pl(alpha('f8f9d9',.26),s+29,78,s+45,78,s+13,19,s+5,37);
    pl(alpha('fafffc',.27),s+53,74,s+57,74,s+28,24,s+24,24);
    ln(alpha('fff9de',.37),s+12,15,s+53,83);
  }
  b(0,0,N,9,gasket);b(0,3,N,4,rail);b(0,7,N,2,'9fc1b9');b(0,9,N,1,shine);
  b(0,11,N,1,frame);b(0,21,N,1,'a2d6ce');b(0,22,N,2,'699398');
  b(0,24,N,1,'e0eee0');b(0,75,N,3,frame);b(0,77,N,1,'ccd9c1');
  for(let i=0;i<=N;i+=38){
    const heavy=i%76===0,w=heavy?6:3;
    b(i,7,w,75,frame);b(i+1,10,1,70,rail);b(i+w,8,1,73,'bfd8c5');
    if(heavy){
      b(i-2,2,8,83,frame);b(i,2,3,82,rail);b(i+2,9,1,74,shine);
      b(i-3,0,10,5,gasket);b(i,1,6,2,rail);
      b(i,17,1,4,shine);
    }
  }
  b(0,80,N,7,frame);b(0,80,N,1,rail);b(0,84,N,4,'608388');
  b(0,87,N,1,'ecdbad');b(0,89,N,1,gasket);
  pl('b9c6b4',0,89,N,89,N-6,95,0,95);
  ln(shine,0,94,N-6,94);
  for(const k of [0,228,474]){
    b(k,0,7,88,frame);b(k+3,0,3,88,rail);b(k+6,0,1,86,'a2b7a1');
    b(k-2,0,11,9,frame);b(k,3,7,2,rail);b(k,1,1,5,gasket);
    b(k-1,81,10,8,'223f4e');b(k+1,82,5,6,'62848a');b(k,88,9,1,shine);
  }
}
function entranceWall(p){
  const {pl,ln,block:b,map}=wall(p,-1),N=NY*24;
  const outline='3e5256',milk='fff1c8',green='799483';
  b(0,0,N,90,'eadbb7');
  for(let i=0;i<N;i++){
    const shade=.08+.12*(i/N)+.22*max(0,1-i/21);
    b(i,0,1,90,tint('ffeeca','8b918a',shade));
  }
  pl('f9e9be',12,82,137,82,106,48,54,43);
  pl('f9e9be',148,82,243,82,207,51,179,42);
  b(0,0,N,26,green);b(0,22,N,3,'516e66');b(0,24,N,2,'91a890');b(0,26,N,2,'f2d097');
  for(let i=0;i<N;i+=12){
    b(i,4,1,18,'647c6d');b(i+1,4,1,18,'8aa28b');
  }
  b(0,0,N,4,'405453');b(0,4,N,1,'546a5b');
  b(0,81,N,7,'c3b691');b(0,84,N,2,milk);b(0,87,N,3,'506569');
  pl('bdc9ba',0,89,N,89,N-6,95,0,95);
  ln(milk,0,94,N-6,94);
  for(const s of [6,262]){
    b(s,0,6,88,outline);b(s,1,3,85,'9aa698');b(s,4,1,84,'dfd4a2');
    b(s,82,7,6,'556963');
  }
  // Moulded teal entrance, frosted transom and brushed brass lever.
  const a=178;
  b(a-4,1,63,79,'b7a888');b(a-3,0,60,79,outline);b(a+2,1,53,76,'a2b9a5');
  b(a+1,1,51,75,'46676b');b(a+5,3,45,70,'25464d');b(a+7,4,42,67,'42676b');
  b(a+10,23,35,45,'29434d');b(a+12,25,31,41,'78a5aa');
  pl('91bbb7',a+13,65,a+42,65,a+42,51,a+12,32);
  pl('accaca',a+18,65,a+28,65,a+13,54,a+13,60);
  pl('a7c8c5',a+42,51,a+42,45,a+17,26,a+12,26);
  b(a+12,25,31,1,'ded9ac');b(a+26,25,2,41,'466769');
  b(a+10,9,35,10,'34565b');b(a+11,9,33,1,'75958a');
  b(a+2,3,2,74,'a9b59d');b(a+53,3,1,71,'cad9bd');
  b(a+42,28,5,13,outline);b(a+43,29,3,11,'cc9151');
  b(a+35,34,10,3,'ffc968');b(a+35,36,10,1,milk);
  b(a-17,28,7,10,'a89c81');b(a-16,30,6,8,'ffe5b6');b(a-14,33,2,3,'798d85');
  b(a+17,79,19,7,'234951');b(a+18,80,17,5,'4ea788');b(a+19,82,11,1,milk);
  // Small notice board with taped sheets, a plan and pins.
  b(70,33,62,41,'b6a17c');b(72,35,62,41,'70523e');
  b(74,37,58,37,'d1975d');b(75,38,56,35,'ac6944');
  b(76,39,54,33,'ca8c57');b(73,75,60,1,'eeb46d');
  b(102,46,23,20,'9c6147');b(104,47,22,21,'f7efd7');
  b(106,55,17,9,'93babe');b(107,56,15,7,'527892');
  b(109,56,5,7,'b4d4d2');b(115,58,7,3,'b4d4d2');b(107,51,13,1,'a2a298');b(107,49,8,1,'beb4a0');
  b(113,66,3,3,'db6343');b(79,54,14,15,'fbebbe');b(80,56,12,10,'608c8e');b(82,56,6,5,'d39b5c');b(85,67,3,3,'eb713f');
  b(94,41,8,8,'ed784c');b(83,42,7,8,'ffcd51');b(96,58,6,9,'ffd457');
  ln('fff0c7',79,71,94,71,103,67);
  b(144,38,15,21,'ae8e71');b(145,39,15,21,'fffae3');b(145,55,15,5,'d36347');
  for(let i=0;i<4;i++){b(147+i*3,49,2,2,'758d91');b(147+i*3,45,2,2,i===2?'cf6545':'9eaeaa')}
  // Utility pipes and a glazed wall light.
  b(14,34,3,47,'8c947e');b(14,37,1,44,milk);b(15,69,41,2,'948e7e');b(15,71,41,1,milk);
  b(42,53,25,5,'b5a37e');b(44,55,22,5,outline);b(45,55,20,2,'fff7b5');
  b(241,24,14,21,'4b6263');b(242,26,12,18,'cebfa8');b(244,38,8,4,'617c7c');b(244,30,6,1,'7d8e80');
}
function roomShell(){
  const p=new Surface(804,1480,-302,-112);
  shell(p);flooring(p);windowWall(p);entranceWall(p);
  box(p,-.58,-.58,.39,.39,0,94,'d9d6ba','41616a','859b8d','30474f','dfd4a6');
  box(p,-.54,MAX_Y-.28,.38,.32,0,87,'efe2c5','40565c','859b8d','324852','ede2b7');
  return p;
}
// A chair can only be entered and left from its own side of the desk.
const seats=[[6,3],[9,3],[6,6],[9,6]].map(([x,y])=>({x,y,dir:y===3?1:3,aisle:V(x+(x===6?-1:1),y)}));
const parcels=[[2,9,1],[2,10,0],[3,10,2],[18,8,0],[18,9,1]];
const plants=[[0,0,1.04],[17.35,.12,.97]];
const furnitureFootprints=[
 [5,4,10,5],[0,1,0,4],[12,0,16,0],[17,0,18,0],[0,0,0,0],
 ...parcels.map(([x,y])=>[x,y,x,y])
];
function panel(p,x,y,z,dir=1){
  const a=tile(x,y,z),u=round(a.x),v=round(a.y);
  const depth=i=>a.y+z+(i-u)*dir*.5+.6;
  const B=(x0,y0,w,h,c)=>{
    for(let i=round(x0);i<round(x0+w);i++){
      p.rect(u+i,v+round(i*.5*dir)-y0-h+1,1,h,c,depth(u+i));
    }
  };
  const L=(x1,y1,x2,y2,c)=>p.line(u+x1,v+x1*.5*dir-y1,u+x2,v+x2*.5*dir-y2,c,depth);
  return {B,L,u,v}
}
function cast(p,x,y,w,h,length=8,density=.28){
  const a=tile(x,y),b=tile(x+w,y),c=tile(x+w,y+h),d=tile(x,y+h);
  const ink='38465a',ox=round(length*1.04),oy=round(length*.28);
  p.fill([a.x-ox,a.y+oy,a.x,a.y,b.x,b.y,c.x,c.y,c.x-ox,c.y+oy,d.x-ox,d.y+oy],alpha(ink,density*.78));
  quad(p,x-.09,y-.02,w+.18,h+.16,0,alpha(ink,density));
  quad(p,x-.025,y-.025,w+.05,h+.075,0,alpha('233044',density+.08));
}
function groundDetails(p){
  // Woven mat inside the entrance.
  quad(p,-.24,6.92,1.25,2.34,0,'586662');
  quad(p,-.18,6.98,1.13,2.22,0,'af7950');
  for(let i=0;i<12;i++)planeLine(p,-.12+i*.088,7.02,-.12+i*.088,9.13,0,i%2?'cb9e6b':'a97950');
  cast(p,-.4,1,1,3.25,10);
  cast(p,12.43,-.39,4.06,1.02,17);
  for(const [x,y] of plants){
    const a=tile(x,y),u=a.x,v=a.y,r=randomSequence(572);
    p.oval(u-8,v+2,17,6,alpha('38465a',.17));
    for(let i=0;i<14;i++){
      const dx=r()*23-35,dy=r()*14+1;
      p.fill([u-4,v+1,u+dx*.62,v+dy*.53-2,u+dx,v+dy,u+dx*.64+3,v+dy*.6+2],alpha('344453',.095));
    }
    p.oval(u,v+1,12,5,alpha('293242',.2));p.oval(u,v+1,9,4,alpha('293242',.32));
  }
  for(const [x,y,k] of parcels)cast(p,x-.46,y-.46,.92,.92,k===1?18:9);
  cast(p,5.17,3.54,4.66,1.92,16,.175);
  for(const {x,y} of seats){
    const a=tile(x,y);
    p.oval(a.x-5,a.y+2,17,8,alpha('493d46',.2));p.oval(a.x,a.y+1,11,5,alpha('41343b',.18));
  }
  const R=randomSequence(818);
  for(let i=0;i<7;i++){
    const x=2+R()*1.18,y=8.4+R()*.23;
    quad(p,x,y,.11,.045,0,['aa774a','f4d79f','e5cc9d'][i%3]);
  }
}
function plant(p,x,y,z,s=1,pot='clay'){
  const a=tile(x,y,z),d=a.y+z,ox=round(a.x),oy=round(a.y);
  const R=randomSequence(11623+round(100*x+33*y));
  const old=p.depth;p.depth=d+1;
  const C=pot==='clay'?['68453c','a8583e','cf7242','ef9554','ffc273']:['42494a','767775','b7b7a3','e0d7ba','fff3cd'];
  const X=n=>ox+round(n*s),Y=n=>oy-round(n*s);
  function pl(c,...v){p.poly(c,...v.map((n,i)=>i%2?Y(n):X(n)))}
  function l(c,...v){p.path(c,...v.map((n,i)=>i%2?Y(n):X(n)))}
  function o(u,v,w,h,c){p.oval(X(u),Y(v),max(.5,w*s),max(.5,h*s),c)}
  o(0,1,8,3,C[0]);pl(C[0],-11,16,11,16,8,1,-8,1);
  pl(C[1],-10,15,10,15,7,1,-5,1,-8,3);
  pl(C[2],-4,13,10,14,7,2,3,0,-2,1);
  pl(C[3],5,14,9,15,7,4,5,2);l(C[4],7,9,7,12);
  o(0,14,11,4,C[0]);o(0,16,11,4,C[3]);o(0,16,9,3,'694636');
  l(C[4],-1,12,8,13,10,15);l(C[1],-8,14,-3,13);
  const colors=[['193f3d','285644','3e7650'],['24503d','3b7752','69985c'],['355d45','6a984e','a6bd58'],['255343','59945a','a8c965']];
  function leaf(x0,y0,x1,y1,w,k){
    const [dark,mid,light]=colors[k];
    const mx=(x0+x1)/2,my=(y0+y1)/2,dx=x1-x0,dy=y1-y0,n=hypot(dx,dy)||1;
    const u=dy*w/n,v=-dx*w/n;
    pl(dark,x0,y0,mx+u,my+v+1,x1,y1,mx-u,my-v-1);
    pl(mid,x0,y0,mx+u*.82,my+v*.82+1,x1,y1,mx,my-1);
    l(light,x0,y0,mx,my+1,x1,y1);
    if(w>4)l(mid,mx,my,mx-u*.55+dx*.12,my-v*.55+dy*.12);
  }
  for(let i=0;i<10;i++){
    const xx=(R()-.5)*17,yy=26+R()*24;
    l('254435',0,15,xx*.45,yy*.7,xx,yy);
    l('5c8545',1,16,xx*.45+1,yy*.7);
    leaf(xx*.63,yy*.82,xx*1.55,yy+8,3+R()*2,1+i%2);
  }
  for(let i=0;i<6;i++){
    const dir=i%2?1:-1,b=37-i*2.9,u=(13+R()*8)*dir;
    l('1c4539',2*dir,16,5*dir,b-2,u,b+1);
    leaf(4*dir,b-2,u+1,b+3,5,i%3);
    leaf(u*.73,b+1,u*1.2,b-11,4.3,(i+1)%4);
  }
  leaf(1,24,6,40,5.4,2);leaf(2,26,12,16,4,3);leaf(-1,18,-9,33,5,0);leaf(-1,26,-3,14,3,1);
  p.depth=old;
}
function parcel(p,x,y,k){
  const paint=['b97743','d38e4d','ca8757'][k],H=k===2?14:18;
  function carton(x,y,z,h,w=.9){
    const a=box(p,x-w/2,y-w/2,w,w,z,h,'f7c57b',paint,'ebac60','81513a','ffdb94');
    const {B}=panel(p,x-w/2,y+w/2,z);
    const l=round(w*24);
    B(1,1,l-2,1,'995a39');B(2,3,l-4,1,'d99b5b');
    B(3,h-7,6,5,'ffe6af');B(4,h-5,4,1,'977056');B(4,h-6,2,1,'977056');
    if(k!==2){
      quad(p,x-.1,y-w*.5,.2,w,z+h+1,'f6d69e',(u,v)=>v+z+h+1);
      planeLine(p,x,y-w*.48,x,y+w*.5,z+h+1,'cd9958');
      B(round(l/2)-2,h-4,5,5,'ebba77');
      B(round(l/2),h-3,1,4,'d3974f');
    }
    const r=panel(p,x+w*.5,y+w*.5,z,-1).B;
    r(3,h-8,6,2,'915437');r(4,h-9,4,1,'ffd48c');
    if(l>=18){
      r(l-8,3,6,1,'8a5233');
      for(let j=0;j<2;j++){
        r(l-7+j*3,5,1,4,'895034');
        r(l-8+j*3,7,3,1,'895034');
      }
    }
    return a;
  }
  carton(x,y,0,H);
  if(k===1)carton(x+.03,y-.025,H+1,13,.755);
  if(k===2){
    quad(p,x-.36,y-.37,.74,.72,H+1,'825036',(u,v)=>v+H+1);
    p.depth=tile(x,y).y+13;
    const a=tile(x,y,H);
    p.poly('a76741',a.x-21,a.y,a.x-1,a.y-10,a.x-6,a.y-18,a.x-25,a.y-8);
    p.poly('f9d698',a.x-1,a.y-10,a.x+20,a.y,a.x+26,a.y-8,a.x+6,a.y-17);
    for(let i=0;i<3;i++){
      let u=a.x-11+i*8,v=a.y-16+i%2*7;
      p.rect(u,v,7,18-i%2*5,['739ea0','e9dbc3','f3eee4'][i]);p.rect(u+5,v,2,15-i%2*4,'c7b194');
      p.oval(u+3,v,3,1.4,'ffefce');p.rect(u+2,v,2,1,'a08269')
    }
    p.poly('fcd188',a.x-21,a.y,a.x,a.y+10,a.x-3,a.y+15,a.x-25,a.y+5);
    p.poly('c07e46',a.x,a.y+10,a.x+21,a.y,a.x+26,a.y+4,a.x+4,a.y+15);
    p.path('fff2b4',a.x-21,a.y,a.x,a.y+10,a.x+20,a.y);
    p.depth=-30000;
  }
}
function cupboard(p){
  const x=-.34,y=1.07,w=.91,h=3.17;
  box(p,x,y,w,h,0,4,'554942','434347','433938','303538');
  box(p,x,y,w,h,3,39,'986947','a97548','805230','5c4735','dba063');
  const {B}=panel(p,x+w,y+h,0,-1);
  B(2,6,72,35,'5b4335');B(3,7,70,33,'413b32');
  for(const j of [0,1,2]){
    const s=3+j*24;
    B(s,7,22,13,'aa7347');B(s,8,21,12,'d69859');B(s+1,18,20,2,'f1b770');
    B(s+7,14,8,3,'845034');B(s+7,15,8,2,'624430');
    B(s+5,9,11,3,'e2bb7f');B(s+7,10,6,1,'987954');
    B(s-1,20,1,20,'ce8d55');B(s-1,19,1,2,'825338');
  }
  B(1,21,74,2,'c18651');B(1,22,74,1,'f5c27c');
  for(let i=0;i<4;i++){
    const col=['518886','9d5644','45666b','b98945'][i];
    B(4+i*5,23,4,13+(i%2),col);B(5+i*5,25,2,4,'ffdfa2');
    B(4+i*5,33,4,1,'d1b184');B(4+i*5,35,4,1,'dbbb8c');
  }
  B(29,23,17,12,'a88560');B(31,25,14,10,'dbb476');B(34,30,8,2,'845638');
  for(let i=0;i<5;i++)B(51+i%2,23+i*2,17,1+i%2,i%2?'e7dcb3':'adb7a7');
  B(55,33,14,3,'50928e');B(55,36,12,1,'a9d3c4');
  box(p,x-.035,y-.03,w+.075,h+.06,42,3,'e5ae67','b0794c','c78a51','694931','ffd291');
  for(let i=0;i<4;i++)box(p,-.17,2.42+i*.015,.56,.76,45+i*1.6,1.4,i===3?'d96f47':'ffedc8','a39580','dcc190','835a45');
  plant(p,.06,1.51,45,.51,'white');
  box(p,-.24,3.38,.68,.62,45,9,'ffc87b','ac7146','d59c64','74472f','fdd98f');
  const lip=panel(p,.44,4,45,-1).B;lip(4,4,7,3,'fff2bf');lip(5,5,5,1,'846547');
}
function cup(p,x,y,z,c='fff3c6'){
  const a=tile(x,y,z),d=a.y+z+1;
  p.oval(a.x-1,a.y,4,1.5,alpha('543429',.35),d);
  p.oval(a.x+3,a.y-3,2,2,'735649',d);p.oval(a.x+3,a.y-3,1,1,c,d);
  p.rect(a.x-3,a.y-6,6,6,'604d44',d);p.rect(a.x-2,a.y-5,5,5,c,d);
  p.rect(a.x-2,a.y-4,1,4,tint(c,'624031',.29),d);
  p.oval(a.x,a.y-5,2.7,1.4,c,d);p.oval(a.x,a.y-5,1.8,.5,'613523',d);
}
function counter(p){
  const x=12.45,y=-.35,w=4.08,h=.94;
  box(p,x,y,w,h,0,29,'325860','325459','2e5354','263f45');
  const {B}=panel(p,x,y+h,0);
  for(let j=0;j<4;j++){
    const k=j*24+1;
    B(k,4,23,24,'1e393f');B(k+1,5,21,22,j===2?'c9d3c6':'54817c');
    B(k+2,6,20,20,j===2?'a8bdb3':'456e67');
    B(k+2,24,19,2,j===2?'eff3d9':'6c9890');
    B(k+4,20,14,2,'2f4744');B(k+4,21,14,1,'f5c16b');
    if(j===2){B(k+1,18,21,1,'546560');B(k+5,10,2,6,'738279')}
    if(j===1){B(k+1,15,21,1,'2c4443');B(k+5,11,13,1,'eac179')}
  }
  B(0,2,97,2,'24383b');
  box(p,x-.06,y-.04,w+.14,h+.12,29,3,'e6af6c','ad764a','c88d50','6d4b36','ffdc88');
  // Coffee machine, tray, cups, a two-tier jar and recipe books.
  box(p,12.68,-.22,1.03,.73,32,1,'8b6949','6e4a31','705139','694c38');
  box(p,12.69,-.19,1,.66,33,16,'637473','36474c','26353a','1f333e','a2ad99');
  box(p,12.64,-.23,1.07,.75,49,3,'e18149','b55832','95422b','6b3e34','ffb366');
  const E=panel(p,12.69,.49,32).B;
  E(2,4,20,10,'212e35');E(1,16,22,3,'cc6b3c');
  E(3,16,5,2,'ffda77');E(14,16,2,2,'ffeb92');E(18,16,2,2,'f8f5c8');
  E(8,11,8,4,'a6a996');E(10,9,2,3,'d7dcc0');E(13,9,2,3,'d7dcc0');E(13,10,10,2,'4a4b43');E(2,3,20,1,'9b9f94');
  E(7,5,6,4,'efddb7');E(15,5,4,4,'e3b366');E(2,2,20,1,'d9d7b3');
  for(let i=0;i<2;i++)cup(p,12.99+i*.35,.1,52,i?'ffeaba':'f8ca77');
  box(p,14,.0,.53,.46,32,2,'bb804a','78442e','995c33','724831');
  cup(p,14.19,.21,34,'5dada7');cup(p,14.55,.28,32);
  for(let j=0;j<2;j++){
    const a=tile(14.76+j*.38,-.1,32),u=a.x,v=a.y,H=12-j*3,d=v+33;
    p.oval(u,v,4,2,'594d3e',d);p.rect(u-4,v-H,9,H,j?'f6d99a':'a26746',d);p.rect(u-3,v-H,2,H,'d19b70',d);
    p.rect(u-2,v-H+3,5,4,'ffe9b2',d);
    p.oval(u,v-H,4,2,'583e30',d);p.oval(u,v-H-1,3,1,'cf9866',d);
  }
  plant(p,16,.11,32,.56,'white');
}
function decorate(p){
  cupboard(p);counter(p);
  for(const [x,y,s] of plants)plant(p,x,y,0,s);
  for(const [x,y,k] of parcels)parcel(p,x,y,k);
}

function chair(p,x,y,reverse=false,amber=false){
  const a=tile(x,y),D=a.y,m=reverse?-1:1;
  const before=p.depth;
  const ink='20353f',metal='68848a',drop='132e38';
  const skin=amber?['793c29','b45c34','df823c','f6ac52','ffe094']:['1d383e','2d5153','3f7372','649894','9bc0a5'];
  const poly=(c,...pts)=>p.poly(c,...pts.map((v,i)=>i%2?v+a.y:v*m+a.x));
  const path=(c,...pts)=>p.path(c,...pts.map((v,i)=>i%2?v+a.y:v*m+a.x));
  const oval=(c,x,y,w,h)=>p.oval(a.x+x*m,a.y+y,w,h,c);
  p.depth=D-1;
  for(const [u,v] of [[11,1],[6,-5],[-5,-5],[-11,1],[-2,5]]){
    path(ink,0,-6,u,v-1,u,v+1);
    path(metal,0,-7,u,v-2);
    oval(drop,u,v,1.6,1.2);
  }
  poly(ink,-3,-11,2,-11,2,-4,0,-3,-3,-4);path(metal,-1,-9,-1,-5);
  p.depth=D;
  poly(ink,-14,-13,-2,-19,12,-14,12,-10,1,-4,-13,-10);
  poly(skin[1],-12,-12,0,-16,11,-13,11,-11,1,-6,-12,-10);
  poly(skin[3],-12,-13,-2,-18,11,-13,1,-8);
  path(skin[4],-11,-12,1,-8,9,-12);
  p.depth=D-6*m;
  if(!reverse){
    path(ink,4,-12,6,-24,9,-26,10,-15,8,-12);
    poly(ink,-1,-34,3,-36,18,-29,18,-14,15,-12,0,-19);
    poly(skin[2],1,-33,3,-34,16,-28,15,-15,2,-20);
    poly(skin[3],1,-33,4,-34,14,-28,13,-25,3,-29);
    path(skin[4],2,-34,5,-33,15,-28);path(skin[0],14,-26,14,-18,13,-16);
    path(skin[1],4,-25,11,-22);path(skin[3],4,-24,11,-21);
  }else{
    p.depth=D+7;
    poly(ink,-1,-24,15,-29,18,-27,17,-11,12,-7,4,-4,1,-5);
    poly(skin[1],1,-22,14,-28,16,-27,15,-12,4,-7,2,-8);
    poly(skin[2],2,-22,14,-27,14,-20,4,-14);
    path(skin[3],2,-22,13,-27,16,-27);path(skin[0],4,-19,13,-23);
    path(metal,9,-16,9,-10,3,-6);path(ink,8,-16,8,-10,3,-7);
    path(skin[4],3,-22,7,-24);
  }
  p.depth=before;
}
const TABLE_Z=21;
function screen(p,x,y,reverse,mode){
  const a=tile(x,y,TABLE_Z),u=a.x,v=a.y,d=a.y+TABLE_Z;
  const light='9fbdaf',rim='1d3139';
  const depth=(i,j)=>d+(i-u)*.5+.8;
  const left=x-.475;
  quad(p,left,y-.07,.95,.3,TABLE_Z+.2,alpha('62382d',.29),(i,j)=>j+TABLE_Z+.2);
  box(p,x-.18,y-.13,.36,.26,TABLE_Z+.6,1,'92adb1','4a5960','4b6063',rim);
  stub(p,x,y,TABLE_Z+1,TABLE_Z+11,'23393c',4);
  stub(p,x+.035,y,TABLE_Z+2,TABLE_Z+10,'7c9b9c',1);
  const {B,L}=panel(p,left,y,TABLE_Z);
  B(0,5,24,17,rim);
  B(1,5,22,1,'4a6269');B(2,21,21,1,'63858b');
  if(reverse){
    B(2,7,20,13,mode?'284964':'326568');B(2,18,20,2,mode?'689eaf':'628f8e');
    B(3,19,2,1,'ffbd80');B(6,19,1,1,'fff1c7');
    if(mode){
      B(3,8,5,9,'325973');B(10,12,10,4,'4c849f');
      B(10,15,4,1,'ffd391');B(10,13,6,1,'9ee7e6');B(10,10,8,1,'9bc3cd');
      B(16,9,3,3,'67bfa8');B(11,8,4,1,'f4a977');
    }else{
      B(4,9,3,8,'3f8383');B(8,16,7,1,'fbe39f');B(10,14,9,1,'8de4dc');
      B(10,12,5,1,'89baa6');B(8,10,9,1,'f0ae6d');
      B(8,8,4,1,'c6f7d2');
    }
    B(20,6,1,1,'86f2c1');
  }else{
    B(1,6,21,14,'364c54');B(1,19,19,1,'647880');B(2,7,5,11,'405d62');
    B(7,10,10,6,'263c48');B(9,12,5,2,'759295');B(10,13,4,1,'afbbb1');
    B(2,7,19,1,'283f4a');B(11,5,3,6,'213744');
  }
  p.line(u-11,v-22-6,u+11,v-22+5,light,depth);
  p.line(u+12,v-15,u+12,v,alpha('334b52',.6),depth);
  p.line(u+11,v-16,u+11,v-1,rim,depth);
}
function keyboard(p,x,y,rev,focus){
  const h=.33,w=.69,z=TABLE_Z+1;
  const l=x-w/2,t=y-h/2;
  const deep=focus?'304d55':'4b534e';
  quad(p,l,t,w,h,TABLE_Z+.6,'714c33',(i,j)=>j+TABLE_Z+.6);
  quad(p,l,t,w,h,z,deep,(i,j)=>j+z);
  for(let row=0;row<3;row++){
    for(let i=0;i<7;i++){
      const a=tile(l+.075+i*.09,t+.055+row*.1,z);
      p.rect(a.x,a.y,2,1,i===6&&row===1?'f0a149':(focus?'d0e7d3':'d5c499'),a.y+z+.4);
    }
  }
  const a=tile(x+(rev?-.64:.57),y,z);
  p.oval(a.x,a.y,3,2,'685244',a.y+z+.2);
  p.oval(a.x,a.y-1,2.5,1.7,focus?'deeee4':'e2e0bc',a.y+z+.4);
}
function furnishDesk(p){
  const R=randomSequence(656);
  for(const {x,y} of seats)chair(p,x,y,y>4,x===9&&y===3);
  for(let x of [5.32,9.68])for(let y of [3.73,5.27]){
    box(p,x-.08,y-.08,.16,.16,0,19,'465c5f','24373c','3e575b','1c3136','93aaa0');
  }
  box(p,5.25,4.42,4.5,.16,11,6,'667777','2a4248','405b5c','213337');
  // Supports and the cable tray remain behind the shins.
  for(const x of [5.58,8.1,9.28]){
    const a=tile(x,4.5,15);
    p.depth=a.y+16;
    p.path('344144',a.x-3,a.y,a.x-6,a.y+6,a.x,a.y+9,a.x+8,a.y+4,a.x+7,a.y);
  }
  p.depth=-30000;
  const w=4.76,h=1.94,x=5.12,y=3.53;
  box(p,x+.04,y+.04,w-.08,h-.08,15,3,'ac8556','825339','65462e','4b3931');
  box(p,x,y,w,h,18,3,'e2ac67','b87a43','d08f4d','62422f','ffdb89');
  const z=TABLE_Z;
  for(let i=0;i<4;i++){
    const x0=x+(i%2)*w*.5,y0=y+floor(i/2)*h*.5;
    quad(p,x0+.045,y0+.045,w/2-.09,h/2-.09,z+.2,i===1?'f6cf8d':'efbf78',(i,j)=>j+z+.2);
    for(let j=0;j<22;j++){
      const u=x0+.04+R()*2,v=y0+.05+R()*.86;
      planeLine(p,u,v,u+R()*.28,v,z+.3,alpha(j%2?'fff5bf':'bd7640',.34));
    }
  }
  planeLine(p,5.14,4.5,9.86,4.5,z+.4,'93643d');
  planeLine(p,7.5,3.54,7.5,5.47,z+.4,'97683a');
  for(const xx of [6,9]){
    for(const back of [false,true]){
      keyboard(p,xx+(!back&&xx===9?.05:0),back?5.12:3.82,back,!back&&xx===9);
      screen(p,xx-(xx===9&&!back?.29:.07),back?4.67:4.33,back,xx===9);
    }
  }
  // A narrow planter, a notebook, pencil tin and cups.
  box(p,7.12,4.15,.41,.61,z+.6,4,'424d40','b05537','c67547','703e2f','fcc482');
  plant(p,7.35,4.42,z+4,.28,'clay');
  box(p,7.64,4.86,.43,.42,z+.5,1,'d27746','ae4b33','a8553a','854130');
  planeLine(p,7.7,4.91,7.7,5.24,z+2,'ffe8b6');
  cup(p,8.1,3.78,z+1,'e6f0d7');cup(p,5.36,4.89,z+1,'579a9b');
  const a=tile(6.9,5.16,z+2);
  for(let k=0;k<3;k++)p.line(a.x+k,a.y-3,a.x+k*2-2,a.y-11-k%2*3,['954331','ed7b36','385668'][k],a.y+z+3);
  p.rect(a.x-2,a.y-5,6,6,'3b5e63',a.y+z+4);p.rect(a.x+1,a.y-5,2,5,'73a5a0',a.y+z+4);
  p.depth=-30000;
}
function steam(p,t){
  const cup=tile(14.55,.28,39);
  for(let i=0;i<2;i++){
    const k=(.55*t+.5*i)%1;
    for(let j=0;j<6;j++){
      const x=cup.x+sin(8*k+.46*j)*1.48+i-1;
      p.put(x,cup.y-k*12-j,alpha('fffde2',.62*sin(k*PI)*sin(j*.62)),cup.y+38);
    }
  }
}
// Sample the four-direction routes supplied by the server.
const axes=[V(1,0),V(0,1),V(-1,0),V(0,-1)], HALF_PI=PI/2;
const START=V(13,4);
const same=(a,b)=>a.x===b.x&&a.y===b.y;
const yawDelta=(a,b)=>((b-a+42)%4)-2;
const heading=(a,b)=>a.x<b.x?0:a.y<b.y?1:a.x>b.x?2:3;
const toward=yaw=>V(cos(yaw*HALF_PI),sin(yaw*HALF_PI));
const sideAt=yaw=>V(-sin(yaw*HALF_PI),cos(yaw*HALF_PI));
const passable=(x,y)=>x>=0&&x<NX&&y>=0&&y<NY&&!furnitureFootprints.some(r=>x>=r[0]&&y>=r[1]&&x<=r[2]&&y<=r[3]);
// Round only the inside of a turn. The heel strikes use the same curve as the body.
function onRoute(path,s){
  const last=path.length-1;
  s=clamp(s,0,last);
  const i=round(s),t=s-i,r=.36;
  if(i>0&&i<last&&abs(t)<r){
    const a=heading(path[i-1],path[i]),b=heading(path[i],path[i+1]);
    if(a!==b){
      const k=(t+r)/(2*r);
      const p=add(add(path[i],axes[a],-r*(1-k)**2),axes[b],r*k*k);
      return {p,yaw:a+yawDelta(a,b)*ease(k)};
    }
  }
  const k=min(last-1,floor(s));
  return {p:blend(path[k],path[k+1],s-k),yaw:heading(path[k],path[k+1])};
}
const SIDE_GAP=.144;
function foot(at,yaw,leg,lift=0,tilt=0){
  return {p:add(at,sideAt(yaw),leg*SIDE_GAP),yaw,lift,tilt,planted:lift<=.001};
}
const feetAt=(p,yaw)=>[-1,1].map(leg=>foot(p,yaw,leg));
const basePose=(p=START,yaw=1,seat=0)=>({
  p,yaw,headYaw:yaw,feet:feetAt(p,yaw),seat,workTime:0,clock:0,
  stride:0,sway:0,rise:0,turn:0,step:-1,phase:0,action:seat?'type':'idle'
});
const STEP=.256, PIVOT=.26;
function walkPose(path,i,t){
  const n=2*(path.length-1),j=clamp(i,0,n);
  const part=j===0?t*t:j===n?1-(1-t)**2:t;
  const d=mix(max(0,(j-.5)*.5),min(n*.5,(j+.5)*.5),part);
  const root=onRoute(path,d),q=basePose(root.p,root.yaw);
  q.step=j;q.phase=t;q.action='walk';
  const footIndex=j%2;
  const lead=abs(yawDelta(root.yaw,onRoute(path,d+.12).yaw))<1.1?onRoute(path,d+.12).yaw:root.yaw;
  q.headYaw=lead;
  // The loaded foot is evaluated at one immutable distance for its entire stance.
  const held=onRoute(path,j*.5),leg=footIndex?1:-1;
  q.feet[1-footIndex]=foot(held.p,held.yaw,-leg);
  const a=max(0,(j-1)*.5),b=min(n*.5,(j+1)*.5);
  const f=smooth(.045,.94,t),phase=clamp((t-.045)/.895);
  const moving=onRoute(path,mix(a,b,f));
  const weight=sin(phase*PI),scale=j===0||j===n?.73:1;
  q.feet[footIndex]=foot(moving.p,moving.yaw,leg,(4.5+.9*cos(phase*PI))*weight*scale,weight*cos(phase*PI)*2.5);
  q.rise=sin(PI*t)**2*1.34*scale;
  q.stride=j===0?smooth(0,.82,t):j===n?1-smooth(.05,1,t):1;
  q.sway=-leg*weight*.94;
  return q;
}
function turnPose(p,from,to,t){
  const delta=yawDelta(from,to),q=basePose(p,from+delta*smooth(.04,.95,t));
  q.action='turn';q.phase=t;q.headYaw=from+delta*smooth(0,.68,t);q.turn=sin(PI*t);
  for(let i=0;i<2;i++){
    const leg=i?1:-1;
    const early=leg*delta<0;
    const u=clamp(t*2-(early?0:1)),v=ease(u);
    q.feet[i]=foot(p,from+delta*v,leg,2.1*sin(u*PI),0);
  }
  q.sway=Math.sign(delta)*sin(t*TAU)*.62;
  q.rise=-q.turn*.7;
  return q;
}
// The renderer and every window sample the same immutable, timed route.
const elapsed=(p,now)=>max(0,(now-p.at)/1000);
const busy=(p,now=clock())=>elapsed(p,now)<p.duration;
const occupied=(p,now=clock())=>p.seat>=0&&!busy(p,now);
const partAt=(p,t)=>p.moves.find(m=>t<m.start+m.len-1e-9);
function placed(point,dir=1,seat=-1,at=clock()){
  return {x:point.x,y:point.y,dir,seat,at,epoch:0,duration:0,moves:[]};
}
function frame(p,now){
  const t=elapsed(p,now), m=partAt(p,t);
  let q;
  if(!m){
    q=basePose(V(p.x,p.y),p.dir,Number(p.seat>=0));
    if(q.seat)q.workTime=t-p.duration;
  }else{
    const dt=t-m.start,f=clamp(dt/m.len);
    if(m.kind==='walk'){
      const n=2*(m.path.length-1),beat=(m.offset+f*m.len)/STEP,i=min(n,floor(beat));
      q=walkPose(m.path,i,clamp(beat-i));
    }else if(m.kind==='turn'){
      q=turnPose(m.p,m.from,m.to,(dt+m.cut)/PIVOT);
    }else{
      const rising=m.kind==='stand',u=mix(m.from,rising?0:1,f);
      q=basePose(m.p,m.dir,u);
      q.phase=u;q.action=m.kind;
      q.workTime=rising?min(m.typing,.29)*(1-smooth(0,.16,f)):0;
    }
  }
  q.clock=p.epoch+t;
  return q;
}
function station(p){return seats.findIndex(v=>same(v,p))}
// Gus is drawn in articulated parts. Body pixels are kept in the same local
// coordinates when a joint moves, with half-sample precision for the pose.
const ORIGINAL={
 ink:'18262e',edge:'393440',skinLine:'754338',skin:'ffbf8b',shade:'df875b',glow:'ffda9e',
 eye:'212938',iris:'2c6863',brow:'644039',white:'fff8d8',
 hair0:'565262',hair1:'89899a',hair2:'bcb9bf',hair3:'e4dbcd',hair4:'fff1d3',
 zip:'f5a532',gold:'ffda69',ochre:'b7622f',
 deep:'1d3739',shadow:'254845',green:'326052',fern:'468069',mint:'80ac81',
 dark:'272c3a',denim:'393f50',blue:'4f5a70',light:'747c86',sole:'dfcaad'
};
// Cache only the parts a choice can affect. The default colors stay exact.
const fabrics=new Map();
let G=ORIGINAL;
function outfit(look){
  const {hair,dye,skin,coat,cloth}=look;
  const headKey=hair*36+dye*6+skin,coatKey=coat*6+cloth,key=headKey*24+coatKey;
  if(fabrics.has(key))return fabrics.get(key);
  const c={...ORIGINAL,headKey,coatKey,skinId:skin,style:coat,hairStyle:hair};
  if(dye!==3){
    const [d,m,b,h]=palette.dye[dye].map(v=>v.slice(1));
    Object.assign(c,{hair0:tint(d,'17162d',.35),hair1:d,hair2:m,hair3:b,hair4:h,brow:d});
  }
  if(skin!==1){
    const [s,m,h]=palette.skin[skin].map(v=>v.slice(1));
    Object.assign(c,{skinLine:tint(s,'351e2b',.52),skin:m,shade:s,glow:h});
  }
  if(cloth!==0){
    const [d,m,b,h]=palette.cloth[cloth].map(v=>v.slice(1));
    Object.assign(c,{deep:tint(d,'151c32',.42),shadow:d,green:m,fern:b,mint:h});
  }
  if(fabrics.size>120)fabrics.clear();
  fabrics.set(key,c);return c;
}
const artCache=new Map();
function piece(key,paint,edge=G.ink){
  if(key.startsWith('head'))key+=':'+G.headKey;
  else if(key.startsWith('coat'))key+=':'+G.coatKey;
  else if(!key.startsWith('sole'))key+=':'+G.skinId;
  if(artCache.size>=768)artCache.clear();
  if(artCache.has(key))return artCache.get(key);
  const q=new Surface(52,50,-26,-34),p=new Surface(52,50,-26,-34);
  const B=(c,x,y,w=1,h=1)=>q.rect(x,y,w,h,c),P=(c,...pts)=>q.poly(c,...pts),L=(c,...pts)=>q.path(c,...pts);
  paint(P,B,L);
  let x0=20,x1=-20,y0=10,y1=-30;
  for(let y=-33;y<=14;y++)for(let x=-25;x<=24;x++){
    const c=q.get(x,y);
    if(c)p.put(x,y,c);
    else if(edge&&(q.get(x-1,y)||q.get(x+1,y)||q.get(x,y-1)||q.get(x,y+1)))p.put(x,y,edge);
    else continue;
    x0=min(x0,x);x1=max(x1,x);y0=min(y0,y);y1=max(y1,y);
  }
  const res=new Surface(x1-x0+1,y1-y0+1,x0,y0);
  res.paste(p,p.x,p.y);artCache.set(key,res);
  return res
}
const bearing=a=>((round(a*2)%8)+8)%8;
function isLeft(k){return k>=2&&k<=4}
// Half headings bridge the four main views without rescaling the skull.
function head(direction,blink,down){
  const k=min(abs(direction-2),16-abs(direction-2));
  const back=k>=5,front=k===0,profile=k>=3&&k<=4;
  return piece('head'+[k,Number(blink&&!back),Number(down&&!back)].join(':'),(P,B,L)=>{
    const hair=(v,...a)=>P(G['hair'+v],...a),light=(...a)=>L(G.hair4,...a);
    if(G.hairStyle)underHair(P,B,L,k);
    if(back){
      if(k!==8){
        const face=k===5?12:k===7?9:10;
        P(G.shade,4,-12,face,-12,face,-6,face-2,-3,5,-2,2,-6);
        P(G.skin,7,-10,face,-9,face,-5,face-2,-4,6,-6);
        if(k===5){B(G.shade,11,-5,1,2);B(G.skin,5,-4,5,3);B(G.skin,12,-6,2,2)}
        L(G.skinLine,6,-8,7,-7,7,-6);
      }
      if(G.hairStyle)hairBack(P,B,L,k);else{
      hair(0,-12,-13,-9,-18,-2,-20,6,-19,11,-13,10,-8,8,-10,7,-7,5,-8,4,-3,1,-3,0,-1,-2,-2,-5,-1,-6,-3,-8,-3,-10,-6,-12,-6,-11,-10,-13,-11);
      hair(1,-12,-13,-8,-18,0,-20,7,-18,10,-13,9,-9,6,-11,5,-6,3,-8,0,-4,-3,-6,-3,-4,-7,-6,-8,-5,-9,-8,-12,-8,-11,-11);
      hair(2,-12,-13,-8,-18,-4,-20,4,-20,9,-17,12,-12,11,-11,10,-12,10,-10,7,-13,6,-9,4,-12,3,-9,2,-7,1,-9,-2,-6,-3,-9,-7,-8,-6,-11,-10,-9,-10,-12);
      hair(3,-11,-13,-8,-18,-4,-20,3,-20,8,-18,11,-13,9,-15,8,-12,5,-16,5,-13,3,-10,3,-15,-1,-10,0,-14,-4,-11,-2,-15,-7,-12,-6,-15);
      hair(4,-11,-13,-7,-18,-3,-20,1,-20,-5,-17,-8,-14,-8,-16);
      light(4,-18,6,-17,8,-15);L(G.hair1,-8,-8,-6,-8,-3,-10);
      L(G.hair3,4,-15,5,-12,4,-11);
      L(G.hair2,-11,-14,-13,-13,-12,-12);
      if(k>=7)hair(1,5,-7,9,-8,8,-4,6,-3,4,-5);
      }
      if(k===5){
        hair(1,-2,-8,5,-12,4,-9,1,-4,-3,-3);
        hair(2,-5,-11,4,-14,2,-9,0,-8,0,-10,-4,-7);
        B(G.shade,5,-9,3,4);B(G.skin,5,-9,2,3);
        L(G.skinLine,6,-8,7,-7,7,-6);B(G.glow,5,-9,2,1);
        L(G.hair4,6,-17,9,-15,10,-13);
      }
    }else{
      hair(0,-12,-13,-9,-17,2,-19,9,-15,11,-9,8,-5,2,-1,-5,-1,-7,-3,-9,-3,-9,-5,-11,-5,-10,-8,-12,-9);
      hair(1,-12,-12,-7,-10,-5,-6,-8,-4,-8,-7,-10,-7);
      const s=profile?2:front?-3:k===1?-1:0;
      const left=front?-9:profile?-4:k===1?-8:-6,right=front?9:profile?12:10;
      P(G.skinLine,left,-11,right-2,-14,right,-10,right,-4,right-2,-1,right-4,0,s+1,0,left,-3,left-2,-8);
      P(G.shade,left,-11,right-1,-13,right,-7,right-1,-3,right-3,-1,s+1,-1,left+1,-4);
      P(G.skin,left+1,-9,s+5,-13,right-1,-11,right,-6,right-1,-3,right-4,-1,s+1,-1,left+2,-4);
      P(G.glow,s-3,-8,s+1,-8,s+3,-4,s,-3,s-3,-5);
      L(G.shade,s-3,-4,s,-4);B(G.shade,s-3,-5);
      if(!front){
        const x=profile?k===3?-5:-3:k===1?-8:-6;
        B(G.skinLine,x-2,-8,5,4);B(G.skin,x-2,-9,4,4);B(G.shade,x-1,-8,2,2);
        L(G.skinLine,x-1,-8,x,-8,x,-7);B(G.glow,x-2,-9,3,1);B(G.skin,x,-5);
      }else{
        B(G.shade,9,-8,2,4);B(G.glow,9,-8);B(G.shade,-10,-8,2,4);B(G.glow,-10,-8);
      }
      function eye(x,y,w,flip){
        L(G.brow,x-1,y-3,x+1,y-4,x+w-1,y-3);
        if(blink){L(G.eye,x,y,x+1,y+1,x+w-1,y);return}
        B(G.white,x,y,w,3);B(G.eye,x-1,y-1,w+1,1);
        const at=x+(flip?0:w-3);
        B(G.eye,at,y-1,3,4);B(G.iris,at+1,y+1,2,2);B(G.white,at,y);
        if(down){B(G.eye,x,y-1,w,1);B(G.eye,at,y,3,1);B(G.white,at,y+1)}
      }
      const yy=-7;
      if(front){
        eye(-6,yy,4,false);eye(3,yy,4,true);
        B(G.shade,0,-4);L(G.skinLine,-1,-2,1,-2,2,-3);
      }else if(k===1){
        eye(-4,yy,4,false);eye(5,yy,3,true);
        B(G.glow,3,-6);B(G.shade,3,-5);
        L(G.skinLine,2,-3,4,-3,5,down?-3:-4);
      }else if(profile){
        eye(k===3?3:6,yy,4,false);
        if(k===3){B(G.eye,10,yy-1,1,3);B(G.brow,9,yy-3,2)}
        B(G.skin,12,-6,k===3?1:2,2);B(G.shade,12,-4);B(G.skinLine,k===3?8:10,-3,2,1);
      }else{
        eye(-1,yy,4,false);eye(6,yy,3,true);
        B(G.glow,5,-6);B(G.shade,5,-5);B(G.glow,6,-4);
        L(G.skinLine,4,-3,6,-3,7,down?-3:-4);
      }
      if(G.hairStyle)hairFront(P,B,L,k);else{
      hair(1,-13,-12,-9,-18,-5,-20,4,-20,10,-17,12,-11,11,-10,10,-13,9,-15,6,-12,4,-8,3,-11,1,-12,-2,-8,-3,-6,-4,-10,-6,-11,-10,-8,-10,-10,-12,-9,-11,-12);
      hair(2,-13,-12,-10,-17,-5,-20,4,-20,9,-18,11,-14,11,-12,9,-14,8,-16,6,-14,5,-10,4,-9,4,-13,1,-12,-2,-10,-3,-8,-4,-10,-8,-11,-11,-10,-9,-12);
      hair(3,-12,-13,-9,-17,-4,-20,3,-20,9,-18,11,-14,8,-16,7,-16,5,-12,5,-15,1,-14,-3,-11,-6,-11,-3,-14,-8,-12,-11,-13);
      hair(4,-12,-13,-8,-18,-4,-20,0,-20,-4,-18,-8,-15);
      hair(4,-9,-14,-4,-15,2,-19,3,-19,0,-16,-4,-14);
      L(G.hair1,-11,-12,-7,-12,-3,-14,-1,-16);
      L(G.hair4,-7,-13,-3,-15);
      L(G.hair3,-5,-10,-3,-11,1,-14);
      L(G.hair4,-5,-11,-2,-12,1,-14);
      L(G.hair0,3,-9,3,-8);L(G.hair3,8,-16,10,-15,11,-13);
      if(front||k===1){
        hair(2,-5,-17,-2,-16,-1,-10,-3,-12);
        hair(3,-6,-16,-2,-18,-2,-13);B(G.hair2,8,-12,2,3);
      }
      if(profile){
        hair(1,-12,-12,-6,-11,-3,-13,-4,-9,-8,-6,-9,-8,-11,-6,-10,-9);
        hair(2,-13,-12,-6,-11,-8,-8,-9,-10,-11,-8);
        hair(2,0,-12,5,-15,4,-10,2,-7,1,-10);
        L(G.hair4,-5,-11,-2,-12,2,-15);
      }
      }
    }
    if(G.hairStyle)return;
    // The same hooked lock and small side tuft appear from every view.
    const offset=max(0,2-min(k,8-k));
    hair(2,offset-5,-19,offset-5,-22,offset-2,-23,offset+1,-23,offset-2,-22,offset-3,-19);
    light(offset-5,-21,offset-4,-22,offset-2,-23,offset,-23);
    L(G.hair2,7,-18,9,-18,10,-20+offset,10,-17);
    B(G.hair4,8,-18);
    if(k===1||k===7)L(G.hair2,-10,-18,-9,-17);
    if(k>=2&&k<6)L(G.hair4,8,-18,10,-16,11,-14);
  },G.edge);
}
function coat(k){
  return piece('coat'+k,(P,B,L)=>{
    const back=k>=4&&k<=6,side=k===3||k===7;
    const a=side?7:9;
    if(G.style)return otherCoat(P,B,L,k,a,back,side);
    P(G.deep,-a,-12,-6,-17,-3,-19,5,-19,a,-14,a,-5,a-1,-1,5,0,-6,0,-a,-2);
    P(G.shadow,-a,-12,-4,-16,4,-17,a-1,-12,a-1,-4,4,-2,-5,-2,-a,-4);
    P(G.green,-a+1,-12,-3,-17,4,-16,a-2,-11,5,-5,1,-3,-5,-4);
    P(G.fern,-7,-13,-3,-16,1,-13,-5,-9,-6,-5);
    L(G.ink,-7,-2,-2,-1,6,-1,8,-2);
    L(G.shadow,-6,0,4,0);L(G.fern,-6,-3,-1,-2,4,-2);
    if(back){
      P(G.deep,-9,-15,-8,-17,-5,-19,5,-19,8,-16,7,-12,2,-7,-2,-6,-7,-9);
      P(G.green,-8,-15,-5,-18,5,-18,7,-15,5,-12,-1,-8,-6,-10);
      P(G.fern,-7,-16,5,-17,6,-15,1,-14,-6,-13);
      L(G.mint,-7,-16,-3,-17,4,-17);L(G.ochre,-4,-18,4,-18,5,-16);
      B(G.zip,3,-18,2,4);B(G.gold,3,-18,1,3);
      L(G.fern,-4,-5,1,-4,4,-5);
    }else{
      const zip=k===1?0:side?6:3;
      P(G.ink,-5,-19,6,-18,zip,-10);
      P(G.deep,-10,-14,-8,-18,-5,-20,zip,-13,zip,-10,-5,-14);
      P(G.green,-9,-15,-7,-19,-4,-19,zip,-12,-5,-15);
      L(G.zip,-9,-17,-6,-19,-3,-18,zip-1,-14);
      L(G.mint,-8,-16,-6,-17,-3,-16,zip,-12);
      P(G.shadow,zip,-11,6,-18,8,-15,7,-13);
      L(G.fern,zip,-12,6,-16,7,-16);
      B(G.ink,zip-1,-11,2,11);
      B(G.blue,zip,-9,1,8);B(G.ochre,zip-1,-11,3,4);
      B(G.zip,zip-1,-11,2,3);B(G.gold,zip-1,-11,1,2);
      L(G.deep,zip-5,-8,zip-7,-4);
      L(G.fern,zip-4,-8,zip-6,-4);B(G.mint,zip-4,-8);
      if(!side)L(G.ink,zip+3,-8,zip+5,-4);
    }
  })
}
function sneaker(k,roll){
  return piece('sole'+k+roll,(P,B,L)=>{
    const back=k>=4&&k<=6,straight=k===1||k===5;
    const toe=straight?3:5;
    P(G.dark,-3,-4,2,-4,toe,-2,toe,0,-3,0);
    B(G.blue,-2,-4,4,1);B(G.light,-2,-3,3,1);
    if(!back){
      B(G.sole,-3,-1,toe+4,2);B(G.white,-1,-1,toe+2,1);B(G.white,2,-2,toe-1,1);
      B(G.ink,0,-3,2,1);
    }else{
      B(G.sole,-3,0,toe+4,1);B(G.white,3,-1,toe-2,1);B(G.ink,-3,-2,6,1);B(G.light,0,-2,2,1);
    }
    if(roll>0){B(G.sole,-3,-1,3);B(G.light,-3,0,2)}
    if(roll<0){B(G.white,2,-2,toe-1);B(G.sole,2,-1,toe-1)}
  })
}

// Pose geometry is in room pixels. Contact points always come from world space.
const snapHalf=x=>round(x*2)*.5;
// Palm targets are measured along the keys, in room coordinates.
function seatKey(q,i,z){
  const back=q.yaw===3;
  if(q.yaw===0||q.yaw===2){const sign=q.yaw===0?1:-1;return tile(sign*.8,(i?.179:-.179)*sign,z)}
  const dx=back?(i?.179:-.179):(i?-.085:.273)-(q.p.x===9?0:.05);
  return tile(dx,back?-.88:.79,z);
}
function skeleton(q){
  const root=project(q.p),x=snapHalf(root.x),y=snapHalf(root.y);
  const k=bearing(q.yaw),front=toward(q.yaw),side=sideAt(q.yaw);
  const f=V(front.x-front.y,(front.x+front.y)*.5),l=V(side.x-side.y,(side.x+side.y)*.5);
  const bend=smooth(.025,.56,q.seat),rest=smooth(.16,.71,q.seat);
  const reach=smooth(.44,.96,q.seat);
  const lean=bend*(1-smooth(.34,.78,q.seat)*.59);
  const breathe=sin(q.clock*2.47)*(.44-.27*q.stride-.2*rest);
  const settle=sin(PI*smooth(.45,.87,q.seat));
  const tuck=rest*1.4+settle*.51;
  const hip=V(l.x*.7*q.sway+f.x*(-bend*1.65+rest*1.5),
    -16.55-q.rise+tuck+rest*1.9+l.y*.6*q.sway);
  const anchor=V(hip.x+f.x*(.55*q.stride+lean*2.2),hip.y-.32*breathe+lean*.7);
  const neck=V(anchor.x+f.x*(.75+lean*2.5+q.stride*.56),anchor.y-16.75-breathe+lean*.68);
  const typing=smooth(.06,.29,q.workTime);
  const gaze=clamp(rest*.88-typing*.58*smooth(-.55,.33,sin(q.clock*1.85))+.28*settle);
  const face=V(neck.x+f.x*.58*gaze,neck.y+gaze*.88);
  const legs=[],arms=[];
  for(let i=0;i<2;i++){
    const leg=i?1:-1,foot=q.feet[i],v=project(foot.p);
    const shoe=V(snapHalf(v.x)-x,snapHalf(v.y-foot.lift)-y);
    const delta=sub(foot.p,q.p),ahead=(delta.x*front.x+delta.y*front.y);
    const pivot=add(hip,l,leg*3.18);
    const ankle=V(shoe.x,shoe.y-4);
    const knee=blend(pivot,ankle,.53);
    const kneeBend=bend*5.5+foot.lift*.72+max(0,ahead)*3+.31+q.turn*.78;
    knee.x+=kneeBend*f.x;
    knee.y+=kneeBend*(f.y*.28-.29)-rest*2.6;
    legs.push({pivot,knee,ankle,shoe,foot,leg,ground:snapHalf(v.y)-y});
    const shoulder=V(anchor.x+l.x*leg*7.2,anchor.y-13.1+l.y*leg*3.6);
    const swing=-ahead*23*q.stride;
    const free=V(anchor.x+l.x*leg*(9.7+.28*q.stride)+f.x*(swing+.46+2.9*bend),
      hip.y+.35+l.y*leg*4.2+f.y*swing-abs(swing)*.38-1.85*bend-.4*q.rise);
    const pulse=(q.clock*3.32+.21*sin(3.11*q.clock)+(i?.49:0))%1;
    const phrase=(q.clock*.32)%1;
    const tapping=typing*smooth(.02,.093,phrase)*(1-smooth(.79,.91,phrase));
    const press=smooth(.08,.34,pulse)*(1-smooth(.38,.96,pulse));
    const target=seatKey(q,i,24.2+tapping*(.52-press*1.62));
    const palm=blend(free,target,reach);
    palm.y-=sin(reach*PI)*4.2;
    const elbow=blend(shoulder,palm,.49);
    elbow.x+=l.x*leg*1.9-f.x*(1.34+1.5*reach);
    elbow.y+=1.5+3.56*reach+abs(swing)*.27;
    arms.push({shoulder,elbow,palm,leg,reach,press:press*tapping});
  }
  const near=l.y>=0?1:0,eyeBeat=(q.clock+.59)%3.75;
  return {x,y,k,hip,anchor,face,legs,arms,near,gaze,reach,front:f,
    eyesClosed:eyeBeat<.115||(q.seat>.32&&q.seat<.43),dir:((round(q.headYaw*4)%16)+16)%16};
}
// A tapered capsule keeps a constant outline around elbows and knees.
function strokeJoint(s,a,b,r0,r1,col,offsetX=0,offsetY=0){
  const ax=a.x*2+offsetX*2,ay=a.y*2+offsetY*2;
  const bx=b.x*2+offsetX*2,by=b.y*2+offsetY*2;
  const dx=bx-ax,dy=by-ay,len=max(.00001,dx*dx+dy*dy),r=max(r0,r1)*2;
  const x0=ceil(min(ax,bx)-r),x1=floor(max(ax,bx)+r),y0=ceil(min(ay,by)-r),y1=floor(max(ay,by)+r);
  const c=color(col);
  for(let y=y0;y<=y1;y++)for(let x=x0;x<=x1;x++){
    const t=clamp(((x-ax)*dx+(y-ay)*dy)/len);
    const u=x-ax-t*dx,v=y-ay-t*dy,radius=2*mix(r0,r1,t);
    if(u*u+v*v<=radius*radius)s.put(x,y,c);
  }
}
function stamp(s,p,a,flip=false){
  const x=round(a.x*2)+(flip?-p.x-p.w+1:p.x)*2-1;
  s.paste(p,x,round(a.y*2)+p.y*2-1,p.x,p.y,p.w,p.h,2,s.depth,flip);
}
function paintLeg(s,g){
  const {pivot:a,knee:b,ankle:c,shoe,foot}=g;
  const part=(pad,col)=>{
    strokeJoint(s,a,b,4.43-pad,3.84-pad,col);
    strokeJoint(s,b,c,3.84-pad,3.69-pad,col);
  };
  part(0,G.ink);part(.95,G.dark);
  strokeJoint(s,a,b,1.88,1.6,G.denim,-.83,-.4);
  strokeJoint(s,b,c,1.76,1.42,G.denim,-.64,-.48);
  strokeJoint(s,blend(a,b,.42),b,.57,.69,G.blue,-1.69,-.63);
  strokeJoint(s,blend(b,c,.33),blend(b,c,.72),1.28,1.48,G.blue,-.68);
  const k=bearing(foot.yaw),roll=foot.planted?0:Math.sign(round(foot.tilt));
  stamp(s,sneaker(k,roll),V(shoe.x,shoe.y-1),isLeft(k));
}
function hand(typing,pressed){
  return piece(typing?(pressed?'press':'typing'):'open',(P,B,L)=>{
    if(typing){
      P(G.shade,-3,0,-2,-2,1,-2,3,0,2,1,-3,1);
      B(G.skin,-2,-1,5,2);B(G.glow,-2,-1,3,1);
      B(G.skin,-3,pressed?1:0,1);B(G.skin,-1,1,1);
      if(pressed){B(G.glow,-3,0);B(G.shade,-3,2)}else B(G.shade,-3,1);
      B(G.skinLine,-2,1);B(G.skinLine,0,1);
    }else{
      P(G.shade,-2,-2,2,-2,2,1,0,2,-2,1);
      B(G.skin,-2,-2,4,3);B(G.glow,-2,-1,1,2);
      B(G.skinLine,1,1,1);B(G.skin,2,-1,1,2);
    }
  },G.edge)
}
function paintArm(s,g,near,flipped){
  const {shoulder:a,elbow:b,palm:h,reach}=g;
  const typing=reach>.8;
  const c=blend(b,h,1-3.95/max(4,dist(b,h)));
  const rim=blend(b,c,.85);
  const sleeve=near?G.green:G.shadow;
  strokeJoint(s,a,b,4.55,4.12,G.ink);
  strokeJoint(s,b,c,4.12,3.43,G.ink);
  strokeJoint(s,a,b,3.52,3.18,near?G.shadow:G.deep);
  strokeJoint(s,a,b,2.72,2.28,sleeve,-.51,-.49);
  if(near){
    strokeJoint(s,a,blend(a,b,.67),1.58,.86,G.fern,-1.6,-.82);
    strokeJoint(s,a,blend(a,b,.25),.77,.58,G.mint,-2.27,-1.53);
  }
  s.depth++;
  stamp(s,hand(typing,g.press>.7),h,flipped&&!typing);
  strokeJoint(s,b,rim,3.25,2.73,near?G.shadow:G.deep);
  strokeJoint(s,b,rim,2.34,2.06,sleeve,-.39,-.73);
  strokeJoint(s,blend(b,rim,.1),blend(b,rim,.66),.74,.51,near?G.fern:G.green,-1.24,-1.52);
  strokeJoint(s,rim,c,3.15,2.92,G.ink);
  strokeJoint(s,rim,c,2.16,1.98,G.deep);
  strokeJoint(s,rim,c,1.18,1.2,G.shadow,-.66,-.61);
  if(!G.style){
    const tab=blend(a,b,.22);
    const x=round(tab.x*2),y=round(tab.y*2);
    s.rect(x-4,y-7,8,9,G.ink);s.rect(x-2,y-7,6,8,G.ochre);
    s.rect(x-2,y-7,4,6,G.zip);s.rect(x-2,y-7,2,4,G.gold);
    s.rect(x-4,y,5,2,G.gold);
  }
}
function inkGus(s,q,g){
  s.clear();
  s.depth=0;
  s.oval(-12,3,32,9,alpha('483a4c',.14));
  s.oval(-2,1,23,7.4,alpha('31394c',.19));
  for(const {shoe,ground,foot} of g.legs)s.oval(shoe.x*2,ground*2,10,3.6,alpha('312c3b',.36-foot.lift*.054));
  s.depth=1;paintLeg(s,g.legs[1-g.near]);
  s.depth=2;paintLeg(s,g.legs[g.near]);
  s.depth=3;paintArm(s,g.arms[1-g.near],false,isLeft(g.k));
  s.depth=5;stamp(s,coat(g.k),g.anchor,isLeft(g.k));
  s.depth=6;paintArm(s,g.arms[g.near],true,isLeft(g.k));
  s.depth=8;stamp(s,head(g.dir,g.eyesClosed,g.gaze>.6),g.face,g.dir>2&&g.dir<10);
}
const heroSheet=()=>new Surface(144,164,-72,-134,true);
function heroFrame(q,props,s,look){
  G=outfit(look);
  const g=skeleton(q);
  inkGus(s,q,g);
  const x=g.x+s.x*.5,y=g.y+s.y*.5;
  if(props){
    for(let j=0;j<s.h;j++){
      const v=floor(y+j*.5),row=(v-props.y)*props.w-props.x;
      for(let i=0;i<s.w;i++){
        const n=j*s.w+i;
        if(!s.data[n])continue;
        const u=floor(x+i*.5),layer=s.z[n],z=props.z[row+u];
        let d=layer?g.y+1:v;
        if((layer===4||layer===7)&&g.reach>0)d=max(d,v+25);
        if(z>d+.5)s.data[n]=0;
      }
    }
  }
  return {s,x,y,g};
}

// The part origin is the chin. Follow each head turn instead of scaling a flat front view.
function underHair(P,B,L,k){
  const {hairStyle:id,hair0:d,hair1:m,hair2:c,hair3:l,hair4:h}=G;
  const x=-round(11*sin(k*PI/8));
  if(id===2){
    P(d,x-4,-16,x+2,-12,x+1,-4,x-2,3,x-9,5,x-7,0,x-10,2,x-7,-6,x-9,-11);
    P(m,x-5,-15,x,-12,x-2,-5,x-4,2,x-8,4,x-5,-2,x-8,0,x-6,-7,x-7,-12);
    P(c,x-5,-13,x-2,-11,x-3,-4,x-6,0,x-5,-5,x-6,-9);
    L(l,x-6,-11,x-6,-8,x-5,-6);B(h,x-6,-10,1,2);
    B(G.ochre,x-5,-15,4,5);B(G.zip,x-5,-15,2,4);B(G.gold,x-5,-14);
  }else if(id===3){
    P(d,-13,-12,-10,-16,-4,-12,-2,1,-6,4,-11,5,-9,3,-15,4,-13,1);
    P(m,-12,-9,-5,-11,-4,1,-7,3,-13,3,-11,1);
    L(c,-12,-8,-12,0,-13,2);
    if(k<3||k>=5){
      P(d,5,-14,11,-14,13,-7,12,2,14,5,6,4,5,1);
      P(m,7,-8,11,-11,11,1,12,3,8,2);
      L(d,7,-4,8,2,11,4);
    }
  }else if(id===4){
    const b=round(x*.74);
    P(d,b-7,-18,b-7,-25,b-4,-29,b+2,-30,b+6,-27,b+7,-22,b+4,-18);
    P(m,b-6,-21,b-6,-26,b-3,-29,b+2,-29,b+5,-26,b+6,-23,b+4,-20);
    P(c,b-6,-24,b-4,-28,b+1,-29,b+4,-27,b+1,-26,b-2,-22);
    L(l,b-6,-25,b-3,-28,b,-28);B(h,b-4,-27,2);
    L(c,b+4,-26,b+4,-23,b+1,-21);
    L(G.ochre,b-6,-21,b+5,-22);L(G.gold,b-4,-21,b+1,-21);
  }
}
function curls(P,B,L,k,back){
  const rim=[[-10,-14],[-8,-18],[-3,-20],[2,-19],[6,-18],[10,-15]];
  for(const [x,y] of rim){
    B(G.hair1,x-4,y-2,8,5);B(G.hair2,x-3,y-3,6,5);
    B(G.hair3,x-2,y-3,4,1);B(G.hair4,x-3,y-2,2,1);
    B(G.hair1,x+2,y,1,2);
  }
  if(!back){
    for(const [x,y] of [[-10,-10],[-5,-13],[0,-12],[6,-13],[10,-11]]){
      const u=x+round(k*.47);
      B(G.hair1,u-3,y,6,2);B(G.hair2,u-2,y-2,5,3);
      L(G.hair3,u-2,y,u-1,y-2,u+2,y-2);
    }
  }
}
function hairFront(P,B,L,k){
  const {hair0:d,hair1:m,hair2:c,hair3:l,hair4:h,hairStyle:id}=G;
  const a=k*2;
  P(m,-13,-11,-10,-18,-5,-21,4,-20,10,-18,12,-14,12,-10,8,-13,2,-12,-2,-10,-8,-9,-11,-6);
  P(c,-13,-11,-10,-17,-4,-20,4,-20,10,-17,12,-12,8,-14,2,-13,-2,-11,-7,-12,-9,-8);
  P(l,-12,-13,-9,-17,-5,-20,2,-20,7,-18,3,-18,0,-16,-6,-15,-9,-12);
  L(h,-11,-14,-7,-18,-4,-19,-2,-19);B(h,-8,-15,2);
  if(id===1){
    curls(P,B,L,k,false);
    B(c,-12,-12,3,5);B(l,-12,-10,1,2);B(m,-11,-7,2,3);
  }else if(id===3){
    P(m,-13,-12,-8,-17,-7,-11,-9,-7,-9,1,-6,4,-14,2,-13,-1);
    P(c,-13,-12,-10,-16,-9,-9,-11,-5,-10,2,-12,1);
    L(l,-12,-12,-12,-7,-11,-4);B(h,-12,-9,1,2);
    if(k<2){B(c,10,-12,3,12);B(l,11,-9,1,7);B(m,10,0,4,2)}
    for(let i=-8;i<=9;i+=4){
      const x=min(10,i+a*.5),y=i===0?-10:-11;
      B(m,x-2,-15,4,16+y);B(c,x-2,-16,3,16+y);B(l,x-2,-15,2,2);
    }
    L(h,-7,-16,-2,-17,2,-17);B(l,8,-16,2);
    B(G.ochre,-10,-10,4,2);B(G.gold,-10,-10,3,1);
  }else{
    const v=min(8,-2+a);
    P(m,-11,-11,-6,-14,v+2,-17,v,-13,v-5,-10,v-9,-8,v-8,-11);
    P(c,-12,-12,-5,-14,v+1,-18,v-3,-13,v-8,-10);
    L(l,-8,-12,-3,-14,v,-17);B(h,-4,-14,2);
    L(m,v+1,-16,9,-13,11,-10);L(l,7,-17,10,-15,11,-13);
    if(id===4){
      L(d,-11,-10,-10,-7,-10,-3,-9,-2);L(l,-11,-12,-11,-8);
      if(k<2)L(m,10,-13,10,-8,11,-5);
      B(G.gold,-9,-3,2,2);B(G.white,-9,-3);
    }else{
      L(m,-10,-11,-10,-7,-11,-5);L(h,-9,-11,-10,-8);
      L(d,v+2,-13,v+3,-11,v+3,-8);
    }
  }
}
function hairBack(P,B,L,k){
  const {hair0:d,hair1:m,hair2:c,hair3:l,hair4:h,hairStyle:id}=G;
  const base=id===3?4:-2,s=k===5?7:11;
  P(d,-13,-11,-9,-18,-3,-21,4,-20,10,-16,11,-11,s,base-2,5,base,2,base-1,-2,base+1,-11,base,-13,-7);
  P(m,-13,-12,-9,-18,-3,-20,5,-20,10,-15,s,base-4,5,base-1,-2,base-2,-10,base-1);
  P(c,-13,-11,-10,-17,-5,-20,4,-20,9,-17,s,-11,3,-9,-1,-6,-5,-9,-10,-6);
  P(l,-12,-13,-8,-18,-3,-20,2,-20,8,-17,9,-14,2,-16,-5,-13,-9,-11);
  L(h,-11,-14,-7,-18,-3,-19,0,-19);B(h,-8,-14,2);
  for(const i of [-9,-5,-1,3,6])L(c,i,-10,i+1,-7,i+1,base-3);
  if(id===1)curls(P,B,L,k,true);
  if(id===3){L(l,-12,-11,-11,-3,-10,2);L(c,7,-10,8,0,10,3)}
  if(id===2){
    const x=-round(10*sin(k*PI/8));
    B(G.ochre,x-3,-15,8,4);B(G.zip,x-3,-15,7,2);B(G.gold,x,-15,3);
    P(d,x-4,-11,x+3,-12,x+5,-8,x+3,-3,x+5,3,x-3,1,x-5,-6);
    P(c,x-3,-11,x+2,-11,x+3,-8,x+1,-3,x+3,1,x-2,-1);
    L(l,x-2,-10,x,-8,x-1,-4);B(h,x-2,-10,2);
  }
}
// Distinct hoodie, button-down and bib silhouettes, fitted to the same shoulders.
function otherCoat(P,B,L,k,a,back,side){
  const {shadow:d,green:m,fern:l,mint:h,deep:e,ink,white:w}=G;
  const u=k===1?0:side?6:3;
  if(G.style===1){
    P(e,-a,-13,-6,-17,5,-18,a,-13,a,-1,6,1,-7,1,-a,-2);
    P(d,1-a,-12,-4,-16,5,-16,a-1,-9,a-1,-2,-7,-2);
    P(m,2-a,-12,-3,-16,4,-15,a-2,-8,5,-3,-5,-3);
    L(l,-6,-11,-6,-6,-4,-4);L(m,-6,-1,5,-1);
    P(e,-10,-16,-8,-21,-4,-23,6,-22,9,-17,6,-12,0,-9,-7,-11);
    P(l,-9,-17,-6,-21,4,-21,8,-18,5,-14,0,-12,-7,-13);
    P(m,-8,-17,-5,-20,5,-20,7,-17,3,-15,-2,-13);
    L(h,-8,-17,-5,-20,1,-20);
    if(!back){
      L(e,-7,-17,u,-12,7,-17);B(w,u-2,-13,1,5);B(w,u+1,-13,1,4);
      L(d,u-6,-3,u-4,-6,u+2,-6,min(7,u+4),-3);
      L(l,u-4,-6,u,-6);
    }
    return;
  }
  P(d,-a,-12,-6,-17,-3,-19,4,-19,a,-13,a,-2,5,0,-5,0,-a,-2);
  P(m,1-a,-12,-5,-17,5,-17,a-1,-12,a-2,-2,-6,-2);
  P(l,2-a,-13,-3,-16,0,-13,-4,-6,-6,-4);
  L(h,-6,-13,-4,-15,-2,-15);
  if(G.style===2){
    B(G.dark,-7,-2,14,2);B(G.gold,u-1,-2,3,2);
    if(!back){
      L(d,u,-15,u-1,-3);
      P(w,-6,-17,u-1,-15,u-3,-11,-7,-15);P(w,u,-15,6,-17,7,-14,u+2,-11);
      for(let i=0;i<3;i++)B(w,u-1,-11+i*3,1,1);
      B(h,u-6,-10,4,1);L(d,u-6,-9,u-5,-7,u-3,-7,u-2,-9);
    }else{L(h,-6,-16,6,-16);L(d,0,-12,0,-4)}
  }else{
    P(G.dark,-7,-17,-4,-17,-2,-11,3,-11,5,-17,8,-16,6,-8,7,-1,5,1,-6,1,-7,-3,-5,-10);
    B(G.denim,-5,-9,11,9);B(G.blue,-4,-8,7,4);
    L(G.light,-6,-16,-4,-10);L(G.light,6,-16,4,-10);
    if(back)L(G.blue,-4,-15,4,-9);
    else{B(G.gold,-4,-11,2,2);B(G.gold,4,-11,2,2);B(G.light,-3,-7,6,1)}
  }
}
// The sky and the architecture never need to be repainted when Gus moves.
const WIDE=V(96,132),ZOOMS=[1,1.25,1.5,2,2.5,3,4];
const depthSurface=()=>new Surface(804,578,-302,-112,true);
function makeStage(){
  const sky=paintCity(),room=roomShell(),props=depthSurface();
  groundDetails(room);decorate(props);furnishDesk(props);
  return {sky,room,props};
}
function makeMarker(mode){
  const m=new Surface(52,29,-26,-14);
  const t=mode==='target',dark=t?'1b624f':'387a74',light=t?'fffbcc':'fffee9';
  const c=t?'59dba0':'81efc8';
  const path=(x,y,ink)=>m.path(ink,x,y-11,x+22,y,x,y+11,x-22,y,x,y-11);
  m.fill([0,-11,22,0,0,11,-22,0],alpha(c,t?.4:.22));
  path(0,1,alpha(dark,t?.93:.5));path(0,0,alpha(light,t?1:.92));
  if(t){
    m.poly(dark,0,-3,5,0,0,3,-5,0);
    m.poly(light,0,-2,4,0,0,2,-4,0);
  }
  return m;
}
function canvas2D(w,h){
  const c=document.createElement('canvas');c.width=w;c.height=h;
  const ctx=c.getContext('2d');ctx.imageSmoothingEnabled=false;
  return ctx;
}
function upload(p,canvas=canvas2D(p.w,p.h)){
  const bytes=new Uint8ClampedArray(p.data.buffer,p.data.byteOffset,p.data.byteLength);
  canvas.putImageData(new ImageData(bytes,p.w,p.h),0,0);
  return canvas;
}
class Camera{
  constructor(){
    this.zoom=1.5;this.p=HOME;
    this.resize(640,360,1);
  }
  resize(w,h,ratio){
    this.w=w;this.h=h;this.dpr=ratio;
    this.unit=min(w/550,h/333,max(w/640,h/590));
    this.set(this.zoom,this.aim||this.p);
  }
  set(zoom,position){
    this.aim=position;this.zoom=clamp(zoom,1,4);
    this.css=this.unit*this.zoom/1.5;
    const mx=max(6,405-this.w*.37/this.css),my=max(5,254-this.h*.37/this.css);
    this.p=V(clamp(position.x,WIDE.x-mx,WIDE.x+mx),clamp(position.y,WIDE.y-my,WIDE.y+my));
    this.scale=this.css*this.dpr;
    this.x=round((this.w*.5-this.p.x*this.css)*this.dpr);
    this.y=round((this.h*.5-this.p.y*this.css)*this.dpr);
  }
  at(p){return V((this.x+this.scale*p.x)/this.dpr,(this.y+this.scale*p.y)/this.dpr)}
  world(p){return V((p.x*this.dpr-this.x)/this.scale,(p.y*this.dpr-this.y)/this.scale)}
  pin(zoom,at,world){
    const s=this.unit*clamp(zoom,1,4)/1.5;
    this.set(zoom,V(world.x-(at.x-this.w/2)/s,world.y-(at.y-this.h/2)/s));
  }
}
const cam=new Camera(),portraitAim=V(34,98);
const initialView=()=>cam.set(1.5,window.innerWidth<window.innerHeight*1.1?portraitAim:HOME);
const scenery=makeStage();
const {room,props}=scenery;
const city=upload(scenery.sky).canvas,architecture=upload(room).canvas,fixed=upload(props).canvas;
const hover=upload(makeMarker('hover')).canvas,goal=upload(makeMarker('target')).canvas;
const stage=canvas2D(props.w*2,props.h*2);
const cloud=tile(14.55,.28,39);
const vapor=new Surface(20,27,round(cloud.x)-9,round(cloud.y)-23);
const steamCanvas=canvas2D(vapor.w,vapor.h);
const actors=[],dirty=[];
const raster=()=>({surface:heroSheet(),ctx:canvas2D(144,164)});
function restore(x,y,w,h){
  stage.clearRect(x*2,y*2,w*2,h*2);
  stage.drawImage(fixed,x,y,w,h,x*2,y*2,w*2,h*2);
}
restore(0,0,props.w,props.h);
// All characters share a 2x world plane. Moving the camera never changes the foot anchors.
function render(list,t){
  for(const rect of dirty)restore(...rect);
  dirty.length=0;
  vapor.clear();steam(vapor,t);upload(vapor,steamCanvas);
  const cx=vapor.x-props.x,cy=vapor.y-props.y;
  stage.drawImage(steamCanvas.canvas,cx*2,cy*2,vapor.w*2,vapor.h*2);
  dirty.push([cx,cy,vapor.w,vapor.h]);
  list.sort((a,b)=>a.q.p.x+a.q.p.y-b.q.p.x-b.q.p.y);
  for(let i=0;i<list.length;i++){
    const actor=list[i],r=actors[i]??=raster();
    const a=heroFrame(actor.q,props,r.surface,actor.look);
    upload(a.s,r.ctx);
    const x=a.x-props.x,y=a.y-props.y;
    stage.drawImage(r.ctx.canvas,x*2,y*2);
    dirty.push([floor(x),floor(y),a.s.w/2+1,a.s.h/2+1]);
  }
}
function background(ctx,cover=false){
  const {width:w,height:h}=ctx.canvas;
  const bg=max(w/820,h/740,min(w/640,h/360));
  const focus=max(320,546-.35*w/bg);
  const dx=round(w/2-bg*(focus-scenery.sky.x)),dy=round(h*(cover?.71:.5)-bg*(180-scenery.sky.y));
  ctx.setTransform(bg,0,0,bg,dx,dy);
  ctx.drawImage(city,0,0);
  ctx.resetTransform();
}
function paint(ctx,pick,point){
  const z=cam.scale;
  ctx.clearRect(0,0,ctx.canvas.width,ctx.canvas.height);
  ctx.setTransform(z,0,0,z,cam.x,cam.y);
  ctx.drawImage(architecture,room.x,room.y);
  if(pick&&(!point||!same(pick,point))){
    const v=project(pick);ctx.drawImage(hover,v.x-26,v.y-14);
  }
  if(point){
    const v=project(point);ctx.drawImage(goal,v.x-26,v.y-14);
  }
  ctx.drawImage(stage.canvas,props.x,props.y,props.w,props.h);
  ctx.resetTransform();
}
function size(canvas,w,h){
  const d=min(2.5,window.devicePixelRatio||1,3840/max(w,h));
  canvas.width=round(w*d);canvas.height=round(h*d);
  canvas.getContext('2d').imageSmoothingEnabled=false;
  return d;
}
function layout(isCover,reset){
  const w=window.innerWidth,h=window.innerHeight,ratio=size(world,w,h);
  size(sky,w,h);background(pixelContext(sky),isCover);
  if(isCover){
    const narrow=matchMedia('(max-width:740px) and (max-aspect-ratio:25/23),(max-aspect-ratio:100/117)').matches;
    const z=narrow?min(w*.99/780,h*.49/472):min(w*.55/780,h*.80/472);
    const cx=narrow?w*.5:w*.729,cy=narrow?h*(h<700?.554:.517):h*.128;
    cam.css=z;cam.scale=z*ratio;cam.dpr=ratio;
    cam.x=round((cx-96*z)*ratio);cam.y=round((cy+106*z)*ratio);
  }else{
    const centered=reset||cam.zoom===1.5&&(cam.aim===HOME||cam.aim===portraitAim);
    cam.resize(w,h,ratio);
    if(centered)initialView();
  }
}
const studioSprite=raster(),workTables=[];
function workTable(yaw){
  if(workTables[yaw])return workTables[yaw];
  const p=new Surface(112,102,-56,-70,true);
  chair(p,0,0,yaw>=2,true);
  if(yaw===0||yaw===2){
    for(let i=0;i<p.data.length;i+=p.w){
      p.data.subarray(i,i+p.w).reverse();p.z.subarray(i,i+p.w).reverse();
    }
  }
  const a=axes[yaw],side=sideAt(yaw),u=a.x*.83,v=a.y*.83;
  for(const d of [-.59,.59]){
    box(p,u+side.x*d-.06,v+side.y*d-.06,.12,.12,0,19,'465c5f','24373c','3e575b','1c3136','93aaa0');
  }
  const w=a.x?.72:1.48,h=a.x?1.48:.72;
  box(p,u-w/2,v-h/2,w,h,18,3,'efbf78','bd7749','a75d37','754537','ffdb89');
  if(a.y)keyboard(p,u,v,yaw===3,true);
  else{
    quad(p,u-.165,v-.345,.33,.69,TABLE_Z+1,'304d55',(i,j)=>j+TABLE_Z+1);
    for(let i=-3;i<=3;i++)for(let j=-1;j<=1;j++){
      const key=tile(u+j*.1,v+i*.09,TABLE_Z+1);
      p.rect(key.x,key.y,2,1,'d0e7d3',key.y+TABLE_Z+1.4);
    }
  }
  return workTables[yaw]={p,image:upload(p).canvas};
}
function preview(look,rot=0,action='idle',time=0){
  const yaw=(1+rot)%4,point=V(0,0);
  let q;
  if(action==='walk'){
    const path=Array.from({length:8},(_,i)=>add(point,axes[yaw],i));
    const beat=(time/STEP)%2;
    q=walkPose(path,4+floor(beat),beat%1);
  }else{
    q=basePose(point,yaw,Number(action==='work'));q.workTime=1;
  }
  q.clock=time;
  const a=heroFrame(q,action==='work'?workTable(yaw).p:null,studioSprite.surface,look);
  upload(a.s,studioSprite.ctx);
  return studioSprite.ctx.canvas;
}
function portrait(c,look,part){
  const ctx=pixelContext(c);ctx.clearRect(0,0,c.width,c.height);
  const pic=preview(look);
  const clip=part==='coat'?[47,69,50,34]:[38,6,68,68];
  ctx.drawImage(pic,...clip,0,0,c.width,c.height);
}
function vignette(){
  const p=new Surface(48,66,-24,-58);
  plant(p,0,0,0,.84);
  return upload(p).canvas;
}
const sprig=vignette();
function deskStamp(g){
  g.drawImage(fixed,-21-props.x,60-props.y,190,131,4,1,104,72);
  g.drawImage(sprig,87,10,40,55);
}
function studioBackground(g){
  g.drawImage(city,365-scenery.sky.x,23-scenery.sky.y,300,178,0,0,180,107);
}
function drawBackdropPlants(g){
  g.drawImage(sprig,-4,66);
  g.drawImage(sprig,144,75,40,55);
}
function studioHero(g,look,rot,action,time){
  const s=preview(look,rot,action,time),work=action==='work';
  const scale=work?.77:.88;
  g.save();g.translate(90,149);g.scale(scale,scale);
  if(work)g.drawImage(workTable((rot+1)%4).image,-112,-140,224,204);
  g.drawImage(s,-72,-134);g.restore();
}
// Screen and floor coordinates are paired so a wall click can never become a floor click.
const fixtures=[
  {kind:'calendar',label:'每日签到',at:V(-152,15),w:10,h:14},
  {kind:'board',label:'成员与邀请',at:V(-103,-18),w:32,h:20},
  {kind:'door',label:'切换公司',at:V(-205,51),w:29,h:40}
];
function seatTarget(i){
  const s=seats[i],a=project(s);
  return {kind:'seat',i,at:V(a.x+(s.dir===3?-5:5),a.y-17),label:'入座'};
}
function actorTarget(a){
  return {kind:'peer',uid:a.uid,at:project(a.q.p,32)};
}
function pick(point,list,uid,touch){
  const v=cam.world(point);
  let best=null,score=Infinity;
  function offer(target,dx,dy,w,h,extra=0){
    const size=(touch?21:14)/cam.css;
    if(abs(dx)>max(w,size)||abs(dy)>max(h,size))return;
    const d=dx*dx+dy*dy+extra;
    if(d<score){score=d;best=target}
  }
  for(const f of fixtures){
    const x=v.x-f.at.x,y=v.y-f.at.y;
    offer(f,x,y+x*.5,f.w,f.h);
  }
  const wall=best;
  for(let i=list.length-1;i>=0;i--){
    const a=list[i];if(a.uid===uid)continue;
    const at=project(a.q.p),dx=v.x-at.x,dy=v.y-at.y;
    if(abs(dx)<14&&dy<=0&&dy>=-55){
      const d=dx*dx+(dy+clamp(-dy,20,45))**2;
      if(!wall||d<score)return actorTarget(a);
    }
    offer(actorTarget(a),dx,dy+32,13,22);
  }
  if(wall)return best;
  for(let i=0;i<seats.length;i++){
    const s=seats[i],v1=project(s),x=(v.x-v1.x)*(s.dir===3?-1:1),y=v.y-v1.y;
    if((x>=-3&&x<=19&&y>=-37&&y<=-10)||(abs(x)<=14&&y>=-19&&y<6))return seatTarget(i);
    offer(seatTarget(i),x-5,y+16,13,16,12);
  }
  if(best)return best;
  const cell=ground(v.x,v.y),p=V(round(cell.x),round(cell.y));
  if(!passable(p.x,p.y)||props.get(v.x,v.y)>>>24>160)return null;
  const i=station(p);return i>=0?seatTarget(i):{kind:'floor',p,at:project(p)};
}
function locationFor(p){return V(round(p.x),round(p.y))}
function isClear(p){return passable(p.x,p.y)&&station(p)<0}
return {cam,clock,extraSize:size,layout,background,render,paint,portrait,studioHero,studioBackground,drawBackdropPlants,deskStamp,
  seats,fixtures,busy,occupied,placed,frame,project,pick,isClear,locationFor,
  seatTarget,actorTarget,reset:initialView,wide:()=>cam.set(1,WIDE),ZOOMS};
}
