const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");

const source = fs.readFileSync(path.resolve(__dirname, "../../main/boards/wall-e-s3/motor_http.cc"), "utf8");
const script = source.match(/<script>([\s\S]*?)<\/script>/)[1];
const requests = [];
const requestLogs = [];
const timers = new Map();
let now = 100;
let nextTimer = 0;
const listeners = {};
const fields = new Map();
function field(id) {
    if (!fields.has(id)) fields.set(id, {textContent: "", value: "20", disabled: false,
        classList: {toggle(){},remove(){}}, style: {setProperty(){}}, max: "80", dataset: {direction: "forward"}, events: new Map(),
        addEventListener(name, handler) { this.events.set(name, handler); }, setPointerCapture() {}});
    return fields.get(id);
}
field("backward").dataset.direction = "backward";
field("left").dataset.direction = "left";
field("right").dataset.direction = "right";
const document = {hidden: false, getElementById: field,
    querySelectorAll: () => ["forward", "backward", "left", "right"].map(field),
    addEventListener: (name, handler) => {listeners[name] = handler;}};
const ctx = vm.createContext({
    document, window: {addEventListener: (name, handler) => {listeners[name] = handler;}},
    crypto: {getRandomValues: buffer => {buffer[0] = 21;}},
    performance: {now: () => now}, AbortController,
    console: {info: (_label, entry) => requestLogs.push(entry)},
    AbortSignal: {timeout: () => new AbortController().signal},
    setInterval: () => 0, clearInterval: () => {},
    setTimeout: (handler, delay) => {timers.set(++nextTimer, {handler, due: now + delay}); return nextTimer;},
    clearTimeout: id => timers.delete(id),
    fetch: (url, options = {}) => new Promise((resolve, reject) => {
        const request = {url, method: options.method || "GET", headers: options.headers,
            body: options.body ? JSON.parse(options.body) : null, signal: options.signal,
            respond: (data, ok = true) => resolve({ok, status: ok ? 200 : 409, json: async () => data})};
        requests.push(request);
        options.signal?.addEventListener("abort", () => {
            if (!request.ignoreAbort) reject(options.signal.reason);
        }, {once: true});
    }),
});
const flush = () => new Promise(resolve => setImmediate(resolve));
const call = code => vm.runInContext(code, ctx);
const snapshot = (mode = "idle", direction = "stop", stamp = 100) => ({
    mode, direction, speed: 0, network: true, test: true, boot: "a".repeat(32), generation: 7, stamp,
});
const pointer = '({isPrimary:true,button:0,pointerId:8,preventDefault(){},currentTarget:document.getElementById("forward")})';
function advance(to) {
    now = to;
    for (const [id, timer] of [...timers]) {
        if (timer.due <= now) {
            timers.delete(id);
            timer.handler();
        }
    }
}

(async () => {
    call(script);
    requests[0].respond(snapshot());
    await flush();
    call("refresh()");
    call("begin(" + pointer + ")");
    const stale = requests[1];
    const start = requests[2];
    assert.ok(stale.signal.aborted, "start must cancel the pending status GET");
    assert.equal(start.body.action, "start");
    assert.equal(start.body.stamp, 100);
    start.respond(snapshot("phone", "forward", 130));
    await flush();
    call("refresh()");
    assert.equal(requests.length, 3, "held control must not enqueue a status GET");
    advance(300);
    const heartbeat = requests[3];
    assert.equal(heartbeat.body.action, "beat");
    assert.equal(heartbeat.body.stamp, 130);
    advance(700);
    await flush();
    assert.ok(heartbeat.signal.aborted, "timed-out heartbeat must be canceled");
    assert.equal(requests[4].body.action, "release");
    assert.match(field("direction").textContent, /前进/, "unconfirmed stop must not display stopped");
    requests[4].respond(snapshot("idle", "stop", 710));
    await flush();
    assert.equal(field("direction").textContent, "停止");
    advance(1000);
    assert.equal(requests.filter(r => r.body?.action === "beat").length, 1, "no queued beats after stop");
    await flush();
    const poll = requests.findLast(r => !r.body);
    poll.respond(snapshot("idle", "stop", 1000));
    await flush();
    call("begin(" + pointer + ")");
    const pending = requests.at(-1);
    document.hidden = true;
    listeners.visibilitychange();
    assert.ok(pending.signal.aborted);
    assert.equal(requests.at(-1).body.action, "release");
    pending.respond(snapshot("phone", "forward", 1020));
    await flush();
    advance(1400);
    assert.equal(requests.filter(r => r.body?.action === "beat").length, 1, "late start reply did not restart");
    requests.findLast(r => r.body?.action === "release").respond(snapshot("disarmed", "stop", 1400));
    await flush();
    call('showState({mode:"idle",direction:"stop",speed:0,network:true,left_pair:true})');
    assert.equal(field("speed").max, "12");
    assert.equal(field("forward").disabled, false);
    assert.equal(field("backward").disabled, true);
    call('showState({mode:"disarmed",direction:"stop",speed:0,network:true,left_pair:true})');
    assert.equal(field("forward").disabled, true);

    const pair = (stamp, generation = 7) => ({...snapshot("idle", "stop", stamp),
        generation, api: 2, test: false, left_pair: true});
    const status = data => {ctx.input = data; call("showState(input)");};
    const touch = name => field("forward").events.get(name)(call(pointer));
    document.hidden = false;
    // The previous 500 ms poll plus 110 ms of delivery would cross the device's 600 ms gate.
    status(pair(900));
    const beforePress = requests.length;
    touch("pointerdown");
    assert.equal(requests.length, beforePress + 1);
    const fresh = requests.at(-1);
    assert.equal(fresh.url, "/motor/api");
    assert.equal(fresh.method, "GET", "an expired status stamp must never be sent as a start");
    fresh.respond(pair(1390));
    await flush();
    const pairStart = requests.at(-1);
    assert.equal(pairStart.method, "POST");
    assert.equal(pairStart.url, "/motor/api");
    assert.equal(pairStart.headers["Content-Type"], "application/json");
    assert.deepEqual(pairStart.body, {boot: "a".repeat(32), session: 21, stamp: 1390,
        action: "start", generation: 7, direction: "forward", speed: 12});
    touch("pointerup");
    assert.ok(pairStart.signal.aborted);
    const pairRelease = requests.at(-1);
    assert.equal(pairRelease.body.action, "release");
    pairRelease.respond({...pair(1391), mode: "disarmed"});
    await flush();
    requests.at(-1).respond(pair(1392));
    await flush();
    status(pair(1392, 7)); // Exercise the preflight path without a tracked poll snapshot.

    const starts = () => requests.filter(request => request.body?.action === "start").length;
    const startsBefore = starts();
    touch("pointerdown");
    const canceled = requests.at(-1);
    touch("pointerup");
    canceled.respond(pair(1393));
    await flush();
    assert.equal(starts(), startsBefore, "released gesture must never start after the fresh GET");
    assert.match(field("notice").textContent, /前进指令未发送/);
    requests.at(-1).respond(pair(1394));
    await flush();
    status(pair(1394, 7)); // Exercise the preflight path without a tracked poll snapshot.
    touch("pointerdown");
    requests.at(-1).respond(pair(1395, 8));
    await flush();
    assert.equal(starts(), startsBefore, "a new S2 generation cannot authorize an old gesture");
    requests.at(-1).respond(pair(1396, 8));
    await flush();
    status(pair(1396, 8)); // Exercise the preflight path without a tracked poll snapshot.
    call("refresh()");
    const pendingPoll = requests.at(-1);
    touch("pointerdown");
    assert.equal(requests.at(-1), pendingPoll, "an in-flight GET must finish before the fresh query");
    assert.equal(pendingPoll.signal.aborted, false);
    pendingPoll.respond(pair(1397, 8));
    await flush();
    const wrongApi = requests.at(-1);
    assert.notEqual(wrongApi, pendingPoll);
    wrongApi.respond({...pair(1398, 8), api: 1});
    await flush();
    assert.equal(starts(), startsBefore, "a mismatched API must never receive a start");
    assert.match(field("notice").textContent, /版本不一致/);
    requests.at(-1).respond(pair(1400, 8));
    await flush();
    status(pair(1400, 8)); // Exercise the preflight path without a tracked poll snapshot.

    const existingBeats = requests.filter(request => request.body?.action === "beat").length;
    touch("pointerdown");
    requests.at(-1).respond(pair(1401, 8));
    await flush();
    const acceptedStart = requests.at(-1);
    acceptedStart.respond({...pair(1402, 8), mode: "phone", direction: "forward", speed: 4});
    await flush();
    const afterStart = requests.length;
    advance(1599);
    assert.equal(requests.length, afterStart, "no follow-up before the 200 ms confirmation window");
    advance(1600);
    const pulseStatus = requests.at(-1);
    assert.equal(pulseStatus.method, "GET", "an accepted one-shot must query status instead of sending a beat");
    assert.equal(requests.length, afterStart + 1);
    pulseStatus.respond({...pair(1601, 9), mode: "disarmed"});
    await flush();
    assert.equal(field("gesture-sent").textContent, "已提交");
    assert.equal(field("gesture-accepted").textContent, "已接受");
    assert.equal(field("gesture-stopped").textContent, "已确认停止");
    assert.equal(field("forward").disabled, false, "keep pointer capture until release");
    touch("pointerup");
    touch("lostpointercapture");
    const finalRelease = requests.at(-1);
    assert.equal(finalRelease.body.action, "release");
    assert.equal(finalRelease.body.session, acceptedStart.body.session);
    assert.equal(requests.length, afterStart + 2, "one release even after status has confirmed a stop");
    finalRelease.respond({...pair(1602, 10), mode: "phone", direction: "forward", speed: 2});
    await flush();
    assert.equal(field("gesture-stopped").textContent, "已确认停止",
        "a new session's motion cannot erase this gesture's confirmed stop");
    assert.equal(field("direction").textContent, "前进", "live device status still reflects the new session");
    assert.equal(requests.filter(request => request.body?.action === "beat").length, existingBeats);
    assert.ok(requestLogs.some(log => log.gesture === acceptedStart.body.session &&
        log.action === "start" && log.status === 200 && log.reason === null));
    assert.ok(requestLogs.some(log => log.gesture === acceptedStart.body.session &&
        log.action === "check_stop" && log.status === 200));
    assert.ok(requestLogs.some(log => log.gesture === acceptedStart.body.session &&
        log.action === "authorize" && log.status === 200));
    assert.ok(requestLogs.some(log => log.gesture === acceptedStart.body.session &&
        log.action === "release" && log.status === 200));
    requests.at(-1).respond(pair(1603, 10));
    await flush();
    status(pair(1603, 10)); // Exercise the preflight path without a tracked poll snapshot.

    touch("pointerdown");
    requests.at(-1).respond(pair(1604, 10));
    await flush();
    requests.at(-1).respond({ok: false, reason: "policy_rejected"}, false);
    await flush();
    assert.equal(field("gesture-sent").textContent, "已提交");
    assert.equal(field("gesture-accepted").textContent, "设备拒绝");
    assert.doesNotMatch(field("notice").textContent, /未发送/);
    assert.ok(requestLogs.some(log => log.action === "start" && log.status === 409 &&
        log.reason === "policy_rejected"));

    requests.at(-1).respond({...pair(1605, 11), mode: "disarmed"});
    await flush();
    requests.at(-1).respond(pair(1606, 12));
    await flush();
    status(pair(1606, 12)); // Exercise the preflight path without a tracked poll snapshot.
    touch("pointerdown");
    requests.at(-1).respond(pair(1607, 12));
    await flush();
    const overlappingStart = requests.at(-1);
    overlappingStart.respond({...pair(1608, 12), mode: "phone", direction: "forward", speed: 4});
    await flush();
    advance(1800);
    const overlappingStatus = requests.at(-1);
    assert.equal(overlappingStatus.method, "GET");
    overlappingStatus.ignoreAbort = true; // Model an already-delivered GET whose result completes after release.
    touch("pointercancel");
    assert.ok(overlappingStatus.signal.aborted);
    const overlappingRelease = requests.at(-1);
    assert.equal(overlappingRelease.body.action, "release", "release must not wait for a status GET");
    assert.equal(overlappingRelease.body.session, overlappingStart.body.session);
    overlappingStatus.respond({...pair(1801, 13), mode: "disarmed"});
    await flush();
    assert.equal(field("gesture-stopped").textContent, "待确认", "a canceled GET cannot confirm a later stop");
    overlappingRelease.respond({...pair(1802, 13), mode: "disarmed"});
    await flush();
    assert.equal(field("gesture-accepted").textContent, "已接受");
    assert.equal(field("gesture-stopped").textContent, "已确认停止");

    requests.at(-1).respond(pair(1803, 14));
    await flush();
    status(pair(1803, 14)); // Exercise the preflight path without a tracked poll snapshot.
    touch("pointerdown");
    requests.at(-1).respond(pair(1804, 14));
    await flush();
    requests.at(-1).respond({...pair(1805, 14), mode: "phone", direction: "forward", speed: 4});
    await flush();
    advance(2000);
    requests.at(-1).respond({...pair(2001, 15), mode: "disarmed"});
    await flush();
    assert.equal(field("gesture-stopped").textContent, "已确认停止");
    touch("pointerup");
    const timedOutRelease = requests.at(-1);
    assert.equal(timedOutRelease.body.action, "release");
    advance(2600);
    await flush();
    assert.ok(timedOutRelease.signal.aborted);
    assert.equal(field("gesture-stopped").textContent, "已确认停止",
        "a lost release reply cannot erase a confirmed stop");
    assert.match(field("notice").textContent, /松手应答未确认/);
    requests.at(-1).respond(pair(2601, 16));
    await flush();
    const quickTap = requests.length;
    touch("pointerdown");
    assert.equal(requests[quickTap].body.action, "start");
    assert.equal(requests[quickTap].body.stamp, 2601);
    touch("pointerup");
    assert.equal(requests[quickTap + 1].body.action, "release");
    assert.equal(requests[quickTap + 1].body.session, requests[quickTap].body.session);
    assert.equal(requests.length, quickTap + 2);
    requests.at(-1).respond({...pair(2602, 17), mode: "disarmed"});
    await flush();
    const four = (stamp, generation = 18) => ({...pair(stamp, generation), left_pair: false, four_drive: true, pulse_max:80});
    requests.at(-1).respond(four(2603));
    await flush();
    assert.equal(field("drive-mode-row").hidden, false);
    assert.ok(["forward", "backward", "left", "right"].every(id => !field(id).disabled));
    const steer = (id, name) => field(id).events.get(name)(call(pointer.replace('"forward")', '"' + id + '")')));
    field("drive-mode").value = "hold";
    field("drive-mode").events.get("change")();
    assert.equal(field("speed").max, "12");
    steer("backward", "pointerdown");
    const driving = requests.at(-1);
    assert.equal(driving.body.direction, "backward");
    assert.equal(driving.body.pulse, false);
    driving.respond({...four(2604), mode: "phone", direction: "backward", speed: 2});
    await flush();
    advance(2800);
    assert.equal(requests.at(-1).body.action, "beat");
    steer("backward", "pointerup");
    const stopDrive = requests.at(-1);
    assert.equal(stopDrive.body.action, "release");
    assert.equal(stopDrive.body.session, driving.body.session);
    stopDrive.respond({...four(2801, 19), mode: "disarmed"});
    await flush();
    requests.at(-1).respond(four(2802, 20));
    await flush();
    field("drive-mode").value = "pulse";
    field("drive-mode").events.get("change")();
    assert.equal(field("speed").max, "80");
    field("speed").value = "80";
    steer("right", "pointerdown");
    assert.equal(requests.at(-1).body.direction, "right");
    assert.equal(requests.at(-1).body.pulse, true);
    assert.equal(requests.at(-1).body.speed, 80);
    requests.at(-1).respond({...four(2803, 20), mode: "phone", direction: "right", speed: 2});
    await flush();
    advance(3000);
    assert.equal(requests.at(-1).method, "GET");
    console.log("motor page one-shot, continuous heartbeat, release, status, and request logging tests passed");
})().catch(error => { console.error(error); process.exitCode = 1; });
