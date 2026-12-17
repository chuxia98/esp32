// 由 tools/build_pages.py 生成，请勿手改
#pragma once

const char kNodeSetupPage[] PROGMEM = R"PAGERAW(<!DOCTYPE html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1">
<meta name="theme-color" content="#0f172a">
<title>设备配网</title>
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
  <div class="sub">选择家里的 Wi-Fi 并输入密码，设备会自动连接。连接成功后热点会消失。</div>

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
    $('msg').textContent = '请求失败，请确认仍连接着设备热点';
    $('go').disabled = false;
    $('go').textContent = '连接';
  }
}

scan();
</script>
</body>
</html>
)PAGERAW";

