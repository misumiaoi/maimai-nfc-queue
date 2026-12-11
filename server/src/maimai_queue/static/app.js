"use strict";
const $ = id => document.getElementById(id);
let state = null, pendingAction = null, timer = null, loading = false;
const statusText = {queued:"等待设备",sent:"等待确认",succeeded:"已执行",rejected:"设备拒绝",expired:"已过期",unknown:"结果未确认"};
const errorText = {device_offline:"设备离线或未就绪，请检查连接。",stale_queue:"队列已变化，请刷新后重新确认。",queue_empty:"队列已空。",command_pending:"上一项操作尚未完成，请稍候。",unknown_song:"曲库里没有这首歌。",set_full:"这一组已经选满。",invalid_mode:"请选择单人或双人。",nothing_to_undo:"还没有可以撤销的歌曲。",invalid_song:"歌曲编号不正确。",catalog_unavailable:"曲库索引没有就绪。"};
let modeArm = null, clearArm = false, savingSong = false, searchToken = 0, searchTimer = null, preselectEpoch = 0;
const pageCopy = {
  queue:["排卡总览","每一次刷卡，都有自己的位置。"],
  songs:["本局选曲","上机前选定这一组要打的歌。选曲不会改动排卡器。"],
  device:["设备连接","查看连接、启动标识和同步时间。"],
  history:["操作记录","只有设备确认之后，操作才算完成。"]
};
async function api(path, options = {}) {
  const response = await fetch(path, {...options, headers: {"Content-Type":"application/json","X-Requested-With":"maimai-admin",...options.headers}});
  const data = await response.json().catch(() => ({}));
  if (!response.ok) {
    if (response.status === 401 && path !== "/api/login") showLogin();
    throw new Error(errorText[data.detail] || (response.status === 401 ? "密钥不正确或登录已过期。" : "请求未完成，请重试。"));
  }
  return data;
}
function notice(text, error = false) {
  $("notice").textContent = text; $("notice").hidden = !text; $("notice").classList.toggle("error", error);
}
function showLogin() {
  clearInterval(timer); timer = null; state = null;
  $("workspace").hidden = true; $("login-view").hidden = false;
  if ($("confirm-dialog").open) $("confirm-dialog").close();
}
function showWorkspace() {
  $("login-view").hidden = true; $("workspace").hidden = false;
  if (!timer) timer = setInterval(refresh, 1000);
}
function cell(row, text, cls) {
  const td = document.createElement("td"), span = document.createElement("span");
  span.textContent = text;
  if (cls) span.className = cls;
  row.append(td); td.append(span);
}
function render() {
  const device = state.device, entries = device?.entries || [];
  const online = state.online && device?.ready;
  const busy = state.commands.some(c => ["queued","sent"].includes(c.status));
  $("demo-banner").hidden = !state.demo;
  $("count").textContent = device ? entries.length : "—";
  $("priority-count").textContent = device ? Math.min(2, entries.length) : "—";
  $("queue-total").textContent = entries.length;
  $("connection-text").textContent = !state.online ? "设备离线" : device?.ready ? "已连接" : "设备异常";
  $("connection-dot").classList.toggle("online", !!online);
  $("last-seen").textContent = state.last_seen ? "最近同步 " + new Date(state.last_seen * 1000).toLocaleTimeString("zh-CN") : "还没有收到设备数据";
  $("live-label").textContent = online ? "实时同步" : "保留最后队列";
  $("remove-head").disabled = $("clear-queue").disabled = !online || !entries.length || busy;
  $("action-status").textContent = busy ? "操作已提交，正在等待设备确认…" : online ? "设备已就绪，操作将在确认后生效" : "设备不可用，管理操作已暂停";
  $("empty-queue").hidden = entries.length > 0;
  $("queue-body").replaceChildren();
  entries.forEach((label, index) => {
    const tr = document.createElement("tr"); tr.classList.toggle("priority", index < 2);
    cell(tr, String(index + 1).padStart(2,"0"), "position");
    const td = document.createElement("td"); td.textContent = label; td.className = "label"; tr.append(td);
    cell(tr, index < 2 ? "优先上机" : "等待中", "status-pill"); $("queue-body").append(tr);
  });
  $("device-details").replaceChildren();
  const info = [["运行模式",state.demo ? "模拟设备" : "USB 串口"],["连接状态",$("connection-text").textContent],["启动标识",device?.boot || "—"],["队列版本",device ? String(device.revision) : "—"],["最近同步",$("last-seen").textContent]];
  info.forEach(([key,value]) => { const dt=document.createElement("dt"),dd=document.createElement("dd");dt.textContent=key;dd.textContent=value;$("device-details").append(dt,dd); });
  $("history-list").replaceChildren();
  state.commands.forEach(c => {
    const row=document.createElement("div");row.className="history-row";
    const title=document.createElement("div");title.textContent=c.action==="clear"?"清空队列":"移除队首";
    const time=document.createElement("small");time.textContent=new Date(c.created*1000).toLocaleString("zh-CN");title.append(time);
    const result=document.createElement("span");result.className="result";result.textContent=statusText[c.status] || c.status;
    row.append(title,result);$("history-list").append(row);
  });
  if (!state.commands.length) $("history-list").textContent = "还没有管理操作记录。";
  renderPreselect();
  if (!state.online) notice("设备离线：当前显示最后一次同步结果，远程操作已禁用。");
  else if (!device?.ready) notice("设备报告异常，请在现场检查屏幕和存储。",true);
  else {
    const latest = state.commands[0];
    if (latest?.status === "unknown") notice("最近操作尚未收到设备确认，请核对现场队列后再操作。");
    else if (latest?.status === "rejected") notice("最近操作被设备拒绝，可能是队列变化、确认退出进行中或请求过期。",true);
    else notice("");
  }
}
async function refresh() {
  if (loading) return;
  loading = true;
  const epoch = preselectEpoch;
  try {
    const next = await api("/api/state");
    if (epoch !== preselectEpoch && state?.preselect) next.preselect = state.preselect;
    state = next; showWorkspace(); render();
  }
  catch (e) {
    if (!$("workspace").hidden) {
      notice("无法连接服务器，数据可能已过期。请检查网络后刷新。",true);
      $("remove-head").disabled=$("clear-queue").disabled=true;
      $("connection-text").textContent="同步中断";$("connection-dot").classList.remove("online");$("live-label").textContent="同步中断";
    }
  } finally { loading=false; }
}
$("login-form").addEventListener("submit",async e => {
  e.preventDefault(); const button=e.target.querySelector("button");button.disabled=true;$("login-error").textContent="";
  try { await api("/api/login",{method:"POST",body:JSON.stringify({token:$("token").value})});$("token").value="";await refresh(); }
  catch(error){$("login-error").textContent=error.message;}finally{button.disabled=false;}
});
$("logout").addEventListener("click",async()=>{try{await api("/api/logout",{method:"POST"});showLogin();}catch(e){notice(e.message,true);}});
$("refresh").addEventListener("click",refresh);
document.querySelectorAll("[data-view]").forEach(button=>button.addEventListener("click",()=>{
  document.querySelectorAll("[data-view]").forEach(b=>{b.classList.toggle("active",b===button);if(b===button)b.setAttribute("aria-current","page");else b.removeAttribute("aria-current");});
  ["queue","songs","device","history"].forEach(v=>$("view-"+v).hidden=v!==button.dataset.view);
  const copy = pageCopy[button.dataset.view];
  $("page-title").textContent = copy[0];
  $("page-blurb").textContent = copy[1];
}));
$("open-songs").addEventListener("click",()=>document.querySelector('[data-view="songs"]').click());
function openAction(action) {
  if (!state?.device) return;
  pendingAction={action,boot:state.device.boot,revision:state.device.revision};
  $("confirm-title").textContent=action==="clear"?"清空全部排卡？":"移除当前队首？";
  $("confirm-description").textContent=action==="clear"?"将请求现场设备清空 "+state.device.entries.length+" 人的队列。请先与现场玩家确认。":"将请求移除队首卡片 "+state.device.entries[0]+"。队列变化时，设备会拒绝旧请求。";
  $("clear-confirm").hidden=action!=="clear";$("clear-text").value="";$("confirm-error").textContent="";$("confirm-dialog").showModal();
}
$("remove-head").addEventListener("click",()=>openAction("remove_head"));
$("clear-queue").addEventListener("click",()=>openAction("clear"));
$("cancel-command").addEventListener("click",()=>$("confirm-dialog").close());
$("command-form").addEventListener("submit",async e=>{
  e.preventDefault();
  if(pendingAction?.action==="clear"&&$("clear-text").value!=="清空"){$("confirm-error").textContent="请输入“清空”确认此操作。";return;}
  $("confirm-command").disabled=true;
  try{await api("/api/commands",{method:"POST",body:JSON.stringify(pendingAction)});$("confirm-dialog").close();await refresh();}
  catch(error){$("confirm-error").textContent=error.message;}
  finally{$("confirm-command").disabled=false;}
});
function songPickCount() {
  return state?.preselect?.slots.filter(slot => slot.song || slot.missing).length || 0;
}
function renderPreselect() {
  const pre = state?.preselect;
  const summary = $("queue-song-summary"), list = $("queue-song-list");
  if (!pre) {
    summary.textContent = "上机前可以先选歌。单人 3 首，双人按 A、B、A、B 交替。";
    list.replaceChildren();
    return;
  }
  const picked = pre.slots.filter(slot => slot.song || slot.missing);
  summary.textContent = picked.length
    ? (pre.complete ? "已选满 · " : "选曲中 · ") + (pre.mode === "duo" ? "双人交替" : "单人 3 首")
    : "上机前可以先选歌。单人 3 首，双人按 A、B、A、B 交替。";
  list.replaceChildren();
  picked.forEach(slot => {
    const li = document.createElement("li");
    const who = pre.mode === "duo" ? "玩家 " + slot.player : "第 " + (slot.index + 1) + " 首";
    li.textContent = who + " · " + (slot.song ? slot.song.title : "曲库中已找不到");
    list.append(li);
  });
  $("mode-solo").textContent = modeArm === "solo" ? "确认改为单人" : "单人 · 3 首";
  $("mode-duo").textContent = modeArm === "duo" ? "确认改为双人" : "双人 · 4 首";
  $("mode-solo").setAttribute("aria-pressed", String(pre.mode === "solo"));
  $("mode-duo").setAttribute("aria-pressed", String(pre.mode === "duo"));
  const banner = $("turn-banner");
  banner.classList.toggle("done", pre.complete);
  if (pre.complete) banner.textContent = pre.mode === "solo" ? "单人 3 首已选满。" : "双人 4 首已选满，顺序是玩家 A、玩家 B、玩家 A、玩家 B。";
  else if (pre.mode === "solo") banner.textContent = "单人选曲 · 请选择第 " + (pre.next + 1) + " / 3 首";
  else banner.textContent = "双人交替 · 现在轮到玩家 " + pre.turn + " 选择自己的第 " + (Math.floor(pre.next / 2) + 1) + " 首";
  const order = $("turn-order");
  order.replaceChildren();
  pre.slots.forEach(slot => {
    const li = document.createElement("li");
    li.textContent = pre.mode === "solo" ? "第 " + (slot.index + 1) + " 首" : "玩家 " + slot.player;
    const filled = Boolean(slot.song || slot.missing);
    li.classList.toggle("done", filled);
    li.classList.toggle("current", !pre.complete && slot.index === pre.next);
    order.append(li);
  });
  $("queue-changed").hidden = !pre.queue_changed;
  $("bind-labels").hidden = !pre.queue_changed;
  const slots = $("slot-list");
  slots.replaceChildren();
  pre.slots.forEach(slot => {
    const li = document.createElement("li");
    li.className = "slot" + (slot.player === "B" ? " player-b" : "") + (!pre.complete && slot.index === pre.next ? " current" : "");
    const badge = document.createElement("span");
    badge.className = "player-badge";
    badge.textContent = pre.mode === "solo" ? String(slot.index + 1) : slot.player + (Math.floor(slot.index / 2) + 1);
    const body = document.createElement("div");
    const who = document.createElement("div");
    who.className = "who";
    const name = pre.mode === "duo" ? "玩家 " + slot.player : "玩家";
    who.textContent = name + (slot.label ? " · 卡片 " + slot.label : "");
    const title = document.createElement("strong");
    if (slot.song) title.textContent = slot.song.title;
    else if (slot.missing) title.textContent = "曲库中已找不到这首歌";
    else if (!pre.complete && slot.index === pre.next) title.textContent = "正在选择";
    else title.textContent = "等待前面的选择";
    body.append(who, title);
    if (slot.song) {
      const meta = document.createElement("div");
      meta.className = "who";
      meta.textContent = [slot.song.artist, slot.song.charts].filter(Boolean).join(" · ");
      body.append(meta);
    }
    li.append(badge, body);
    slots.append(li);
  });
  $("undo-pick").disabled = !picked.length || savingSong;
  $("clear-picks").disabled = !picked.length || savingSong;
  $("clear-picks").textContent = clearArm ? "确认清空" : "清空选曲";
  $("song-query").disabled = pre.complete || savingSong;
  const catalog = pre.catalog;
  $("catalog-note").replaceChildren();
  $("catalog-note").append("选曲只保存在管理页，不会改动排卡器里的队列。");
  if (catalog) {
    const line = document.createElement("span");
    line.append("曲库 " + catalog.count + " 首 · " + catalog.edition + " · ");
    const link = document.createElement("a");
    link.href = catalog.source;
    link.target = "_blank";
    link.rel = "noreferrer noopener";
    link.textContent = "maimaiDX-CN-songs-database";
    line.append(link);
    $("catalog-note").append(line);
  }
  if (pre.complete) {
    $("song-results").replaceChildren();
    $("song-search-status").textContent = "这一组已经选满。撤销或清空后可以重选。";
  }
}
async function sendPreselect(body) {
  if (savingSong) return;
  savingSong = true;
  preselectEpoch++;
  $("song-error").textContent = "";
  renderPreselect();
  try {
    const data = await api("/api/preselect", {method:"POST", body:JSON.stringify(body)});
    if (state) state.preselect = data;
    modeArm = null;
    clearArm = false;
    if (body.action === "pick") {
      $("song-query").value = "";
      $("song-results").replaceChildren();
      searchToken++;
      $("song-search-status").textContent = data.complete ? "这一组已经选满。撤销或清空后可以重选。" : "输入歌名或曲师，从国服曲库里选择。";
    }
    const focusSearch = body.action === "pick" && !data.complete && !$("view-songs").hidden;
    render();
    savingSong = false;
    renderPreselect();
    if (body.action !== "pick" && $("song-query").value.trim()) runSearch();
    if (focusSearch) $("song-query").focus();
  } catch (error) {
    $("song-error").textContent = error.message;
    savingSong = false;
    renderPreselect();
  }
}
function renderResults(results) {
  const pre = state?.preselect;
  $("song-results").replaceChildren();
  results.forEach(song => {
    const button = document.createElement("button");
    button.type = "button";
    button.className = "song-result";
    const who = !pre || pre.complete ? "选择" : pre.mode === "duo" ? "选给玩家 " + pre.turn : "选为第 " + (pre.next + 1) + " 首";
    const title = document.createElement("strong");
    title.textContent = song.title;
    const meta = document.createElement("small");
    meta.textContent = [song.artist, song.category, song.version].filter(Boolean).join(" · ");
    const level = document.createElement("small");
    level.textContent = [song.charts, who].filter(Boolean).join(" · ");
    button.append(title, meta, level);
    button.addEventListener("click", () => sendPreselect({action:"pick", song_id:song.id}));
    $("song-results").append(button);
  });
}
async function runSearch() {
  const query = $("song-query").value.trim();
  const token = ++searchToken;
  if (state?.preselect?.complete) return;
  if (!query) {
    $("song-results").replaceChildren();
    $("song-search-status").textContent = "输入歌名或曲师，从国服曲库里选择。";
    return;
  }
  $("song-search-status").textContent = "正在搜索…";
  try {
    const data = await api("/api/songs?q=" + encodeURIComponent(query));
    if (token !== searchToken) return;
    renderResults(data.results);
    $("song-search-status").textContent = data.results.length ? "找到 " + data.results.length + " 首，选择后写入当前顺位。" : "没有找到相符的歌曲。";
  } catch (error) {
    if (token === searchToken) $("song-search-status").textContent = error.message;
  }
}
$("song-query").addEventListener("input", () => {
  clearTimeout(searchTimer);
  searchTimer = setTimeout(runSearch, 200);
});
function requestMode(mode) {
  const pre = state?.preselect;
  if (!pre || pre.mode === mode) { modeArm = null; clearArm = false; renderPreselect(); return; }
  if (songPickCount() && modeArm !== mode) { modeArm = mode; clearArm = false; renderPreselect(); return; }
  sendPreselect({action:"mode", mode});
}
$("mode-solo").addEventListener("click", () => requestMode("solo"));
$("mode-duo").addEventListener("click", () => requestMode("duo"));
$("undo-pick").addEventListener("click", () => { clearArm = false; modeArm = null; sendPreselect({action:"undo"}); });
$("clear-picks").addEventListener("click", () => {
  if (songPickCount() && !clearArm) { clearArm = true; modeArm = null; renderPreselect(); return; }
  sendPreselect({action:"clear"});
});
$("bind-labels").addEventListener("click", () => sendPreselect({action:"bind"}));
refresh();
