'use strict';
const data=JSON.parse(document.getElementById('source').textContent);
const $=id=>document.getElementById(id);
const text=(id,s)=>{$(id).textContent=s};
function element(tag,value,css){
  const item=document.createElement(tag);
  if(value!==undefined)item.textContent=value;
  if(css)item.className=css;
  return item;
}
function group(id,labels,initial,choose){
  const root=$(id);
  function select(k){
    [...root.children].forEach((button,i)=>button.setAttribute('aria-pressed',String(i===k)));
    choose(k);
  }
  labels.forEach((label,i)=>{
    const btn=element('button',label);
    btn.type='button';
    btn.addEventListener('click',()=>select(i));
    root.append(btn);
  });
  select(initial);
  return select;
}
function slide(x){
  $('divider').value=String(x);
  $('divider').setAttribute('aria-valuetext','左图 '+x+'%');
  $('imageBox').style.setProperty('--split',x+'%');
  document.querySelector('.start').hidden=x<17;
  document.querySelector('.end').hidden=x>83;
  document.querySelector('.guide').hidden=x<1||x>99;
}
function zoom(value){
  $('zoom').setAttribute('aria-pressed',String(value));
  $('imageBox').style.setProperty('--zoom',value?2:1);
  text('zoom',value?'恢复 1×':'放大 2×');
}
function showChapter(index){
  const info=data.chapters[index];
  for(const name of ['topic','kind','left','right','caption','explain','context','detail'])text(name,info[name]);
  text('edition','01  /  RENDER LAB   •   '+info.version);
  $('after').src=data.media[info.b];$('before').src=data.media[info.a];
  $('after').alt=info.topic+' · '+info.right;$('before').alt=info.topic+' · '+info.left;
  $('facts').replaceChildren();$('facts').hidden=!info.facts;
  for(const [name,value] of info.facts||[]){
    const row=element('div');row.append(element('dt',name),element('dd',value));$('facts').append(row);
  }
  $('mini').hidden=!info.map;
  if(info.map)$('miniMap').src=data.media[info.map];
  $('imageBox').style.setProperty('--x',info.x+'%');$('imageBox').style.setProperty('--y',info.y+'%');
  slide(48);zoom(false);
}
$('divider').addEventListener('input',e=>slide(Number(e.target.value)));
$('zoom').addEventListener('click',()=>zoom($('zoom').getAttribute('aria-pressed')!=='true'));
$('leftOnly').onclick=()=>slide(100);$('rightOnly').onclick=()=>slide(0);$('midpoint').onclick=()=>slide(50);
group('chapters',data.chapters.map(v=>v.title),0,showChapter);
for(const [name,value,description] of data.proofs){
  const card=element('article');
  card.append(element('h3',name),element('b',value),element('p',description));
  $('proofs').append(card);
}
const mode={
  base:['基础','TAA、固定日光阴影和 GPU 视锥剔除。反射沿用全局环境光。'],
  balanced:['默认','基础配置加局部反射探针。首次拍摄在预热阶段完成。'],
  high:['高画质','TAA、混合反射、四级 PCSS、接触阴影和 GPU 遮挡剔除。'],
  cpu:['CPU 逐批','在主机端做视锥测试，深度和着色分别提交可见批次。'],
  mdi:['GPU 视锥','计算着色器写入绘制命令，按模型与材质合并提交。'],
  hiz:['GPU 遮挡','沿用 GPU 视锥剔除，使用当前帧的层级深度跳过被遮挡批次。']
};
const methodology={
  gpu_ms:'取同步采样的 GPU 中位数，覆盖六个渲染阶段。画面显示、界面和截图读回另计。',
  gpu_p95_ms:'第 95 百分位体现较慢帧。短样本不覆盖所有卡顿和持续负载下的降频。',
  cpu_ms:'主机提交可能包含驱动等待。低于预算仅表示 CPU 提交环节满足这一时间条件。',
  queued_ms:'独立重放相同的镜头序列，整段时间除以帧数。窗口显示、输入和垂直同步另计。',
  sync_ms:'让 CPU 在每帧末等待时间戳查询完成。这一口径包含等待，和交互时的并行方式不同。'
};
const imported=new Map();
let h=720;
const metricNames=['cpu_ms','gpu_ms','gpu_p95_ms','sync_ms','queued_ms'];
const rowKey=r=>r.preset==='street'?r.mode:r.preset;
const rowsFor=(rows,scene,track)=>rows.filter(r=>r.scene===scene&&+r.track===track);
function chart(){
  const selected=$('scene').value,track=selected==='HarborStatic'?0:1;
  const scene=track?selected:'Harbor',metric=$('metric').value,budget=1000/Number($('budget').value);
  const order=scene==='Harbor'?['cpu','mdi','hiz']:['base','balanced','high'];
  const ref=rowsFor(data.timing[h],scene,track),extra=rowsFor(imported.get(h)||[],scene,track);
  const v=(r,key)=>Number(r.find(o=>rowKey(o)===key)[metric]);
  const bound=Math.max(...[...ref,...extra].map(r=>+r[metric]),budget)*1.10;
  $('chart').replaceChildren();$('settings').replaceChildren();
  $('chart').style.setProperty('--budget',(100*budget/bound)+'%');
  for(const key of order){
    const row=element('div',undefined,'measure'),barset=element('div',undefined,'barset');
    row.append(element('div',mode[key][0],'mode'),barset);
    for(const [series,name,custom] of [[ref,'UHD 770',false],[extra,'导入设备',true]]){
      if(!series.length)continue;
      const value=v(series,key),line=element('div',undefined,'lane'+(custom?' custom':''));
      const track=element('div',undefined,'track'),fill=element('div',undefined,'fill');
      fill.style.setProperty('--value',100*value/bound+'%');track.append(fill);
      const number=element('div',value.toFixed(2),'number');number.append(element('small',' ms'));
      line.setAttribute('aria-label',name+'，'+mode[key][0]+'，'+value.toFixed(2)+' 毫秒');
      line.title=name+' · '+mode[key][0]+' · '+value.toFixed(3)+' ms';
      line.append(track,number);barset.append(line);
    }
    $('chart').append(row);
    const description=element('div');
    description.append(element('strong',mode[key][0]),document.createTextNode(mode[key][1]));
    $('settings').append(description);
  }
  $('customKey').hidden=!extra.length;
  text('budgetKey','目标 '+budget.toFixed(2)+' ms');
  text('target',budget.toFixed(2)+' ms / 帧');
  const compare=extra.length?extra:ref;
  const fitting=order.filter(key=>v(compare,key)<=budget);
  let label=extra.length?'导入设备':'UHD 770';
  let note=!fitting.length?'三档都超过了这一预算。':fitting.length===3?'三档在当前计时口径下均满足预算。':
      '满足预算的有'+fitting.map(k=>'「'+mode[k][0]+'」').join('、')+'。';
  if(imported.size&&!extra.length)note+=' 导入文件不包含这组数据。';
  text('finding',label+' · '+h+'p '+(track?'横移':'固定机位')+'。'+note);
  const runs=extra.length?'UHD 770 每项 3 × 24 帧，导入设备每项 '+String(compare[0].frames)+' 帧。':'UHD 770 每项 3 × 24 帧。';
  text('method',(scene==='Harbor'?'街区共 953 个候选批次。':'')+methodology[metric]+' '+runs);
}
const setSize=group('sizes',['720p','1080p'],0,i=>{h=i?1080:720;chart()});
for(const id of ['scene','metric','budget'])$(id).addEventListener('change',chart);
function parseCSV(csv){
  const lines=csv.replace(/^\uFEFF/,'').trim().split(/\r?\n/);
  const header=lines.shift().split(','),keys=['scene','width','height','track','preset','mode','frames','lights',...metricNames];
  if(![9,12].includes(lines.length)||new Set(header).size!==header.length||keys.some(k=>!header.includes(k)))
    throw Error('请选择完整的 2.0 submission.csv 汇总文件。');
  const rows=lines.map(line=>{
    const f=line.split(',');
    if(f.length!==header.length)throw Error('列数不一致。');
    const r=Object.fromEntries(keys.map(k=>[k,f[header.indexOf(k)]]));
    if(!['720','1080'].includes(r.height)||+r.width!==Number(r.height)*16/9||!['0','1'].includes(r.track)||
       !Number.isInteger(+r.frames)||+r.frames<1||+r.frames>500||
       metricNames.some(k=>!Number.isFinite(+r[k])||+r[k]<=0)||+r.gpu_p95_ms<+r.gpu_ms)
      throw Error('计时值或分辨率无效。');
    return r;
  });
  const height=+rows[0].height,signature=r=>[r.scene,r.lights,r.track,r.preset,r.mode].join('/');
  const expected=data.timing[height].filter(r=>rows.length===12||r.scene!=='Aurelia').map(signature).sort();
  if(rows.some(r=>+r.height!==height||r.frames!==rows[0].frames)||rows.map(signature).sort().join('|')!==expected.join('|'))
    throw Error('缺少机位或测试配置不相符。');
  return [height,rows];
}
$('choose').onclick=()=>$('upload').click();
$('upload').addEventListener('change',async e=>{
  try{
    const files=[...e.target.files];
    if(!files.length)return;
    if(files.length>2||files.some(f=>f.size>128*1024))throw Error('一次请选择一到两份小于 128 KiB 的汇总 CSV。');
    const parsed=await Promise.all(files.map(async f=>parseCSV(await f.text())));
    if(new Set(parsed.map(a=>a[0])).size!==parsed.length)throw Error('两份文件的分辨率相同。');
    imported.clear();for(const [k,v] of parsed)imported.set(k,v);
    $('status').className='';$('reset').hidden=false;
    text('status','已导入 '+[...imported.keys()].sort((a,b)=>a-b).map(v=>v+'p').join('、')+'。琥珀色表示你的测试结果。');
    if(parsed[0][1].length===9&&$('scene').value==='Aurelia')$('scene').value='Aurora';
    setSize(parsed[0][0]===720?0:1);
  }catch(err){
    $('status').className='error';text('status',err.message);
  }finally{e.target.value=''}
});
$('reset').onclick=()=>{imported.clear();text('status','');$('reset').hidden=true;chart()};
group('edgeOptions',data.edges.map(x=>x.label),3,i=>{
  const result=data.edges[i];
  text('edgeFrames',result.frames.toLocaleString('en-US'));
  text('edgeColors',String(result.colors));text('edgeRGB',String(result.rgb));
  text('edgeNote',result.text);
});
