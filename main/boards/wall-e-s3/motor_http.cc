#include "motor_http.h"
#include "motor_controller.h"

#include <cJSON.h>
#include <esp_http_server.h>
#include <esp_log.h>
#include <esp_netif.h>
#include <esp_timer.h>
#include <lwip/inet.h>
#include <lwip/sockets.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <memory>

namespace {
constexpr char kTag[] = "WallEMotorHttp";
constexpr uint16_t kPort = 8080;
constexpr size_t kBodyLimit = 192;
constexpr unsigned kHttpApiRevision = 2;

constexpr char kPage[] = R"html(<!doctype html>
<html lang="zh-CN">
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>小瓦遥控</title>
<style>
:root{color-scheme:dark;--gold:#ffca57;--muted:#a1a8b2;--line:#353a41;--base:#191c21;font:15px system-ui,"Microsoft YaHei",sans-serif;color:#f5f5f5;background:#0d0f12}
*{box-sizing:border-box}
[hidden]{display:none!important}
body{margin:0;min-height:100svh;background:radial-gradient(ellipse at 50% 0,#24282f,transparent 70%);padding:clamp(18px,5vh,64px) 16px 24px}
main{max-width:866px;margin:auto}
header,.brand,.row,.link,button,.eyes{display:flex;align-items:center}
header,.row{justify-content:space-between}
header{margin:0 3px 24px}
.brand{gap:14px}
h1{font-size:22px;letter-spacing:1px;margin:0}
small{font:700 11px ui-monospace,monospace;letter-spacing:2px;color:var(--gold)}
.eyes{background:var(--gold);border-radius:14px;gap:3px;padding:10px 6px;box-shadow:inset 0 -3px #c88e2c}
.eyes i{width:19px;height:20px;background:#191b20;border-radius:50% 50% 46% 46%;transform:rotate(14deg);display:grid;place-items:center}
.eyes i+i{transform:rotate(-14deg)}
.eyes i:before{content:"";width:7px;height:8px;border:2px solid #fff;border-radius:50%}
.link{gap:8px;color:var(--muted);font-size:13px}
.link:before{content:"";height:7px;width:7px;border-radius:100%;background:currentColor;box-shadow:0 0 10px currentColor}
.link.online{color:#72dfbb}
.panel{background:var(--base);border:1px solid var(--line);border-radius:22px;box-shadow:inset 0 1px #ffffff08,0 12px 32px #0002}
dl{margin:0;display:grid;grid-template-columns:1.55fr 1fr 1fr 1fr;padding:19px 0}
dl div{padding:0 24px}
dl div+div{border-left:1px solid var(--line)}
dt,.label,#hint,#notice{color:var(--muted);font-size:13px}
dd{margin:6px 0 0;font-weight:650;font-size:16px}
#actual,#target{font-family:Consolas,monospace;color:var(--gold)}
.deck{display:grid;grid-template-columns:1fr 1fr;gap:16px;margin:16px 0}
.settings,.drive{padding:24px}
.settings{display:flex;flex-direction:column;justify-content:space-between;gap:20px}
button,select,input{font:inherit;cursor:pointer}
button,select{font-weight:650;color:inherit;background:#282d34;border:1px solid #40464f;border-radius:13px;min-height:50px}
button{justify-content:center;gap:8px;touch-action:manipulation;user-select:none;-webkit-user-select:none;transition:background .12s,transform .12s}
button:disabled{color:#959ca6;cursor:default;background:#23272d;border-color:#363b43}
button:enabled:active{transform:translateY(2px)}
:focus-visible{outline:3px solid #8ad6ff;outline-offset:3px}
select{padding:0 12px;min-width:48%;font-size:14px}
#arming{display:grid;grid-template-columns:1fr 1fr;gap:10px}
#arm:enabled,.pad button[data-direction]:enabled:active{background:var(--gold);border-color:#ffdb82;color:#211a0e}
#lock:enabled{color:var(--gold);border-color:#937439}
.lock-icon{width:14px;height:11px;border:2px solid;border-radius:3px;position:relative;margin-top:6px}
.lock-icon:before{content:"";position:absolute;width:7px;height:7px;border:2px solid;border-bottom:0;top:-10px;left:0;border-radius:7px 7px 0 0}
#arm .lock-icon:before{left:6px}
#target{font-size:38px;font-weight:bold;letter-spacing:-2px}
#speed{appearance:none;-webkit-appearance:none;width:100%;margin:7px 0 0;height:34px;background:transparent;touch-action:pan-y}
#speed::-webkit-slider-runnable-track{height:7px;border-radius:8px;background:linear-gradient(90deg,var(--gold) var(--fill),#3a4049 var(--fill))}
#speed::-webkit-slider-thumb{appearance:none;width:23px;height:23px;border-radius:50%;background:var(--gold);border:4px solid #fff2c6;box-shadow:0 2px 8px #0008;margin-top:-8px}
#speed::-moz-range-track{height:7px;background:#3a4049}
#speed::-moz-range-progress{height:7px;background:var(--gold)}
#speed::-moz-range-thumb{background:var(--gold);width:20px;height:20px;border-radius:50%}
#hint,#notice{margin:0;line-height:1.6}
.drive{display:grid;place-items:center;background:radial-gradient(circle,#252a31 0 32%,#191c21 65%)}
.pad{width:min(100%,320px);aspect-ratio:1;display:grid;grid-template:repeat(3,1fr)/repeat(3,1fr);gap:8px;position:relative;isolation:isolate}
.pad:before{content:"";position:absolute;inset:4%;border-radius:50%;border:1px solid #3a414b;box-shadow:0 0 0 10px #121519,inset 0 0 0 12px #16191e;z-index:-1}
.pad button{flex-direction:column;border-radius:22px;box-shadow:inset 0 1px #ffffff10,0 4px 0 #0e1013;font-size:13px;min-height:0;gap:5px}
.pad button[data-direction]{touch-action:none;-webkit-touch-callout:none}
.pad button[data-direction]:enabled{background:linear-gradient(#3e444e,#2c3139);color:var(--gold);border-color:#545c67}
.pad button[data-direction]:before{content:"";width:14px;height:14px;border:solid currentColor;border-width:4px 4px 0 0;border-radius:2px;transform:rotate(var(--angle))}
#forward{grid-area:1/2;--angle:-45deg}
#backward{grid-area:3/2;--angle:135deg}
#backward:before{margin:-6px 0 6px}
#left{grid-area:2/1;--angle:-135deg}
#right{grid-area:2/3;--angle:45deg}
#stop{grid-area:2/2;border-radius:50%;background:#111419;color:#fafafa;border:2px solid #505760}
#stop:before{content:"";width:17px;height:17px;background:currentColor;border-radius:4px}
#emergency{width:100%;background:#492027;border-color:#9c4049;color:#ff999b;letter-spacing:2px;font-size:17px;min-height:56px}
#emergency:active{background:#982735;color:white}
#emergency:before{content:"!";border:2px solid;border-radius:50%;font:bold 14px/17px system-ui;width:17px;letter-spacing:0}
#notice{text-align:center;min-height:1.6em;margin:10px 0;color:#e0e3e7}
.feedback{grid-template-columns:repeat(3,1fr);text-align:center;padding:12px 0}
.feedback dd{font-size:13px}
@media(max-width:690px){
 body{padding:14px 12px calc(14px + env(safe-area-inset-bottom))}
 header{margin-bottom:14px}h1{font-size:18px}.brand{gap:10px}
 .panel{border-radius:17px}dl{padding:12px 0;grid-template-columns:1.7fr 1fr 1fr 1fr}
 dl div{padding:0 3px;text-align:center}dt,.label,#hint,#notice{font-size:12px}dd{font-size:13px;margin-top:4px}
 #mode{font-size:12px}.deck{display:flex;flex-direction:column;margin:10px 0;gap:10px}
 .settings{display:grid;grid-template-columns:1fr 1fr;gap:9px 14px;padding:12px 14px;align-items:center}
 #drive-mode-row,.speed{display:block}select{margin-top:5px;width:100%;min-height:42px;padding:0 6px}
 #target{font-size:24px;letter-spacing:-1px}#speed{margin:3px 0 0;display:block}
 #arming,#hint{grid-column:1/-1}#hint{text-align:center}
 button{min-height:44px}.drive{padding:12px}.pad{width:clamp(210px,34svh,290px);max-width:100%;gap:6px}
 .pad button{border-radius:16px;font-size:12px;gap:3px}
 .pad button[data-direction]:before{width:11px;height:11px;border-width:3px 3px 0 0}
 #emergency{min-height:48px}#notice{margin:6px 0}
}
</style>
<main>
<header>
  <div class="brand"><div class="eyes" aria-hidden="true"><i></i><i></i></div>
    <div><small>WALL-E</small><h1>小瓦遥控</h1></div>
  </div>
  <span class="link" id="connection">连接中</span>
</header>
<dl class="panel" aria-label="设备状态">
  <div><dt>控制模式</dt><dd id="mode">—</dd></div>
  <div><dt>方向</dt><dd id="direction">—</dd></div>
  <div><dt>实际 PWM</dt><dd id="actual">—</dd></div>
  <div><dt>急停</dt><dd id="estop">—</dd></div>
</dl>
<div class="deck">
  <section class="settings panel" aria-label="驾驶设置">
    <label class="row" id="drive-mode-row" hidden><span class="label">驾驶模式</span>
      <select id="drive-mode">
        <option value="pulse">单次点动</option>
        <option value="hold">按住持续</option>
      </select>
    </label>
    <label class="speed">
      <span class="row"><span class="label">目标速度</span><output id="target">12%</output></span>
      <input id="speed" type="range" min="1" max="30" value="12" aria-label="目标速度">
    </label>
    <div id="arming" hidden>
      <button id="arm" disabled><i class="lock-icon"></i>解锁</button>
      <button id="lock" disabled><i class="lock-icon"></i>锁定</button>
    </div>
    <p id="hint">正在读取设备状态…</p>
  </section>
  <section class="drive panel" aria-label="方向控制">
    <div class="pad">
      <button id="forward" data-direction="forward" disabled>前进</button>
      <button id="left" data-direction="left" disabled>左转</button>
      <button id="stop">停止</button>
      <button id="right" data-direction="right" disabled>右转</button>
      <button id="backward" data-direction="backward" disabled>后退</button>
    </div>
  </section>
</div>
<button id="emergency">紧急停止</button>
<p id="notice" role="status"></p>
<dl class="feedback panel" aria-label="指令反馈">
  <div><dt>请求发送</dt><dd id="gesture-sent">—</dd></div>
  <div><dt>设备接受</dt><dd id="gesture-accepted">—</dd></div>
  <div><dt>停止确认</dt><dd id="gesture-stopped">—</dd></div>
</dl>
</main>
<script>
"use strict";
const $ = id => document.getElementById(id);
const controls = [...document.querySelectorAll("[data-direction]")];
const path = "/motor/api";
const modes = {disarmed:"未解锁",idle:"待命",voice:"语音",phone:"手机",emergency:"急停锁定",fault:"故障"};
const directions = {stop:"停止",forward:"前进",backward:"后退",left:"左转",right:"右转"};
let press = null;
let boot = "";
let generation = 0;
let stamp = 0;
let statusMode = "";
let leftPair = false;
let fourDrive = false;
let pulseMax = 12;
let holdMax = 12;
let pulseSpeed = 12;
let holdSpeed = null;
let polling = null;
let pendingStatus = null;
let stopping = false;
let controlEpoch = 0;
const statusRequestTimes = new WeakMap();
let latestIdle = null;

const speed = () => Number($("speed").value);
const holdSelected = () => fourDrive && $("drive-mode").value === "hold";
function updateSpeedLimit() {
  if (fourDrive || leftPair) {
    $("speed").max = String(holdSelected() ? holdMax : fourDrive ? pulseMax : 12);
  }
  $("target").textContent = speed() + "%";
  $("speed").style.setProperty("--fill", (speed() - 1) * 100 / ($("speed").max - 1) + "%");
}
const notice = text => $("notice").textContent = text;
const uiHeaders = {"X-Wall-E-UI":"2"};
const failureMessages = {
  stale_stamp:"设备时间戳已过期",
  authorization_changed:"解锁状态已变化",
  boot_mismatch:"设备已重启，需刷新页面",
  policy_rejected:"设备拒绝动作，请核对授权或急停状态"
};

async function requestJson(options, action, gesture) {
  let status = null;
  let reason = null;
  try {
    const response = await fetch(path, options);
    status = response.status;
    if (!response.ok) {
      const info = await response.json().catch(() => ({}));
      reason = info?.reason || "http_error";
      const error = new Error(failureMessages[reason] || "设备应答 HTTP " + status);
      error.rejected = status >= 400 && status < 500;
      throw error;
    }
    return await response.json();
  } catch (error) {
    reason ??= error.name === "AbortError" ? "aborted" : status === null ? "network_error" : "invalid_response";
    throw error;
  } finally {
    if (gesture !== undefined) console.info("WALL-E 请求", {gesture,action,status,reason});
  }
}

async function command(body, controller, timeout, urgent = false, gesture) {
  const timer = setTimeout(() => controller.abort(), timeout);
  try {
    return await requestJson({
      method:"POST", headers:{...uiHeaders,"Content-Type":"application/json"},
      body:JSON.stringify(body), cache:"no-store", signal:controller.signal, keepalive:urgent
    }, body.action, gesture);
  } finally {
    clearTimeout(timer);
  }
}

function cancelStatus() {
  const request = polling;
  polling = null;
  pendingStatus = null;
  request?.abort();
}

function detachPress() {
  const held = press;
  press = null;
  clearTimeout(held?.timer);
  held?.request?.abort();
  if (held?.startSent && !held.acceptanceResolved) $("gesture-accepted").textContent = "未确认";
  if (held && !held.startSent) $("gesture-sent").textContent = "未发送";
  return held;
}

function showState(data) {
  boot = data.boot;
  generation = data.generation;
  stamp = data.stamp;
  statusMode = data.mode;
  leftPair = data.left_pair === true;
  fourDrive = data.four_drive === true;
  pulseMax = data.pulse_max || 12;
  holdMax = data.hold_max || 12;
  $("drive-mode-row").hidden = !fourDrive;
  $("drive-mode").disabled = Boolean(press || stopping);
  const requestedAt = statusRequestTimes.get(data);
  latestIdle = data.api === 2 && (leftPair || fourDrive) && data.network === true && data.mode === "idle" &&
               data.stamp && requestedAt !== undefined
    ? {boot:data.boot,generation:data.generation,stamp:data.stamp,requestedAt} : null;
  $("connection").classList.toggle("online", data.network);
  $("connection").textContent = data.network ? "已连接" : "设备网络不可用";
  $("mode").textContent = (modes[data.mode] || "未知") +
                            (fourDrive ? " · 四轮遥控" : data.left_pair ? " · 左侧双电机" : data.test ? " · 信号测试" : "");
  $("direction").textContent = directions[data.direction] || "—";
  $("actual").textContent = data.speed + "%";
  $("estop").textContent = data.mode === "emergency" ? "已锁定" : "未锁定";
  $("arming").hidden = !fourDrive;
  $("arm").disabled = stopping || !data.network || data.mode !== "disarmed";
  $("lock").disabled = !data.boot || (data.mode !== "idle" && data.mode !== "phone");
  $("hint").textContent = data.test ? "信号测试模式，驱动保持待机。短按 S2 解锁测试。"
                                  : "短按机身 S2 解锁。按住方向键移动，松手即停。";
  const allowed = data.network && (data.mode === "idle" || data.mode === "voice" ||
                                  (press && data.mode === "phone"));
  if (leftPair || fourDrive) {
    $("hint").textContent = fourDrive
      ? "点解锁后可遥控。松手即停，点锁定结束遥控。"
      : "短按 S2 后按住前进。每次授权只点动一次，松手即停。";
    updateSpeedLimit();
  }
  controls.forEach(button => {
    const keepPointer = press?.oneShot && press.button === button;
    button.disabled = stopping || (!keepPointer && (!allowed ||
                      (data.left_pair && button.dataset.direction !== "forward")));
  });
}

function showStopResult(data, alreadyConfirmed = false) {
  const stopped = data.direction === "stop" && data.speed === 0;
  $("gesture-stopped").textContent = stopped || alreadyConfirmed ? "已确认停止" : "尚未确认停止";
  return stopped;
}

async function stopRequest(body, detail = "", held) {
  const epoch = ++controlEpoch;
  cancelStatus();
  generation = 0;
  stopping = true;
  $("arm").disabled = true;
  controls.forEach(button => button.disabled = true);
  const arming = body.action === "arm";
  if (arming) $("lock").disabled = false;
  const prefix = detail ? detail + "。" : "";
  const stopWasConfirmed = body.action === "release" && held?.stopConfirmed;
  if (!stopWasConfirmed) $("gesture-stopped").textContent = "待确认";
  notice(arming ? "正在解锁。" : prefix + (stopWasConfirmed ? "设备已报告停止，正在等待松手应答。" : "正在等待设备确认停车。"));
  try {
    if (arming) {
      const state = await readStatus(new AbortController(), 600);
      if (epoch !== controlEpoch) return;
      if (state.boot !== body.boot || !state.network || state.mode !== "disarmed") {
        throw new Error("设备当前无法解锁。");
      }
      body.generation = state.generation;
      body.stamp = state.stamp;
    }
    const data = await command(body, new AbortController(), 600, true, held?.session);
    if (epoch !== controlEpoch) return;
    showState(data);
    const stopped = showStopResult(data, stopWasConfirmed);
    notice(arming ? "已解锁，电机待命。" : body.action === "lock" && data.mode === "disarmed" ? "已锁定。" :
           prefix + (stopped ? "设备已报告停止。" :
                     stopWasConfirmed ? "本次点动已确认停止，设备当前尚未报告停止。" : "设备尚未报告停止。"));
  } catch (error) {
    if (epoch !== controlEpoch) return;
    $("connection").classList.remove("online");
    $("connection").textContent = "控制应答中断";
    if (!stopWasConfirmed) $("gesture-stopped").textContent = "未确认";
    notice(arming ? (error.rejected ? error.message : "解锁未确认。") : prefix + (stopWasConfirmed ? "设备已报告停止，松手应答未确认。"
                                      : "停车未确认。设备端失联保护仍然有效。"));
  } finally {
    if (epoch === controlEpoch) {
      stopping = false;
      refresh();
    }
  }
}

function endPress(detail = "") {
  const held = detachPress();
  if (held?.startSent) stopRequest({action:"release",boot:held.boot,session:held.session}, detail, held);
  else if (held) {
    notice(detail || "已取消，前进指令未发送。");
    refresh();
  }
}

function stop(action) {
  const held = detachPress();
  if (held?.boot || boot) stopRequest({action,boot:held?.boot || boot}, "", held);
}

async function readStatus(request, timeout, gesture, action = "status") {
  const requestedAt = performance.now();
  const timer = setTimeout(() => request.abort(), timeout);
  try {
    const data = await requestJson({headers:uiHeaders,cache:"no-store",signal:request.signal}, action, gesture);
    if (data && typeof data === "object") statusRequestTimes.set(data, requestedAt);
    return data;
  } finally {
    clearTimeout(timer);
  }
}

async function refresh() {
  if (polling || press || stopping || document.hidden) return;
  const request = new AbortController();
  polling = request;
  const epoch = controlEpoch;
  try {
    pendingStatus = readStatus(request, 900);
    const data = await pendingStatus;
    if (polling === request && epoch === controlEpoch && !press && !stopping) showState(data);
  } catch {
    if (polling !== request || epoch !== controlEpoch) return;
    generation = 0;
    statusMode = "";
    $("arm").disabled = true;
    $("connection").classList.remove("online");
    $("connection").textContent = "状态查询超时";
    controls.forEach(button => button.disabled = true);
  } finally {
    if (polling === request) {
      polling = null;
      pendingStatus = null;
    }
  }
}

async function checkPulseStop(held) {
  if (press !== held) return;
  held.request = new AbortController();
  try {
    const data = await readStatus(held.request, 400, held.session, "check_stop");
    if (press !== held) return;
    if (data.api !== 2 || data.boot !== held.boot || !data.network) {
      $("gesture-stopped").textContent = "未确认";
      return;
    }
    showState(data);
    held.stopConfirmed = showStopResult(data);
    if (held.stopConfirmed) notice("设备已报告停止。");
  } catch {
    if (press === held) $("gesture-stopped").textContent = "未确认";
  }
}

async function sendMotion(held, body) {
  if (press !== held) return;
  const sent = performance.now();
  if (held.lastSent !== null && sent - held.lastSent >= 500) {
    endPress();
    return;
  }
  held.lastSent = sent;
  held.request = new AbortController();
  const starting = body.action === "start";
  if (starting) {
    held.startSent = true;
    $("gesture-sent").textContent = "已提交";
    $("gesture-accepted").textContent = "待确认";
    $("gesture-stopped").textContent = "待确认";
  }
  try {
    const data = await command({boot:held.boot,session:held.session,stamp:held.stamp,...body},
                               held.request, 400, false, held.session);
    if (press !== held) return;
    if (data.boot === held.boot && starting) {
      held.acceptanceResolved = true;
      $("gesture-accepted").textContent = "已接受";
    }
    if (data.boot !== held.boot || !data.network || (!held.oneShot && data.mode !== "phone")) {
      endPress();
      return;
    }
    held.request = null;
    held.stamp = data.stamp;
    showState(data);
    if (held.oneShot) {
      held.stopConfirmed = showStopResult(data);
      if (held.stopConfirmed) notice("点动已接受，设备已报告停止。");
      else {
        $("gesture-stopped").textContent = "待确认";
        notice("点动已接受。");
        held.timer = setTimeout(() => checkPulseStop(held), 200);
      }
      return;
    }
    held.timer = setTimeout(() => sendMotion(held, {action:"beat",sequence:++held.sequence,speed:speed()}),
                            Math.max(0, 200 - (performance.now() - sent)));
  } catch (error) {
    if (press !== held) return;
    if (starting && error.rejected) {
      held.acceptanceResolved = true;
      $("gesture-accepted").textContent = "设备拒绝";
    }
    endPress(error.name === "AbortError" ? "控制应答超时" : error.message);
  }
}

async function startPoweredDrive(held, direction) {
  const limit = held.fourDrive ? (held.oneShot ? pulseMax : holdMax) : 12;
  const request = {action:"start",generation:held.generation,direction,speed:Math.min(speed(),limit)};
  if (held.fourDrive) request.pulse = held.oneShot;
  try {
    const status = latestIdle;
    if (status && status.boot === held.boot && status.generation === held.generation &&
        status.stamp === held.stamp && performance.now() - status.requestedAt < 350) {
      sendMotion(held, request);
      return;
    }
    // Let the previous GET finish instead of resetting its connection at pointerdown.
    if (pendingStatus) await pendingStatus.catch(() => {});
    if (press !== held) return;
    const remaining = 600 - (performance.now() - held.pressedAt);
    if (remaining <= 0) throw new Error("授权查询太慢，请重新按下");
    held.request = new AbortController();
    const data = await readStatus(held.request, Math.min(400, remaining), held.session, "authorize");
    if (press !== held) return;
    if (performance.now() - held.pressedAt >= 600) throw new Error("授权查询太慢，请重新按下");
    if (data.api !== 2 || (held.fourDrive ? data.four_drive !== true : data.left_pair !== true)) {
      throw new Error("遥控页面与固件版本不一致，请重新打开页面");
    }
    if (data.boot !== held.boot || data.generation !== held.generation ||
        !data.network || data.mode !== "idle" || !data.stamp) {
      endPress("解锁状态已变化或设备未就绪");
      showState(data);
      return;
    }
    held.stamp = data.stamp;
    sendMotion(held, request);
  } catch (error) {
    if (press === held) endPress(error.name === "AbortError" ? "点动前状态查询超时" : error.message);
  }
}

function begin(event) {
  if (!event.isPrimary || event.button !== 0 || press || stopping || !boot || !generation || !stamp ||
      document.hidden || event.currentTarget.disabled || !["idle","voice"].includes(statusMode)) return;
  const direction = event.currentTarget.dataset.direction;
  if (leftPair && direction !== "forward") return;
  event.preventDefault();
  try {
    event.currentTarget.setPointerCapture(event.pointerId);
  } catch {
    notice("触摸已取消，请重新按下。");
    return;
  }
  const number = new Uint32Array(1);
  do { crypto.getRandomValues(number); } while (!number[0]);
  const held = {boot,stamp,generation,session:number[0],pointer:event.pointerId,sequence:0,
                button:event.currentTarget,fourDrive,oneShot:leftPair || (fourDrive && $("drive-mode").value !== "hold"),
                timer:null,request:null,lastSent:null,
                startSent:false,acceptanceResolved:false,stopConfirmed:false,pressedAt:performance.now()};
  press = held;
  $("gesture-sent").textContent = "待提交";
  $("gesture-accepted").textContent = "—";
  $("gesture-stopped").textContent = "—";
  ++controlEpoch;
  if (leftPair || held.fourDrive) {
    $("drive-mode").disabled = true;
    notice("正在确认解锁状态。");
    startPoweredDrive(held, direction);
    return;
  }
  cancelStatus();
  notice("");
  sendMotion(held, {action:"start",generation:held.generation,direction,speed:speed()});
}

controls.forEach(button => {
  button.addEventListener("pointerdown", begin);
  for (const name of ["pointerup","pointercancel","lostpointercapture"]) {
    button.addEventListener(name, event => {
      if (press?.pointer === event.pointerId) endPress();
    });
  }
});
for (const name of ["contextmenu", "selectstart", "touchstart"]) {
  document.addEventListener(name, event => {
    if (event.target.closest?.(".pad button[data-direction]") && event.cancelable) event.preventDefault();
  }, {capture:true,passive:false});
}
$("speed").addEventListener("input", () => {
  if (holdSelected()) holdSpeed = speed();
  else pulseSpeed = speed();
  updateSpeedLimit();
});
$("drive-mode").addEventListener("change", () => {
  endPress();
  updateSpeedLimit();
  $("speed").value = String(holdSelected() ? (holdSpeed ?? holdMax) : pulseSpeed);
  updateSpeedLimit();
});
$("stop").addEventListener("click", () => stop("stop"));
$("arm").addEventListener("click", () => stop("arm"));
$("lock").addEventListener("click", () => stop("lock"));
$("emergency").addEventListener("click", () => stop("emergency"));
window.addEventListener("blur", () => endPress());
window.addEventListener("pagehide", () => endPress());
window.addEventListener("offline", () => {
  cancelStatus();
  generation = 0;
  $("arm").disabled = true;
  $("connection").classList.remove("online");
  $("connection").textContent = "网络中断";
  controls.forEach(button => button.disabled = true);
  endPress();
});
document.addEventListener("visibilitychange", () => { if (document.hidden) endPress(); else refresh(); });
setInterval(refresh, 500);
refresh();
</script>
</html>)html";

esp_err_t Reply(httpd_req_t* request, const char* status, const char* body) {
    httpd_resp_set_status(request, status);
    httpd_resp_set_type(request, "application/json; charset=utf-8");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    return httpd_resp_sendstr(request, body);
}

bool HeaderEquals(httpd_req_t* request, const char* key, const char* value) {
    char buffer[64];
    return httpd_req_get_hdr_value_str(request, key, buffer, sizeof(buffer)) == ESP_OK &&
           std::strcmp(buffer, value) == 0;
}

bool GetIpv4(const sockaddr_storage& endpoint, in_addr& ipv4) {
    if (endpoint.ss_family == AF_INET) {
        ipv4 = reinterpret_cast<const sockaddr_in&>(endpoint).sin_addr;
        return true;
    }
#if CONFIG_LWIP_IPV6
    if (endpoint.ss_family == AF_INET6) {
        const auto& ipv6 = reinterpret_cast<const sockaddr_in6&>(endpoint).sin6_addr;
        if (IN6_IS_ADDR_V4MAPPED(&ipv6)) {
            std::memcpy(&ipv4.s_addr, &ipv6.s6_addr[12], sizeof(ipv4.s_addr));
            return true;
        }
    }
#endif
    return false;
}

bool IsLocalRequest(httpd_req_t* request) {
    esp_netif_t* station = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_ip_info_t ip = {};
    if (!station || !esp_netif_is_netif_up(station) ||
        esp_netif_get_ip_info(station, &ip) != ESP_OK || !ip.ip.addr || !ip.netmask.addr) {
        return false;
    }
    sockaddr_storage peer = {};
    sockaddr_storage local = {};
    in_addr peer_ip = {};
    in_addr local_ip = {};
    socklen_t peer_size = sizeof(peer);
    socklen_t local_size = sizeof(local);
    const int socket = httpd_req_to_sockfd(request);
    if (socket < 0 ||
        getpeername(socket, reinterpret_cast<sockaddr*>(&peer), &peer_size) != 0 ||
        getsockname(socket, reinterpret_cast<sockaddr*>(&local), &local_size) != 0 ||
        !GetIpv4(peer, peer_ip) || !GetIpv4(local, local_ip) ||
        local_ip.s_addr != ip.ip.addr ||
        (peer_ip.s_addr & ip.netmask.addr) != (ip.ip.addr & ip.netmask.addr)) {
        return false;
    }
    char address[INET_ADDRSTRLEN];
    if (!inet_ntop(AF_INET, &local_ip, address, sizeof(address))) return false;
    char host[32];
    std::snprintf(host, sizeof(host), "%s:%u", address, static_cast<unsigned>(kPort));
    if (!HeaderEquals(request, "Host", host)) return false;
    if (httpd_req_get_hdr_value_len(request, "Origin") == 0) return true;
    char origin[48];
    std::snprintf(origin, sizeof(origin), "http://%s", host);
    return HeaderEquals(request, "Origin", origin);
}

const char* ModeName(MotorMode mode) {
    switch (mode) {
        case MotorMode::Disarmed: return "disarmed";
        case MotorMode::Idle: return "idle";
        case MotorMode::Voice: return "voice";
        case MotorMode::Phone: return "phone";
        case MotorMode::Emergency: return "emergency";
        case MotorMode::Fault: return "fault";
    }
    return "unknown";
}

const char* DirectionName(MotorDirection direction) {
    switch (direction) {
        case MotorDirection::Stop: return "stop";
        case MotorDirection::Forward: return "forward";
        case MotorDirection::Backward: return "backward";
        case MotorDirection::Left: return "left";
        case MotorDirection::Right: return "right";
    }
    return "unknown";
}

MotorDirection ParseDirection(const char* name) {
    if (name) {
        for (auto direction : {MotorDirection::Forward, MotorDirection::Backward,
                               MotorDirection::Left, MotorDirection::Right}) {
            if (std::strcmp(name, DirectionName(direction)) == 0) return direction;
        }
    }
    return MotorDirection::Stop;
}

bool ReadNumber(const cJSON* object, const char* name, uint32_t max, uint32_t& value) {
    const auto* item = cJSON_GetObjectItemCaseSensitive(object, name);
    if (!cJSON_IsNumber(item)) return false;
    const double number = item->valuedouble;
    if (!(number >= 1 && number <= max) || std::floor(number) != number) return false;
    value = static_cast<uint32_t>(number);
    return true;
}

esp_err_t Page(httpd_req_t* request) {
    if (!IsLocalRequest(request)) return Reply(request, "403 Forbidden", R"({"ok":false})");
    httpd_resp_set_type(request, "text/html; charset=utf-8");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    httpd_resp_set_hdr(request, "X-Frame-Options", "DENY");
    return httpd_resp_send(request, kPage, sizeof(kPage) - 1);
}

esp_err_t ReplyState(httpd_req_t* request, int64_t accepted_ms = 0) {
    const auto status = MotorController::Instance().GetStatus();
    const auto stamp = static_cast<uint32_t>(esp_timer_get_time() / 1000);
    char body[288];
    std::snprintf(body, sizeof(body),
                  R"({"api":%u,"mode":"%s","direction":"%s","speed":%u,"test":%s,"left_pair":%s,"four_drive":%s,"pulse_max":%u,"hold_max":%u,"network":%s,"generation":%lu,"boot":"%s","stamp":%lu,"accepted_ms":%lld})",
                  kHttpApiRevision, ModeName(status.mode), DirectionName(status.direction), status.speed,
                  status.test_mode ? "true" : "false", status.left_pair_test ? "true" : "false",
                  status.four_wheel_drive ? "true" : "false",
                  MotorPolicy::kFourDrivePulseMaxSpeed,
                  MotorPolicy::kFourDriveHoldMaxSpeed,
                  status.network_ready ? "true" : "false",
                  static_cast<unsigned long>(status.generation), status.boot_id.data(),
                  static_cast<unsigned long>(stamp), static_cast<long long>(accepted_ms));
    return Reply(request, "200 OK", body);
}

esp_err_t Status(httpd_req_t* request) {
    if (!IsLocalRequest(request)) return Reply(request, "403 Forbidden", R"({"ok":false})");
    return ReplyState(request);
}

esp_err_t RejectControl(httpd_req_t* request, unsigned id, const char* response, const char* reason) {
    ESP_LOGW(kTag, "POST #%u %s (%s)", id, response, reason);
    char body[80];
    std::snprintf(body, sizeof(body), R"({"ok":false,"reason":"%s"})", reason);
    return Reply(request, response, body);
}

esp_err_t Control(httpd_req_t* request) {
    // esp_http_server calls registered handlers on its server task.
    static unsigned request_id = 0;
    const unsigned id = ++request_id;
    ESP_LOGI(kTag, "POST #%u /motor/api len=%u ui=%s", id,
             static_cast<unsigned>(request->content_len),
             HeaderEquals(request, "X-Wall-E-UI", "2") ? "2" : "legacy/unknown");
    if (!IsLocalRequest(request)) return RejectControl(request, id, "403 Forbidden", "origin_or_subnet");
    if (!HeaderEquals(request, "Content-Type", "application/json") ||
        request->content_len == 0 || request->content_len > kBodyLimit) {
        RejectControl(request, id, "400 Bad Request", "content_type_or_length");
        return ESP_FAIL;
    }
    char body[kBodyLimit + 1] = {};
    size_t received = 0;
    while (received < request->content_len) {
        const int n = httpd_req_recv(request, body + received, request->content_len - received);
        if (n <= 0) {
            ESP_LOGW(kTag, "POST #%u body receive failed: result=%d bytes=%u/%u", id, n,
                     static_cast<unsigned>(received), static_cast<unsigned>(request->content_len));
            return ESP_FAIL;
        }
        received += static_cast<size_t>(n);
    }
    if (std::memchr(body, '\0', received)) return RejectControl(request, id, "400 Bad Request", "body_nul");
    const std::unique_ptr<cJSON, decltype(&cJSON_Delete)> data(
        cJSON_ParseWithLengthOpts(body, received + 1, nullptr, true), cJSON_Delete);
    const char* action = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(data.get(), "action"));
    auto& controller = MotorController::Instance();
    bool accepted = false;
    uint32_t session, speed, sequence, generation, stamp;
    int64_t accepted_ms = 0;
    const char* reject_reason = "policy_rejected";
    if (!cJSON_IsObject(data.get()) || !action) {
        return RejectControl(request, id, "400 Bad Request", "json_or_action");
    }
    const char* request_boot = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(data.get(), "boot"));
    const auto status = controller.GetStatus();
    if (!request_boot || !MatchesMotorBoot(status.boot_id.data(), request_boot)) {
        return RejectControl(request, id, "409 Conflict", "boot_mismatch");
    }
    if (std::strcmp(action, "stop") == 0) {
        controller.Stop();
        accepted = true;
    } else if (kFourWheelDrive && std::strcmp(action, "lock") == 0) {
        controller.Disarm();
        accepted = true;
    } else if (kFourWheelDrive && std::strcmp(action, "arm") == 0) {
        if (!HeaderEquals(request, "X-Wall-E-UI", "2") ||
            !ReadNumber(data.get(), "generation", UINT32_MAX, generation) ||
            !ReadNumber(data.get(), "stamp", UINT32_MAX, stamp)) {
            return RejectControl(request, id, "400 Bad Request", "arm_fields");
        }
        accepted = controller.ArmFromWeb(generation, stamp);
    } else if (std::strcmp(action, "emergency") == 0) {
        controller.EmergencyStop();
        accepted = true;
    } else if (!ReadNumber(data.get(), "session", UINT32_MAX, session)) {
        return RejectControl(request, id, "400 Bad Request", "session");
    } else if (std::strcmp(action, "release") == 0) {
        controller.PhoneRelease(session);
        accepted = true;
    } else if (std::strcmp(action, "start") == 0) {
        const auto direction = ParseDirection(
            cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(data.get(), "direction")));
        const auto* pulse_field = cJSON_GetObjectItemCaseSensitive(data.get(), "pulse");
        if (kFourWheelDrive && pulse_field && !cJSON_IsBool(pulse_field)) {
            return RejectControl(request, id, "400 Bad Request", "pulse_field");
        }
        const bool pulse = !pulse_field || cJSON_IsTrue(pulse_field);
        const auto limit = kFourWheelDrive
            ? (pulse ? MotorPolicy::kFourDrivePulseMaxSpeed : MotorPolicy::kFourDriveHoldMaxSpeed)
            : MotorPolicy::kMaxSpeed;
        if (direction == MotorDirection::Stop || !ReadNumber(data.get(), "speed", limit, speed) ||
            !ReadNumber(data.get(), "generation", UINT32_MAX, generation) ||
            !ReadNumber(data.get(), "stamp", UINT32_MAX, stamp)) {
            return RejectControl(request, id, "400 Bad Request", "start_fields");
        }
        const auto now = static_cast<uint32_t>(esp_timer_get_time() / 1000);
        accepted = controller.PhoneStart(session, direction, speed, generation, stamp, pulse);
        ESP_LOGI(kTag, "POST #%u start dir=%s mode=%s generation=%lu/%lu stamp_age_ms=%lu accepted=%d",
                 id, DirectionName(direction), ModeName(status.mode),
                 static_cast<unsigned long>(generation), static_cast<unsigned long>(status.generation),
                 static_cast<unsigned long>(now - stamp), accepted);
        if (!accepted && generation != status.generation) reject_reason = "authorization_changed";
        else if (!accepted && !FreshMotorRequest(stamp, now)) reject_reason = "stale_stamp";
    } else if (std::strcmp(action, "beat") == 0) {
        const auto limit = kFourWheelDrive ? MotorPolicy::kFourDriveHoldMaxSpeed : MotorPolicy::kMaxSpeed;
        if (!ReadNumber(data.get(), "speed", limit, speed) ||
            !ReadNumber(data.get(), "sequence", UINT32_MAX, sequence) ||
            !ReadNumber(data.get(), "stamp", UINT32_MAX, stamp)) {
            return RejectControl(request, id, "400 Bad Request", "beat_fields");
        }
        accepted = controller.PhoneHeartbeat(session, sequence, speed, stamp, accepted_ms);
    } else {
        return RejectControl(request, id, "400 Bad Request", "unknown_action");
    }
    return accepted ? ReplyState(request, accepted_ms)
                    : RejectControl(request, id, "409 Conflict", reject_reason);
}

esp_err_t ConfigureControlSocket(httpd_handle_t, int fd) {
    const timeval timeout{.tv_sec = 0, .tv_usec = 150000};
    const int enable = 1;
    if (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) < 0 ||
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout)) < 0 ||
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &enable, sizeof(enable)) < 0) {
        ESP_LOGW(kTag, "Cannot configure control socket");
        return ESP_FAIL;
    }
    return ESP_OK;
}
}  // namespace

bool MotorHttpStart() {
    static httpd_handle_t server = nullptr;
    if (server) return true;
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = kPort;
    config.ctrl_port = 32770;
    config.lru_purge_enable = true;
    config.recv_wait_timeout = 1;
    config.send_wait_timeout = 1;
    config.open_fn = ConfigureControlSocket;
    config.stack_size = 6144;
    const esp_err_t start_result = httpd_start(&server, &config);
    if (start_result != ESP_OK) {
        server = nullptr;
        ESP_LOGE(kTag, "Motor HTTP startup failed: %s", esp_err_to_name(start_result));
        return false;
    }
    const httpd_uri_t routes[] = {
        {.uri = "/", .method = HTTP_GET, .handler = Page, .user_ctx = nullptr},
        {.uri = "/motor/api", .method = HTTP_GET, .handler = Status, .user_ctx = nullptr},
        {.uri = "/motor/api", .method = HTTP_POST, .handler = Control, .user_ctx = nullptr},
    };
    for (const auto& route : routes) {
        const esp_err_t result = httpd_register_uri_handler(server, &route);
        if (result != ESP_OK) {
            ESP_LOGE(kTag, "Motor HTTP route failed: %s", esp_err_to_name(result));
            httpd_stop(server);
            server = nullptr;
            return false;
        }
    }
    ESP_LOGI(kTag, "Motor HTTP listening for Wi-Fi station subnet requests on port %u",
             static_cast<unsigned>(kPort));
    return true;
}
