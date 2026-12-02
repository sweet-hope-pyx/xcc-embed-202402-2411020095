"use strict";

const elements = {
  networkAddress: document.querySelector("#networkAddress"),
  connectionState: document.querySelector("#connectionState"),
  connectionText: document.querySelector("#connectionText"),
  temperatureValue: document.querySelector("#temperatureValue"),
  humidityValue: document.querySelector("#humidityValue"),
  temperatureRange: document.querySelector("#temperatureRange"),
  humidityRange: document.querySelector("#humidityRange"),
  temperatureSpark: document.querySelector("#temperatureSpark path"),
  humiditySpark: document.querySelector("#humiditySpark path"),
  sampleCount: document.querySelector("#sampleCount"),
  temperatureTrend: document.querySelector("#temperatureTrend"),
  humidityTrend: document.querySelector("#humidityTrend"),
  temperaturePoint: document.querySelector("#temperaturePoint"),
  humidityPoint: document.querySelector("#humidityPoint"),
  chartEmpty: document.querySelector("#chartEmpty"),
  firstSampleTime: document.querySelector("#firstSampleTime"),
  lastSampleTime: document.querySelector("#lastSampleTime"),
  receivedAt: document.querySelector("#receivedAt"),
  sampleSequence: document.querySelector("#sampleSequence"),
  sensorState: document.querySelector("#sensorState"),
  dataAge: document.querySelector("#dataAge"),
  lastError: document.querySelector("#lastError"),
  syncButton: document.querySelector("#syncButton"),
  syncResult: document.querySelector("#syncResult"),
  transportLabel: document.querySelector("#transportLabel"),
  lastRefresh: document.querySelector("#lastRefresh"),
  toast: document.querySelector("#toast"),
};

let pollTimer = null;
let toastTimer = null;

function oneDecimal(value) {
  return Number.isFinite(Number(value)) ? Number(value).toFixed(1) : "--.-";
}

function compactTime(value) {
  if (!value) {
    return "--:--:--";
  }
  const date = new Date(String(value).replace(" ", "T"));
  if (Number.isNaN(date.getTime())) {
    return String(value).split(" ").pop() || "--:--:--";
  }
  return date.toLocaleTimeString("zh-CN", {
    hour12: false,
    hour: "2-digit",
    minute: "2-digit",
    second: "2-digit",
  });
}

function buildPath(history, key, width, height) {
  if (!history.length) {
    return { path: "", last: null };
  }
  const values = history
    .map((item) => Number(item[key]))
    .filter((value) => Number.isFinite(value));
  if (!values.length) {
    return { path: "", last: null };
  }

  const minimum = Math.min(...values);
  const maximum = Math.max(...values);
  const spread = maximum - minimum || 1;
  const left = 4;
  const right = width - 4;
  const top = 5;
  const bottom = height - 5;
  const denominator = Math.max(1, history.length - 1);
  const points = history.map((item, index) => {
    const value = Number(item[key]);
    const x = left + (index / denominator) * (right - left);
    const y = top + ((maximum - value) / spread) * (bottom - top);
    return { x, y };
  });
  const path = points
    .map((point, index) => `${index === 0 ? "M" : "L"}${point.x.toFixed(2)} ${point.y.toFixed(2)}`)
    .join(" ");
  return { path, last: points.at(-1) };
}

function renderStatus(status) {
  const state = status?.state || "disconnected";
  const labels = {
    ok: "实时连接 · 每秒刷新",
    error: "传感器采集失败 · 保留上一个有效值",
    stale: `数据已过期 · ${status?.age_seconds ?? "?"} 秒前更新`,
    disconnected: "开发板已断开 · 不显示为正常",
    waiting: "缓存服务在线 · 等待开发板样本",
  };
  elements.connectionState.dataset.state = state;
  elements.connectionText.textContent = labels[state] || status?.label || "状态未知";
  elements.sensorState.textContent = status?.label || "等待数据";
}

function renderHistory(history) {
  const trend = buildPath(history, "temperature", 540, 220);
  const humidity = buildPath(history, "humidity", 540, 220);
  elements.temperatureTrend.setAttribute("d", trend.path);
  elements.humidityTrend.setAttribute("d", humidity.path);

  for (const [pointElement, point] of [
    [elements.temperaturePoint, trend.last],
    [elements.humidityPoint, humidity.last],
  ]) {
    if (point) {
      pointElement.setAttribute("cx", point.x.toFixed(2));
      pointElement.setAttribute("cy", point.y.toFixed(2));
      pointElement.setAttribute("opacity", "1");
    } else {
      pointElement.setAttribute("opacity", "0");
    }
  }

  const shortHistory = history.slice(-42);
  elements.temperatureSpark.setAttribute(
    "d",
    buildPath(shortHistory, "temperature", 180, 64).path,
  );
  elements.humiditySpark.setAttribute(
    "d",
    buildPath(shortHistory, "humidity", 180, 64).path,
  );

  elements.sampleCount.textContent = `${history.length} SAMPLES`;
  elements.chartEmpty.hidden = history.length > 0;
  elements.firstSampleTime.textContent = compactTime(history.at(0)?.received_at);
  elements.lastSampleTime.textContent = compactTime(history.at(-1)?.received_at);
}

function renderSync(sync) {
  const state = sync?.state || "idle";
  const active = ["queued", "waiting_ack", "waiting_result"].includes(state);
  const messages = {
    idle: "校时请求会异步排队，开发板返回 TIME 结果后才算成功",
    queued: "校时请求已进入队列，正在等待上位机发送",
    waiting_ack: "已发送 0xFF 边界，等待开发板 ACK",
    waiting_result: "已发送 7 字节时间，等待开发板 TIME 结果",
    success: sync?.result
      ? `开发板已确认校时成功：${sync.result}`
      : "开发板已确认校时成功",
    failed: `校时失败：${sync?.error || "开发板未确认"}`,
  };

  elements.syncResult.dataset.state = state;
  elements.syncResult.textContent = messages[state] || messages.idle;
  elements.syncButton.disabled = active || !elements.syncButton.dataset.connected;
  elements.syncButton.textContent = active
    ? "校时处理中 · 等待 ACK / TIME"
    : "使用上位机时间校准开发板";

}

function renderData(data) {
  const status = data.status || {};
  const latest = data.latest;
  const ranges = data.ranges || {};
  const history = Array.isArray(data.history) ? data.history : [];
  const serial = data.serial || {};

  renderStatus(status);
  elements.temperatureValue.textContent = oneDecimal(latest?.temperature);
  elements.humidityValue.textContent = oneDecimal(latest?.humidity);
  elements.temperatureRange.textContent =
    `MIN ${oneDecimal(ranges.temperature_min)} / MAX ${oneDecimal(ranges.temperature_max)}`;
  elements.humidityRange.textContent =
    `MIN ${oneDecimal(ranges.humidity_min)} / MAX ${oneDecimal(ranges.humidity_max)}`;
  elements.receivedAt.textContent = compactTime(latest?.received_at);
  elements.sampleSequence.textContent = latest?.sequence ?? "—";
  elements.dataAge.textContent =
    status.age_seconds === null || status.age_seconds === undefined
      ? "—"
      : `${status.age_seconds} 秒前`;

  if (data.last_error) {
    elements.lastError.hidden = false;
    elements.lastError.textContent =
      `最近错误 ${data.last_error.code} · ${data.last_error.received_at}` +
      (data.last_error.detail ? ` · ${data.last_error.detail}` : "");
  } else {
    elements.lastError.hidden = true;
  }

  renderHistory(history);

  elements.syncButton.dataset.connected = serial.connected ? "true" : "";
  renderSync(data.sync);
  elements.transportLabel.textContent =
    `${serial.mode || "LOCAL"} TO WEB · LOCAL NETWORK · ` +
    `${serial.baudrate || 115200} BPS`;
  elements.lastRefresh.textContent = `刷新于 ${compactTime(data.generated_at)}`;
  document.title =
    latest
      ? `${oneDecimal(latest.temperature)}°C / ${oneDecimal(latest.humidity)}%RH · 环境监测`
      : "STM32 环境监测站";
}

function renderUnavailable() {
  elements.connectionState.dataset.state = "disconnected";
  elements.connectionText.textContent = "上位机连接中断 · 保留页面数据";
  elements.sensorState.textContent = "缓存服务不可用";
  elements.syncButton.dataset.connected = "";
  renderSync({ state: "failed", error: "上位机服务不可达" });
}

function showToast(message) {
  elements.toast.textContent = message;
  elements.toast.classList.add("is-visible");
  window.clearTimeout(toastTimer);
  toastTimer = window.setTimeout(() => {
    elements.toast.classList.remove("is-visible");
  }, 2800);
}

async function requestSync() {
  elements.syncButton.disabled = true;
  try {
    const response = await fetch("/api/sync", { method: "POST" });
    const body = await response.json();
    showToast(body.message || "校时请求已处理");
    if (response.status !== 202) {
      elements.syncResult.dataset.state = "failed";
      elements.syncResult.textContent = body.message || "校时请求未被接受";
    } else {
      elements.syncResult.dataset.state = "queued";
      elements.syncResult.textContent =
        `请求 #${body.request_id} 已排队，HTTP 202 不代表校时成功`;
    }
  } catch (error) {
    showToast("无法连接上位机缓存服务");
    elements.syncResult.dataset.state = "failed";
    elements.syncResult.textContent = `校时请求失败：${error.message}`;
  } finally {
    requestAnimationFrame(poll);
  }
}

async function poll() {
  window.clearTimeout(pollTimer);
  try {
    const response = await fetch("/api/data", {
      cache: "no-store",
      headers: { Accept: "application/json" },
    });
    if (!response.ok) {
      throw new Error(`HTTP ${response.status}`);
    }
    renderData(await response.json());
  } catch (error) {
    renderUnavailable();
  } finally {
    pollTimer = window.setTimeout(poll, 1000);
  }
}

elements.networkAddress.textContent = window.location.host || "LOCAL NETWORK";
elements.syncButton.addEventListener("click", requestSync);
window.addEventListener("online", poll);
poll();
