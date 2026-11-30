// 由 tools/build_pages.py 生成，请勿手改
#pragma once

const char kPageIndex[] PROGMEM = R"PAGERAW(<!DOCTYPE html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1">
<meta name="theme-color" content="#0f172a">
<title>空调控制</title>
<style>
  *{box-sizing:border-box;-webkit-tap-highlight-color:transparent}
  body{margin:0;min-height:100vh;background:#0b1220;color:#e2e8f0;
       font-family:-apple-system,"PingFang SC",sans-serif;
       display:flex;align-items:center;justify-content:center;padding:18px}
  .card{width:100%;max-width:420px;background:#151f33;border:1px solid #1f2c46;
        border-radius:22px;padding:20px;box-shadow:0 24px 60px rgba(0,0,0,.5)}
  .top{display:flex;align-items:center;justify-content:space-between;gap:12px}
  h1{margin:0;font-size:18px;letter-spacing:.5px}
  .sub{font-size:11px;color:#7c8ba6;margin-top:4px}
  button{border:0;font-family:inherit;cursor:pointer;color:#e2e8f0}
  button:active{transform:scale(.97)}
  .power{background:#334155;border-radius:12px;padding:10px 18px;
         font-size:14px;font-weight:600;color:#cbd5e1;transition:.15s}
  .power.on{background:#ef4444;color:#fff}
  .temp{display:flex;align-items:center;justify-content:space-between;
        margin:22px 0 18px;padding:8px 6px;
        background:#0e1729;border-radius:18px}
  .rnd{width:56px;height:56px;border-radius:50%;background:#243149;
       font-size:26px;line-height:1;color:#cbd5e1}
  .deg{font-size:56px;font-weight:200;letter-spacing:-2px;transition:opacity .2s}
  .deg small{font-size:18px;font-weight:400;color:#7c8ba6;margin-left:2px}
  .off .deg{opacity:.35}
  .sec{font-size:11px;color:#7c8ba6;margin:0 0 8px 2px;letter-spacing:1px}
  .chips{display:grid;grid-template-columns:repeat(4,1fr);gap:8px;margin-bottom:16px}
  .chips button{padding:12px 0;border-radius:11px;background:#1c2740;
                font-size:13px;color:#94a3b8;transition:.15s}
  .chips button.on{background:#3b82f6;color:#fff;font-weight:600}
  .wide{width:100%;padding:13px;border-radius:12px;background:#1c2740;
        font-size:14px;color:#94a3b8;margin-bottom:16px}
  .wide.on{background:#2563eb;color:#fff}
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
      <h1>空调控制</h1>
      <div class="sub" id="sub">TCL112AC · 连接中…</div>
    </div>
    <button class="power" id="pw" onclick="act('a=power')">开机</button>
  </div>

  <div class="temp">
    <button class="rnd" onclick="act('a=temp_down')">−</button>
    <div class="deg"><span id="deg">--</span><small>℃</small></div>
    <button class="rnd" onclick="act('a=temp_up')">+</button>
  </div>

  <div class="sec">模式</div>
  <div class="chips" id="modes">
    <button data-k="cool" onclick="act('a=cool')">制冷</button>
    <button data-k="heat" onclick="act('a=heat')">制热</button>
    <button data-k="dry" onclick="act('a=dry')">除湿</button>
    <button data-k="fan" onclick="act('a=fan')">送风</button>
  </div>

  <div class="sec">风速</div>
  <div class="chips" id="fans">
    <button data-k="auto" onclick="act('a=fan_speed&f=auto')">自动</button>
    <button data-k="low" onclick="act('a=fan_speed&f=low')">低</button>
    <button data-k="medium" onclick="act('a=fan_speed&f=medium')">中</button>
    <button data-k="high" onclick="act('a=fan_speed&f=high')">高</button>
  </div>

  <button class="wide" id="sw" onclick="act('a=swing&s='+(st.swing?0:1))">摆风：--</button>

  <div class="foot">
    <span id="net">—</span>
    <a href="/debug">协议测试</a>
  </div>
</div>
<div class="toast" id="toast"></div>
<script>
const $ = id => document.getElementById(id);
let st = {power:false, degrees:24, mode:'cool', fan:'auto', swing:false};
let busy = false;

function toast(msg){
  const t = $('toast');
  t.textContent = msg;
  t.classList.add('show');
  clearTimeout(toast.t);
  toast.t = setTimeout(()=>t.classList.remove('show'), 1600);
}

function paint(){
  $('deg').textContent = st.degrees || '--';
  $('pw').textContent = st.power ? '关机' : '开机';
  $('pw').className = 'power' + (st.power ? ' on' : '');
  document.body.classList.toggle('off', !st.power);
  for (const b of $('modes').children) b.classList.toggle('on', b.dataset.k === st.mode);
  for (const b of $('fans').children) b.classList.toggle('on', b.dataset.k === st.fan);
  $('sw').textContent = '摆风：' + (st.swing ? '开' : '关');
  $('sw').classList.toggle('on', !!st.swing);
  $('sub').textContent = 'TCL112AC · ' + (st.ip || '—') +
    (st.apmode ? ' · 配网模式' : '');
  $('net').textContent = st.ssid ? ('Wi-Fi ' + st.ssid) : '未连接 Wi-Fi';
}

async function act(q){
  if (busy) return;
  busy = true;
  try{
    const r = await fetch('/api/ac?p=TCL112AC&' + q);
    const j = await r.json();
    if (j.ok){ st = j; paint(); } else { toast(j.error || '操作失败'); }
  }catch(e){
    toast('连接失败');
  }finally{
    busy = false;
  }
}

async function poll(){
  try{
    const j = await (await fetch('/api/state')).json();
    if (j && j.ok !== false){ st = j; paint(); }
  }catch(e){}
}
poll();
let timer = setInterval(poll, 3000);
// 切到后台时暂停轮询，回到前台立即刷新
document.addEventListener('visibilitychange', () => {
  if (document.hidden) {
    clearInterval(timer);
    timer = null;
  } else if (!timer) {
    poll();
    timer = setInterval(poll, 3000);
  }
});
</script>
</body>
</html>
)PAGERAW";

const char kPageDebug[] PROGMEM = R"PAGERAW(<!DOCTYPE html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1">
<title>空调协议测试</title>
<style>
  *{box-sizing:border-box;-webkit-tap-highlight-color:transparent}
  body{margin:0;min-height:100vh;background:#0f172a;color:#e2e8f0;
       font-family:-apple-system,"PingFang SC",sans-serif;
       display:flex;align-items:center;justify-content:center;padding:20px}
  .card{width:100%;max-width:440px;background:#1e293b;border-radius:20px;
        padding:22px;box-shadow:0 20px 50px rgba(0,0,0,.45)}
  .head{display:flex;align-items:center;justify-content:space-between;margin-bottom:2px}
  h1{margin:0;font-size:19px}
  .head a{font-size:12px;color:#60a5fa;text-decoration:none}
  .sub{font-size:12px;color:#94a3b8;margin-bottom:16px}
  label{font-size:12px;color:#94a3b8}
  select{width:100%;margin:6px 0 16px;padding:12px;border-radius:12px;border:0;
         background:#0f172a;color:#e2e8f0;font-size:15px}
  .grid{display:grid;grid-template-columns:1fr 1fr;gap:10px}
  button{border:0;border-radius:13px;padding:16px 8px;font-size:15px;
         font-weight:600;color:#0f172a;background:#e2e8f0;cursor:pointer;
         font-family:inherit}
  button:active{transform:scale(.96);background:#cbd5e1}
  button.power{grid-column:1 / -1;background:#ef4444;color:#fff;font-size:17px}
  button.sweep{grid-column:1 / -1;background:#334155;color:#e2e8f0}
  .info{margin-top:14px;padding:12px;border-radius:12px;background:#0f172a;
        font-size:13px;line-height:1.7;color:#cbd5e1}
  .info b{color:#f8fafc}
  .chk{display:flex;align-items:center;gap:9px;font-size:13px;color:#cbd5e1;
       margin:0 0 14px;cursor:pointer;user-select:none}
  .chk input{width:18px;height:18px;accent-color:#ef4444;margin:0}
  .meta{font-size:11px;color:#64748b;margin:12px 0 6px}
  .log{height:150px;overflow:auto;background:#0b1220;
       border-radius:10px;padding:10px;font-family:ui-monospace,Menlo,monospace;
       font-size:11px;line-height:1.6;color:#94a3b8;white-space:pre-wrap}
</style>
</head>
<body>
<div class="card">
  <div class="head">
    <h1>空调协议测试</h1>
    <a href="/">返回控制页</a>
  </div>
  <div class="sub">逐个协议发射，观察空调是否响应</div>

  <label>空调协议 / 品牌</label>
  <select id="p">
    <option value="TCL112AC">TCL112AC（已确认可用）</option>
    <option value="COOLIX">COOLIX（美的/格力等通用）</option>
    <option value="GREE">GREE 格力</option>
    <option value="MIDEA">MIDEA 美的</option>
    <option value="HAIER_AC">HAIER 海尔</option>
    <option value="HAIER_AC_YRW02">HAIER 海尔 YRW02</option>
    <option value="DAIKIN">DAIKIN 大金</option>
    <option value="MITSUBISHI_AC">MITSUBISHI 三菱</option>
    <option value="PANASONIC_AC">PANASONIC 松下</option>
    <option value="HITACHI_AC">HITACHI 日立</option>
    <option value="SAMSUNG_AC">SAMSUNG 三星</option>
    <option value="LG">LG</option>
    <option value="FUJITSU_AC">FUJITSU 富士通</option>
    <option value="SHARP_AC">SHARP 夏普</option>
    <option value="TOSHIBA_AC">TOSHIBA 东芝</option>
    <option value="ELECTRA_AC">ELECTRA</option>
    <option value="WHIRLPOOL_AC">WHIRLPOOL 惠而浦</option>
    <option value="KELVINATOR">KELVINATOR</option>
    <option value="CARRIER_AC">CARRIER 开利</option>
    <option value="DELONGHI_AC">DELONGHI 德龙</option>
  </select>

  <label class="chk"><input type="checkbox" id="hb" checked onchange="setHb()">心跳灯（板载 LED 每 500ms 闪一次）</label>

  <div class="grid">
    <button class="power" onclick="act('power')">电源 开 / 关</button>
    <button onclick="act('temp_up')">温度 +</button>
    <button onclick="act('temp_down')">温度 −</button>
    <button onclick="act('cool')">制冷</button>
    <button onclick="act('heat')">制热</button>
    <button onclick="act('dry')">除湿</button>
    <button onclick="act('fan')">送风</button>
    <button class="sweep" id="sw" onclick="sweep()">全部协议试一遍</button>
  </div>

  <div class="info" id="info">状态：等待操作</div>
  <div class="meta" id="meta">设备信息加载中…</div>
  <div class="log" id="log"></div>
</div>
<script>
const $ = id => document.getElementById(id);
let running = false;

function render(s){
  if (!s) return;
  $('info').innerHTML = '协议：<b>' + s.protocol + '</b>　电源：<b>' + (s.power ? '开' : '关') +
    '</b><br>温度：<b>' + s.degrees + '℃</b>　模式：<b>' + s.mode + '</b>' +
    '　风速：<b>' + (s.fan || '-') + '</b>';
}

async function setHb(){
  try{ await fetch('/api/hb?on=' + ($('hb').checked ? 1 : 0)); }catch(e){}
}

async function act(a){
  const p = $('p').value;
  $('info').textContent = '发送中…';
  try{
    const r = await fetch('/api/ac?p=' + p + '&a=' + a);
    const j = await r.json();
    if (j.ok){ render(j); } else { $('info').textContent = '失败：' + (j.error || '未知'); }
  }catch(e){ $('info').textContent = '连接失败'; }
}

const sleep = ms => new Promise(r => setTimeout(r, ms));

async function sweep(){
  if (running){ running = false; $('sw').textContent = '全部协议试一遍'; return; }
  running = true; $('sw').textContent = '停止';
  const opts = [...$('p').options];
  for (const o of opts){
    if (!running) break;
    $('p').value = o.value;
    $('info').textContent = '正在尝试 ' + o.textContent + '…';
    try{
      const r = await fetch('/api/ac?p=' + o.value + '&a=on');
      const j = await r.json();
      if (!j.ok) $('info').textContent = o.textContent + ' 不支持：' + (j.error || '');
    }catch(e){}
    await sleep(2000);
  }
  running = false; $('sw').textContent = '全部协议试一遍';
}

async function poll(){
  try{
    const j = await (await fetch('/api/state?logs=1')).json();
    if (j.apmode){ $('meta').textContent = '配网模式 · ' + j.ip; return; }
    $('meta').textContent = '运行 ' + j.uptime + 's · 本机 ' + j.ip;
    if (typeof j.heartbeat === 'boolean') $('hb').checked = j.heartbeat;
    if (j.logs) $('log').textContent = j.logs.join('\n');
  }catch(e){}
}
poll(); setInterval(poll, 2000);
</script>
</body>
</html>
)PAGERAW";

const char kPageSetup[] PROGMEM = R"PAGERAW(<!DOCTYPE html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1">
<meta name="theme-color" content="#0f172a">
<title>空调配网</title>
<style>
  *{box-sizing:border-box;-webkit-tap-highlight-color:transparent}
  body{margin:0;min-height:100vh;background:#0b1220;color:#e2e8f0;
       font-family:-apple-system,"PingFang SC",sans-serif;
       display:flex;align-items:flex-start;justify-content:center;padding:20px}
  .card{width:100%;max-width:420px;background:#151f33;border:1px solid #1f2c46;
        border-radius:22px;padding:20px;box-shadow:0 24px 60px rgba(0,0,0,.5)}
  h1{margin:0 0 6px;font-size:19px}
  .sub{font-size:12px;color:#7c8ba6;line-height:1.6;margin-bottom:16px}
  .list{max-height:190px;overflow:auto;border-radius:12px;background:#0e1729;
        margin-bottom:12px}
  .item{display:flex;justify-content:space-between;align-items:center;
        padding:12px 14px;font-size:14px;border-bottom:1px solid #16213a;
        cursor:pointer;color:#cbd5e1}
  .item:last-child{border-bottom:0}
  .item.on{background:#1d4ed8;color:#fff}
  .item small{color:#64748b;font-size:11px}
  .empty{padding:16px;font-size:12px;color:#64748b;text-align:center}
  input{width:100%;padding:12px;border-radius:12px;border:1px solid #243149;
        background:#0e1729;color:#e2e8f0;font-size:15px;margin:6px 0 14px;outline:none}
  input:focus{border-color:#3b82f6}
  label{font-size:11px;color:#7c8ba6;letter-spacing:.5px}
  button{border:0;border-radius:12px;font-family:inherit;font-size:14px;
         cursor:pointer;color:#e2e8f0;background:#1c2740;padding:12px}
  button:active{transform:scale(.98)}
  .row{display:flex;gap:10px;margin-bottom:14px}
  .row button{flex:1}
  .primary{width:100%;background:#2563eb;color:#fff;font-weight:600;font-size:15px;
           padding:14px;border-radius:13px}
  .msg{margin-top:14px;font-size:12px;line-height:1.6;color:#93c5fd;min-height:18px}
  .hint{margin-top:16px;padding-top:14px;border-top:1px solid #1f2c46;
        font-size:11px;color:#64748b;line-height:1.7}
</style>
</head>
<body>
<div class="card">
  <h1>连接 Wi-Fi</h1>
  <div class="sub">选择家里的 Wi-Fi 并输入密码，空调板会自动连接。连接成功后热点 IR-Setup 会消失。</div>

  <label>可用网络</label>
  <div class="list" id="list"><div class="empty">正在扫描…</div></div>

  <div class="row">
    <button onclick="scan()">重新扫描</button>
  </div>

  <label>Wi-Fi 名称</label>
  <input id="ssid" placeholder="可直接手动输入" autocomplete="off" autocapitalize="off" spellcheck="false">
  <label>密码</label>
  <input id="pass" type="password" placeholder="Wi-Fi 密码">
  <div class="row">
    <button onclick="togglePass()">显示密码</button>
  </div>

  <button class="primary" id="go" onclick="save()">连接</button>
  <div class="msg" id="msg"></div>

  <div class="hint">提示：连接后如果热点仍在，说明密码错误或信号太弱，请重试。<br>
  长按板载 BOOT 键 5 秒可清除已保存的 Wi-Fi，重新进入配网模式。</div>
</div>
<script>
const $ = id => document.getElementById(id);
let picked = '';

function esc(s){ return s.replace(/[&<>"]/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;'}[c])); }

async function scan(){
  $('list').innerHTML = '<div class="empty">正在扫描…</div>';
  try{
    const j = await (await fetch('/scan')).json();
    const nets = j.networks || [];
    if (!nets.length){ $('list').innerHTML = '<div class="empty">没扫到网络，可手动输入</div>'; return; }
    $('list').innerHTML = nets.map(n =>
      '<div class="item" data-s="' + esc(n.ssid) + '">' +
        '<span>' + esc(n.ssid) + '</span>' +
        '<small>' + (n.rssi > -60 ? '强' : n.rssi > -75 ? '中' : '弱') +
        (n.secure ? ' · 加密' : '') + '</small>' +
      '</div>').join('');
    for (const el of $('list').children){
      el.onclick = () => {
        picked = el.dataset.s;
        $('ssid').value = picked;
        for (const x of $('list').children) x.classList.toggle('on', x === el);
        $('pass').focus();
      };
    }
  }catch(e){
    $('list').innerHTML = '<div class="empty">扫描失败，请手动输入</div>';
  }
}

function togglePass(){
  const p = $('pass');
  p.type = p.type === 'password' ? 'text' : 'password';
}

async function save(){
  const ssid = $('ssid').value.trim();
  const pass = $('pass').value;
  if (!ssid){ $('msg').textContent = '请先选择或输入 Wi-Fi 名称'; return; }
  $('go').disabled = true;
  $('go').textContent = '连接中…';
  $('msg').textContent = '正在保存并尝试连接，请稍候…';
  try{
    const r = await fetch('/save?ssid=' + encodeURIComponent(ssid) +
                          '&pass=' + encodeURIComponent(pass));
    const j = await r.json();
    if (!j.ok){
      $('msg').textContent = '保存失败：' + (j.error || '未知错误');
      $('go').disabled = false;
      $('go').textContent = '连接';
    } else {
      $('msg').textContent = '已保存，板子正在重启并连接 ' + ssid + '…';
    }
  }catch(e){
    $('msg').textContent = '请求失败，请确认仍连接着 IR-Setup 热点';
    $('go').disabled = false;
    $('go').textContent = '连接';
  }
}

scan();
</script>
</body>
</html>
)PAGERAW";

