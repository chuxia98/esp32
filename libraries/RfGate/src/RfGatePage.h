// 由 tools/build_pages.py 生成，请勿手改
#pragma once

const char kRfGatePage[] PROGMEM = R"PAGERAW(<!DOCTYPE html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1">
<meta name="theme-color" content="#0f172a">
<title>门禁控制</title>
<style>
  *{box-sizing:border-box;-webkit-tap-highlight-color:transparent}
  body{margin:0;min-height:100vh;background:#0b1220;color:#e2e8f0;
       font-family:-apple-system,"PingFang SC",sans-serif;
       display:flex;align-items:center;justify-content:center;padding:18px}
  .card{width:100%;max-width:420px;background:#151f33;border:1px solid #1f2c46;
        border-radius:22px;padding:20px;box-shadow:0 24px 60px rgba(0,0,0,.5)}
  .top{display:flex;align-items:center;justify-content:space-between;gap:12px}
  h1{margin:0;font-size:18px;letter-spacing:.5px}
  .sub{font-size:11px;color:#7c8ba6;margin-top:4px;display:flex;align-items:center;gap:6px}
  .dot{width:8px;height:8px;border-radius:50%;background:#475569}
  .dot.ok{background:#22c55e}
  .dot.learn{background:#f59e0b;animation:bl 1s infinite}
  @keyframes bl{50%{opacity:.3}}
  button{border:0;font-family:inherit;cursor:pointer;color:#e2e8f0}
  button:active{transform:scale(.97)}
  .open{width:100%;margin:22px 0 14px;padding:22px 0;border-radius:18px;
        background:linear-gradient(135deg,#2563eb,#1d4ed8);color:#fff;
        font-size:20px;font-weight:600;letter-spacing:2px;
        box-shadow:0 10px 26px rgba(37,99,235,.35);transition:.15s}
  .open:disabled{opacity:.45;box-shadow:none}
  .learnbar{display:none;margin-bottom:14px;padding:12px 14px;border-radius:12px;
            background:#3a2a0d;border:1px solid #78530f;color:#fbbf24;font-size:13px}
  .learnbar.show{display:block}
  .sec{font-size:11px;color:#7c8ba6;margin:0 0 8px 2px;letter-spacing:1px}
  .chips{display:grid;grid-template-columns:repeat(3,1fr);gap:8px;margin-bottom:16px}
  .chips button{padding:12px 0;border-radius:11px;background:#1c2740;
                font-size:13px;color:#94a3b8;transition:.15s}
  .chips button.on{background:#3b82f6;color:#fff;font-weight:600}
  .row{display:grid;grid-template-columns:1fr 1fr;gap:8px;margin-bottom:16px}
  .row button{padding:12px 0;border-radius:11px;background:#1c2740;
              font-size:13px;color:#94a3b8}
  .row button.on{background:#334155;color:#cbd5e1}
  .pulse{display:flex;gap:8px;margin-bottom:16px}
  .pulse input{flex:1;min-width:0;padding:12px;border-radius:11px;border:1px solid #1f2c46;
               background:#0e1729;color:#e2e8f0;font-family:inherit;font-size:14px}
  .pulse button{padding:12px 16px;border-radius:11px;background:#1c2740;font-size:13px;color:#94a3b8}
  .info{display:grid;grid-template-columns:auto 1fr;gap:6px 14px;
        font-size:12px;color:#94a3b8;background:#0e1729;border-radius:14px;
        padding:14px;margin-bottom:16px}
  .info b{color:#cbd5e1;font-weight:500;text-align:right}
  .foot{display:flex;justify-content:space-between;align-items:center;
        font-size:11px;color:#64748b;border-top:1px solid #1f2c46;padding-top:12px}
  .foot a{color:#60a5fa;text-decoration:none}
  .toast{position:fixed;left:50%;bottom:24px;transform:translateX(-50%);
         background:#1e293b;border:1px solid #334155;color:#e2e8f0;
         padding:10px 16px;border-radius:10px;font-size:13px;opacity:0;
         transition:opacity .2s;pointer-events:none;max-width:90vw}
  .toast.show{opacity:1}
</style>
</head>
<body>
<div class="card">
  <div class="top">
    <div>
      <h1>门禁控制</h1>
      <div class="sub"><span class="dot" id="dot"></span><span id="state">连接中…</span></div>
    </div>
    <div class="sub" id="ip" style="margin:0"></div>
  </div>

  <button class="open" id="open" onclick="act('a=open')">开 门</button>

  <div class="learnbar" id="learnbar">学习中… 请按原遥控器按键（15 秒内）</div>

  <div class="sec">开门方式</div>
  <div class="chips" id="modes">
    <button data-m="rf" onclick="act('a=mode&m=rf')">射频回放</button>
    <button data-m="relay" onclick="act('a=mode&m=relay')">继电器</button>
    <button data-m="both" onclick="act('a=mode&m=both')">两者</button>
  </div>

  <div class="sec">遥控码</div>
  <div class="row">
    <button id="learn" onclick="act('a=learn')">学习遥控</button>
    <button onclick="act('a=cancel')">取消学习</button>
  </div>
  <div class="row">
    <button onclick="act('a=rf')">射频测试</button>
    <button onclick="act('a=relay')">继电器测试</button>
  </div>

  <div class="sec">继电器脉冲（毫秒）</div>
  <div class="pulse">
    <input id="ms" type="number" min="100" max="5000" step="50" inputmode="numeric">
    <button onclick="savePulse()">保存</button>
  </div>

  <div class="info">
    <b>遥控码</b><span id="code">—</span>
    <b>开门次数</b><span id="opens">0</span>
    <b>最近事件</b><span id="last">—</span>
    <b>射频模块</b><span id="rf">—</span>
  </div>

  <div class="foot">
    <a href="http://ir.local/" id="backAc">← 空调控制</a>
    <button onclick="act('a=clear')" style="background:none;color:#f87171;font-size:11px;padding:0">清除遥控码</button>
  </div>
</div>
<div class="toast" id="toast"></div>
<script>
const $ = id => document.getElementById(id);
const API = location.pathname.startsWith('/remote/') ? '/remote/api' : '/api';
const REMOTE = location.pathname.startsWith('/remote/');
let st = null;
let busy = false;

const errMap = {
  'no code': '还没学习遥控码',
  'rf not ready': '射频模块未初始化',
  'rf init failed': '射频模块初始化失败',
  'rf tx error': '射频发射失败',
  'busy learning': '正在学习，请稍候',
  'learn timeout': '学习超时，请重试',
  'learn canceled': '已取消学习',
  'unknown mode': '未知开门方式',
  'unknown action': '未知操作',
  'pulse 100-5000': '脉冲需在 100~5000 毫秒'
};

function fmtLast(s){
  if (!s) return '—';
  const modeName = {rf:'射频回放', relay:'继电器', both:'两者'};
  if (s.startsWith('learn ok')) return '已学习 ' + s.split(' ')[2] + ' 个边沿';
  if (s === 'learning') return '等待遥控器信号';
  if (s.startsWith('open ')) {
    const how = s.slice(5).split('+').map(x=>modeName[x]||x).join(' + ');
    return '开门（' + how + '）';
  }
  if (s === 'ready') return '就绪';
  if (s === 'cleared') return '已清除遥控码';
  if (s === 'replay ok') return '射频回放成功';
  if (s === 'relay test') return '继电器点动';
  if (s.startsWith('mode ')) return '切换为 ' + (modeName[s.slice(5)] || s.slice(5));
  if (s.startsWith('pulse ')) return '脉冲 ' + s.slice(6) + 'ms';
  return errMap[s] || s;
}

function toast(msg){
  const t = $('toast');
  t.textContent = msg;
  t.classList.add('show');
  clearTimeout(toast.t);
  toast.t = setTimeout(()=>t.classList.remove('show'), 1800);
}

function paint(){
  const learned = !!(st && st.learned);
  const learning = !!(st && st.learning);
  $('dot').className = 'dot' + (learning ? ' learn' : (learned ? ' ok' : ''));
  $('state').textContent = learning ? '学习中…' : (learned ? '已学习遥控码' : '未学习遥控码');
  $('learnbar').classList.toggle('show', learning);
  $('open').disabled = learning;
  $('learn').textContent = learning ? '重新学习' : '学习遥控';
  for (const b of $('modes').children) b.classList.toggle('on', st && b.dataset.m === st.mode);
  $('code').textContent = learned ? (st.edges + ' 个边沿') : '未学习';
  $('opens').textContent = st ? st.opens : 0;
  $('last').textContent = st ? fmtLast(st.last) : '—';
  $('rf').textContent = st ? (st.rf ? '正常' : '未就绪') : '—';
  $('ip').textContent = st && st.uptime ? ('运行 ' + st.uptime + 's') : '';
  if (st && document.activeElement !== $('ms')) $('ms').value = st.pulse;
}

async function act(q){
  if (busy) return;
  busy = true;
  try{
    const url = API + '/gate?' + q;
    const r = await fetch(url, REMOTE
      ? {method: 'POST', headers: {'X-Requested-With': 'fetch'}}
      : undefined);
    const j = await r.json();
    if (j.ok){ st = j; paint(); }
    else toast(errMap[j.error] || j.error || '操作失败');
  }catch(e){
    toast('连接失败');
  }finally{
    busy = false;
  }
}

function savePulse(){
  act('a=pulse&ms=' + encodeURIComponent($('ms').value || ''));
}

async function poll(){
  try{
    const j = await (await fetch(API + '/gate')).json();
    if (j && j.ok !== false){ st = j; paint(); }
  }catch(e){}
}
poll();
let timer = setInterval(poll, 2000);
// 切到后台时暂停轮询，回到前台立即刷新
document.addEventListener('visibilitychange', () => {
  if (document.hidden) {
    clearInterval(timer);
    timer = null;
  } else if (!timer) {
    poll();
    timer = setInterval(poll, 2000);
  }
});
// 云端页面走 /remote/ac/，设备本地仍回 http://ir.local/
if (location.protocol === 'https:') $('backAc').href = '/remote/ac/';
</script>
</body>
</html>
)PAGERAW";

