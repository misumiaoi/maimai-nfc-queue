"use strict";
const $ = id => document.getElementById(id);
let state = null, pendingAction = null, timer = null, loading = false;
const statusText = {queued:"等待设备",sent:"等待确认",succeeded:"已执行",rejected:"设备拒绝",expired:"已过期",unknown:"结果未确认"};
const errorText = {device_offline:"设备离线或未就绪，请检查连接。",stale_queue:"队列已变化，请刷新后重新确认。",queue_empty:"队列已空。",command_pending:"上一项操作尚未完成，请稍候。"};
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
  try { state=await api("/api/state");showWorkspace();render(); }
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
  ["queue","device","history"].forEach(v=>$("view-"+v).hidden=v!==button.dataset.view);
  $("page-title").textContent={queue:"排卡总览",device:"设备连接",history:"操作记录"}[button.dataset.view];
}));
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
refresh();
