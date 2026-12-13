function $(s) {
  return document.querySelector(s);
}
const IS_DEV = window.location.host === "127.0.0.1:8080";
const T = {
  master: $("#t"),
  fileRow: function () {
    const tmp = document.createElement("template");
    tmp.innerHTML =
      this.master.content.querySelector("table tr.file-row").outerHTML;
    return tmp.content;
  },
  pathRow: function () {
    const tmp = document.createElement("template");
    tmp.innerHTML =
      this.master.content.querySelector("table tr.path-row").outerHTML;
    return tmp.content;
  },
  uploadLoading: function () {
    const tmp = document.createElement("template");
    tmp.innerHTML =
      this.master.content.querySelector(".upload-loading").outerHTML;
    return tmp.content;
  },
};

const EXECUTABLE = {
  ir: "ir tx_from_file",
  sub: "subghz tx_from_file",
  js: "js run_from_file",
  bjs: "js run_from_file",
  txt: "badusb run_from_file",
  mp3: "play",
  wav: "play",
};

const Dialog = {
  _bg: function (show) {
    let bg = $(".dialog-background");
    let dialogs = document.querySelectorAll(".dialog");
    dialogs.forEach((dialog) => {
      if (!dialog.classList.contains("hidden")) dialog.classList.add("hidden");
    });
    if (show) {
      bg.classList.remove("hidden");
    } else {
      bg.classList.add("hidden");
    }
  },
  show: function (dialogName) {
    if (dialogName !== "editor" && !canLeaveEditor()) return false;
    stopAutoReload();
    this._bg(true);
    let dialog = $(".dialog." + dialogName);
    dialog.classList.remove("hidden");
    if (dialogName === "navigator") autoReloadScreen();
    return true;
  },
  hide: function () {
    if (!canLeaveEditor()) return false;
    stopAutoReload();
    this._bg(false);
    this.loading.hide();

    if (currentDrive && currentPath) {
      updateURL(currentDrive, currentPath, null);
    }
  },
  loading: {
    show: function (message) {
      $(".loading-area").classList.remove("hidden");
      $(".loading-area .text").textContent = message || "جارٍ التحميل…";
    },
    hide: function () {
      $(".loading-area").classList.add("hidden");
    },
  },
  showOneInput: function (name, inputVal, data) {
    const dbForm = {
      renameFolder: {
        title: "إعادة تسمية المجلد: " + inputVal,
        label: `اسم المجلد الجديد:`,
        action: "إعادة تسمية",
      },
      renameFile: {
        title: "إعادة تسمية الملف: " + inputVal,
        label: `اسم الملف الجديد:`,
        action: "إعادة تسمية",
      },
      createFolder: {
        title: "إنشاء مجلد",
        label: `اسم المجلد:`,
        action: "إنشاء مجلد",
      },
      createFile: {
        title: "إنشاء ملف",
        label: `اسم الملف:`,
        action: "إنشاء ملف",
      },
      serial: {
        title: "أمر الجهاز",
        label: `الأمر:`,
        action: "تشغيل",
      },
    };

    let config = dbForm[name];
    if (!config) {
      alert("نافذة غير معروفة: " + name);
      console.error("Dialog.showOneInput: Invalid dialog name", name);
      return;
    }

    let dialog = $(".dialog.oinput");
    dialog.setAttribute("data-cache", data);
    dialog.querySelector(".oinput-title").textContent = config.title;
    dialog.querySelector(".oinput-label").textContent = config.label;
    dialog.querySelector("#oinput-input").value = inputVal;
    dialog.querySelector(".act-save-oinput-file").textContent = config.action;
    this.show("oinput");
    dialog.querySelector("#oinput-input").select();
    return dialog;
  },
};

function handleAuthError() {
  if (
    confirm(
      "انتهت الجلسة أو لم يعد الدخول مصرحًا. هل تريد فتح صفحة تسجيل الدخول؟",
    )
  ) {
    window.location.href = "/";
  } else {
    Dialog.loading.hide();
  }
}

function recoveryNote(response) {
  const match = /(?:^|\n)Previous file preserved at: ([^\r\n]+)/.exec(response || "");
  return match ? "\nالنسخة السابقة محفوظة في: " + match[1] : "";
}

function apiErrorMessage(status, response) {
  const messages = {
    400: "البيانات أو المسار غير صالح",
    401: "غير مصرح بالدخول",
    404: "الملف أو المسار غير موجود",
    409: "يوجد ملف أو مجلد بهذا الاسم",
    413: "حجم البيانات يتجاوز الحد المسموح",
    503: "الجهاز أو التخزين غير متاح مؤقتًا",
    507: "تعذر إتمام الحفظ في التخزين",
  };
  return `${messages[status] || "تعذر الطلب"} (${status})` + recoveryNote(response);
}

function request(url, data, method = "GET") {
  return new Promise((resolve, reject) => {
    const req = new XMLHttpRequest();
    let realUrl = (IS_DEV ? "/bruce" : "") + url;
    let body = null;
    if (method === "GET" && data) {
      realUrl += (realUrl.includes("?") ? "&" : "?") + new URLSearchParams(data);
    } else if (data) {
      body = new FormData();
      for (const [key, value] of Object.entries(data)) body.append(key, value);
    }
    req.open(method, realUrl, true);
    req.timeout = 15000;
    req.onload = () => {
      if (req.status >= 200 && req.status < 300) return resolve(req.responseText);
      if (req.status === 401) handleAuthError();
      const error = new Error(apiErrorMessage(req.status, req.responseText));
      error.status = req.status;
      reject(error);
    };
    const connectionError = (message) => {
      const error = new Error(message);
      error.connection = true;
      reject(error);
    };
    req.onerror = () => connectionError("تعذر الاتصال بالشبكة");
    req.ontimeout = () => connectionError("انتهت مهلة الاتصال بالشبكة");
    req.onabort = () => connectionError("أُلغي الطلب");
    req.send(body);
  });
}
function requestGet(url, data) { return request(url, data); }
function requestPost(url, data) { return request(url, data, "POST"); }

// Legacy devices sometimes return HTTP 200 for a failed mutation.
// Apply this only to operation results, never to arbitrary file contents.
function requireSuccess(result) {
  if (/^\s*(fail(?:ed)?|error)\b/i.test(result)) throw new Error("فشل تنفيذ العملية" + recoveryNote(result));
  if (/^\s*\{/.test(result)) {
    const response = JSON.parse(result);
    if (response.ok === false) throw new Error("فشل تنفيذ العملية" + recoveryNote(response.error));
  }
  const recovery = recoveryNote(result);
  if (recovery) alert("اكتملت العملية مع الاحتفاظ بنسخة سابقة." + recovery);
  return result;
}

function canLeaveEditor() {
  if (!$(".dialog.editor:not(.hidden)")) return true;
  if (EDITOR_SAVING) return false;
  const editor = $(".dialog.editor .file-content");
  return !isModified(editor) || confirm("توجد تغييرات غير محفوظة. هل تريد تجاهلها؟");
}

function stringToId(str) {
  let hash = 0,
    i,
    chr;
  if (str.length === 0) return hash.toString();
  for (i = 0; i < str.length; i++) {
    chr = str.charCodeAt(i);
    hash = (hash << 5) - hash + chr;
    hash |= 0; // Convert to 32bit integer
  }
  return "id_" + Math.abs(hash);
}

const _queueUpload = [];
let _runningUpload = false;
function appendFileToQueue(files) {
  Dialog.show("upload");
  let d = $(".dialog.upload");
  for (let i = 0; i < files.length; i++) {
    let file = files[i];
    let filename = file.webkitRelativePath || file.name;
    let fileId = stringToId(filename);
    let progressBar = T.uploadLoading();
    progressBar.querySelector(".upload-name").textContent = filename;
    progressBar
      .querySelector(".upload-loading .bar")
      .setAttribute("id", fileId);

    d.querySelector(".dialog-body").appendChild(progressBar);
  }
}
async function appendDroppedFiles(entry) {
  if (entry.isFile) {
    const file = await new Promise((resolve, reject) => entry.file(resolve, reject));
    const fileWithPath = new File([file], entry.fullPath.replace(/^\//, ""), { type: file.type });
    appendFileToQueue([fileWithPath]);
    _queueUpload.push(fileWithPath);
  } else if (entry.isDirectory) {
    const reader = entry.createReader();
    for (;;) {
      const entries = await new Promise((resolve, reject) => reader.readEntries(resolve, reject));
      if (!entries.length) break;
      for (const child of entries) await appendDroppedFiles(child);
    }
  }
}

async function uploadFile() {
  if (_queueUpload.length === 0) {
    _runningUpload = false;
    $(".dialog.upload .dialog-body").innerHTML = "";
    fetchSystemInfo();
    fetchFiles(currentDrive, currentPath);
    Dialog.hide();
    return;
  }

  return new Promise((resolve, reject) => {
    _runningUpload = true;
    let file = _queueUpload.shift();
    let fd = new FormData();
    let filename = file.webkitRelativePath || file.name;
    let fileId = stringToId(filename);
    fd.append("folder", currentPath);
    fd.append("fs", currentDrive);
    fd.append("file", file, filename);

    let realUrl = `/upload`;
    if (IS_DEV) realUrl = "/bruce" + realUrl;
    let req = new XMLHttpRequest();
    req.upload.onprogress = (e) => {
      if (e.lengthComputable) {
        var percent = (e.loaded / e.total) * 100;
        $("#" + fileId).style.width = Math.round(percent) + "%";
      }
    };
    req.onload = () => {
      if (req.status >= 200 && req.status < 300) {
        uploadFile();
        resolve(req.responseText);
      } else {
        failUpload(apiErrorMessage(req.status, req.responseText));
      }
    };
    const failUpload = (message) => {
      _runningUpload = false;
      _queueUpload.length = 0;
      Dialog.hide();
      alert(message + "\nلم تُرفع بقية الملفات. أعد اختيارها للمحاولة مجددًا.");
      resolve(false);
    };
    req.onabort = () => failUpload("أُلغي رفع الملف.");
    req.onerror = () => failUpload("انقطع الاتصال أثناء رفع الملف.");
    req.open("POST", realUrl, true);
    req.send(fd);
  });
}

async function runCommand(cmd) {
  Dialog.loading.show("جارٍ تنفيذ الأمر…");
  try {
    requireSuccess(await requestPost("/cm", { cmnd: cmd }));
    return true;
  } catch (error) {
    alert("تعذر تنفيذ الأمر: " + error.message);
    return false;
  } finally {
    Dialog.loading.hide();
  }
}

function getSerialCommand(fileName) {
  let extension = fileName.split(".");
  if (extension.length > 1) {
    extension = extension[extension.length - 1].toLowerCase();
    return EXECUTABLE[extension];
  }

  return undefined;
}

function calcHash(str) {
  let hash = 5381;
  str = str.replace(/\r\n/g, "\n").replace(/\r/g, "\n");
  for (let i = 0; i < str.length; i++) {
    hash = ((hash << 5) + hash) ^ str.charCodeAt(i); // djb2 xor variant
    hash = hash >>> 0; // force unsigned 32-bit
  }

  return hash.toString(16).padStart(8, "0");
}

// Line numbers functionality
function updateLineNumbers() {
  const textarea = $(".dialog.editor .file-content");
  const lineNumbers = $(".dialog.editor .line-numbers");

  if (!textarea || !lineNumbers) return;

  const lines = textarea.value.split("\n");
  const lineCount = lines.length;

  // Generate line numbers
  let lineNumbersHTML = "";
  for (let i = 1; i <= lineCount; i++) {
    lineNumbersHTML += i + "\n";
  }

  lineNumbers.textContent = lineNumbersHTML;
}

function syncScrolling() {
  const textarea = $(".dialog.editor .file-content");
  const lineNumbers = $(".dialog.editor .line-numbers");

  if (!textarea || !lineNumbers) return;

  lineNumbers.scrollTop = textarea.scrollTop;
}

function parseFileList(response) {
  const text = response.trim();
  let files;
  if (text.startsWith("{")) {
    const data = JSON.parse(text);
    if (!Array.isArray(data.files)) throw new Error("قائمة الملفات غير صالحة");
    files = data.files.map((entry) => {
      if (typeof entry.name !== "string" || typeof entry.path !== "string" ||
          !entry.path.startsWith("/") || !["file", "dir"].includes(entry.type)) {
        throw new Error("بيانات ملف غير صالحة");
      }
      return { type: entry.type === "file" ? "Fi" : "Fo", name: entry.name,
        path: entry.path, size: typeof entry.size === "number" ? entry.size + " B" : String(entry.size ?? "") };
    });
  } else {
    // Greedy name captures embedded colons; the first and last delimiters are structural.
    files = text ? text.split("\n").filter(Boolean).map((line) => {
      const match = /^(Fi|Fo|pa):(.*):([^:]*)$/.exec(line.replace(/\r$/, ""));
      if (!match) throw new Error("تعذر قراءة صيغة قائمة الملفات");
      return { type: match[1], name: match[2], size: match[3] };
    }).filter((entry) => entry.type !== "pa") : [];
  }
  if (currentPath !== "/") files.unshift({type: "pa", name: "..", size: ""});
  return files;
}

function renderFileRow(fileList) {
  $("table.explorer tbody").innerHTML = "";
  parseFileList(fileList)
    .sort((a, b) => a.type === b.type ? a.name.localeCompare(b.name) : (a.type === "pa" ? -1 : b.type === "pa" ? 1 : b.type.localeCompare(a.type)))
    .forEach(({ type, name, size, path }) => {
      let e;
      let dPath = (
        (currentPath.endsWith("/") ? currentPath : currentPath + "/") + name
      ).replace(/\/\//g, "/");
      if (path) dPath = path;
      if (type === "pa") {
        if (dPath === "/") return;
        e = T.pathRow();
        let preFolder = currentPath.substring(0, currentPath.lastIndexOf("/"));
        if (preFolder === "") preFolder = "/";
        e.querySelector(".path-row").setAttribute("data-path", preFolder);
        e.querySelector(".path-row td").classList.add("act-browse");
      } else if (type === "Fi") {
        e = T.fileRow();
        e.querySelector(".file-row").setAttribute("data-file", dPath);
        e.querySelector(".act-rename").setAttribute(
          "data-action",
          "renameFile",
        );
        e.querySelector(".col-name").classList.add("act-edit-file");
        e.querySelector(".col-name").textContent = name;
        e.querySelector(".col-name").setAttribute("title", name);
        e.querySelector(".col-size").textContent = size;
        e.querySelector(".col-action").classList.add("type-file");

        let downloadUrl = `/file?fs=${currentDrive}&name=${encodeURIComponent(dPath)}&action=download`;
        if (IS_DEV) downloadUrl = "/bruce" + downloadUrl;
        e.querySelector(".act-download").setAttribute("download", name);
        e.querySelector(".act-download").setAttribute("href", downloadUrl);

        let serialCmd = getSerialCommand(name);
        if (serialCmd) {
          e.querySelector(".act-play").setAttribute(
            "data-cmd",
            serialCmd + ' "' + dPath + '"',
          );
          e.querySelector(".col-action").classList.add("executable");
        }
      } else if (type === "Fo") {
        e = T.fileRow();
        e.querySelector(".col-name").classList.add("act-browse");
        e.querySelector(".file-row").setAttribute("data-path", dPath);
        e.querySelector(".act-rename").setAttribute(
          "data-action",
          "renameFolder",
        );
        e.querySelector(".col-name").textContent = name;
        e.querySelector(".col-name").setAttribute("title", name);
        e.querySelector(".col-action").classList.add("type-folder");
      }
      if (e) $("table.explorer tbody").appendChild(e);
    });
}

let sdCardAvailable = false;
let currentDrive;
let currentPath;
const btnRefreshFolder = $("#refresh-folder");

// URL state management
function updateURL(drive, path, editFile = null) {
  const params = new URLSearchParams();
  if (drive) params.set("drive", drive);
  if (path && path !== "/") params.set("path", path);
  if (editFile) params.set("edit", editFile);

  const newURL =
    window.location.pathname +
    (params.toString() ? "?" + params.toString() : "");
  window.history.replaceState({ drive, path, editFile }, "", newURL);
}

function getURLParams() {
  const params = new URLSearchParams(window.location.search);
  return {
    drive: params.get("drive"),
    path: params.get("path") || "/",
    editFile: params.get("edit"),
  };
}

function validDrive(drive) {
  return ["SD", "LittleFS"].includes(drive) && (drive !== "SD" || sdCardAvailable)
    ? drive : (sdCardAvailable ? "SD" : "LittleFS");
}
function validPath(path) {
  return typeof path === "string" && path.startsWith("/") ? path.replace(/\/+$/, "") || "/" : "/";
}
let FILE_LIST_GENERATION = 0;
async function fetchFiles(drive, path) {
  const generation = ++FILE_LIST_GENERATION;
  drive = validDrive(drive);
  path = validPath(path);
  btnRefreshFolder.classList.add("reloading");
  currentDrive = drive;
  currentPath = path;
  updateURL(drive, path, getURLParams().editFile);
  $(".act-browse.active")?.classList.remove("active");
  $(`.act-browse[data-drive='${drive}']`)?.classList.add("active");
  $(".current-path").textContent = drive + ":" + path;
  try {
    const result = await requestGet("/listfiles", { fs: drive, folder: path, format: "json" });
    if (generation !== FILE_LIST_GENERATION) return false;
    renderFileRow(result);
    return true;
  } catch (error) {
    if (generation === FILE_LIST_GENERATION) alert("تعذر عرض الملفات: " + error.message);
    return false;
  } finally {
    if (generation === FILE_LIST_GENERATION) btnRefreshFolder.classList.remove("reloading");
  }
}

async function fetchSystemInfo() {
  Dialog.loading.show("جارٍ قراءة معلومات الجهاز…");
  try {
    const info = JSON.parse(await requestGet("/systeminfo"));
    $(".bruce-version").textContent = info.BRUCE_VERSION;
    $(".free-space .free-sd span").textContent = `${info.SD.used} / ${info.SD.total}`;
    $(".free-space .free-fs span").textContent = `${info.LittleFS.used} / ${info.LittleFS.total}`;
    sdCardAvailable = info.SD.total !== "0 B";
  } catch (error) {
    alert("تعذر قراءة معلومات الجهاز: " + error.message);
  } finally {
    Dialog.loading.hide();
  }
}

let EDITOR_SAVING = false;
async function saveEditorFile(runFile = false) {
  if (EDITOR_SAVING) return false;
  EDITOR_SAVING = true;
  const editor = $(".dialog.editor .file-content");
  const filename = $(".dialog.editor .editor-file-name").textContent;
  const content = editor.value;
  const drive = editor.dataset.drive || currentDrive;
  const saveButton = $(".act-save-edit-file");
  const runButton = $(".act-run-edit-file");
  Dialog.loading.show("جارٍ الحفظ…");
  saveButton.disabled = true;
  runButton.disabled = true;
  try {
    if (isModified(editor)) {
      requireSuccess(await requestPost("/edit", { fs: drive, name: filename, content }));
      editor.setAttribute("data-hash", calcHash(content));
    }
    // A pending edit made during the request must not be mistaken for the saved version.
    if (runFile && editor.value === content) {
      const serial = getSerialCommand(filename);
      if (serial !== undefined) return await runCommand(serial + ' "' + filename + '"');
    }
    return true;
  } catch (error) {
    alert("تعذر حفظ الملف: " + error.message);
    return false;
  } finally {
    EDITOR_SAVING = false;
    saveButton.disabled = !isModified(editor);
    runButton.disabled = false;
    Dialog.loading.hide();
  }
}

async function openEditor(file, drive = currentDrive) {
  if (!canLeaveEditor()) return false;
  Dialog.loading.show("جارٍ تحميل المحتوى…");
  try {
    const content = await requestGet("/file", { fs: validDrive(drive), name: file, action: "edit" });
    const editor = $(".dialog.editor .file-content");
    editor.value = content;
    editor.dataset.drive = validDrive(drive);
    editor.setAttribute("data-hash", calcHash(content));
    $(".dialog.editor .editor-file-name").textContent = file;
    $(".act-save-edit-file").disabled = true;
    $(".act-run-edit-file").classList.toggle("hidden", getSerialCommand(file) === undefined);
    updateLineNumbers();
    Dialog.show("editor");
    updateURL(currentDrive, currentPath, file);
    return true;
  } catch (error) {
    alert("تعذر فتح الملف: " + error.message);
    updateURL(currentDrive, currentPath, null);
    return false;
  } finally {
    Dialog.loading.hide();
  }
}

function isModified(target) {
  let oldHash = target.getAttribute("data-hash");
  let newHash = calcHash(target.value);
  return oldHash !== newHash;
}

async function openNavigator() {
  if (Dialog.show("navigator") === false) return;
  await reloadScreen();
}

let SCREEN_NAVIGATING = false;
async function runNavigation(direction) {
  if (SCREEN_NAVIGATING) return;
  SCREEN_NAVIGATING = true;
  try {
    drawCanvasLoading();
    await requestPost("/cm", { cmnd: `nav ${direction.toLowerCase()}` });
    await reloadScreen();
  } catch (error) {
    alert("تعذر تنفيذ الأمر: " + error.message);
    console.error(error);
  } finally {
    SCREEN_NAVIGATING = false;
  }
}

const btnForceReload = $("#force-reload");
let SCREEN_RELOAD = false;
async function reloadScreen() {
  if (SCREEN_RELOAD) return;
  SCREEN_RELOAD = true;
  btnForceReload.classList.add("reloading");
  try {
    let binResponse = await fetch((IS_DEV ? "/bruce" : "") + "/getscreen");
    if (!binResponse.ok) {
      if (binResponse.status === 401) handleAuthError();
      throw new Error(`تعذر الطلب (${binResponse.status})`);
    }
    let arrayBuffer = await binResponse.arrayBuffer();
    let screenData = new Uint8Array(arrayBuffer);
    await renderTFT(screenData);
  } catch (error) {
    console.error("Failed to reload screen:", error);
    alert("تعذر تحديث الشاشة: " + error.message);
  } finally {
    btnForceReload.classList.remove("reloading");
    SCREEN_RELOAD = false;
  }
}

const eConfigAutoReload = $("#navigator-auto-reload");
let AUTO_RELOAD_SCREEN = null;
let AUTO_RELOAD_GENERATION = 0;
function stopAutoReload() {
  ++AUTO_RELOAD_GENERATION;
  if (AUTO_RELOAD_SCREEN !== null) clearTimeout(AUTO_RELOAD_SCREEN);
  AUTO_RELOAD_SCREEN = null;
}
function autoReloadScreen() {
  stopAutoReload();
  const generation = AUTO_RELOAD_GENERATION;
  const timer = Number(eConfigAutoReload.value);
  if (!(timer > 0) || !$(".dialog.navigator:not(.hidden)")) return;
  const tick = async () => {
    if (generation !== AUTO_RELOAD_GENERATION || !$(".dialog.navigator:not(.hidden)")) return;
    await reloadScreen();
    if (generation === AUTO_RELOAD_GENERATION && $(".dialog.navigator:not(.hidden)")) {
      AUTO_RELOAD_SCREEN = setTimeout(tick, timer);
    }
  };
  AUTO_RELOAD_SCREEN = setTimeout(tick, timer);
}

/// TFT RENDER
let loadingDrawn = false;
const imageCache = {}; // global
async function renderTFT(data) {
  loadingDrawn = false;
  const canvas = $("#navigator-screen");
  const ctx = canvas.getContext("2d");

  const loadImage = async (url) => {
    if (imageCache[url]) return imageCache[url];
    return new Promise((resolve, reject) => {
      const img = new Image();
      img.onload = () => {
        imageCache[url] = img;
        resolve(img);
      };
      img.onerror = (err) => reject(err);
      img.src = url;
    });
  };

  const drawImageCached = async (img_url, input) => {
    if (IS_DEV) img_url = "/bruce" + img_url;
    let img = await loadImage(img_url);
    let drawX = input.x;
    let drawY = input.y;

    if (input.center === 1) {
      drawX += (canvas.width - img.width) / 2;
      drawY += (canvas.height - img.height) / 2;
    }
    ctx.drawImage(img, drawX, drawY);
  };

  const color565toCSS = (color565) => {
    const r = (((color565 >> 11) & 0x1f) * 255) / 31;
    const g = (((color565 >> 5) & 0x3f) * 255) / 63;
    const b = ((color565 & 0x1f) * 255) / 31;
    return `rgb(${r},${g},${b})`;
  };

  const drawRoundRect = (ctx, input, fill) => {
    const { x, y, w, h, r } = input;
    ctx.beginPath();
    ctx.moveTo(x + r, y);
    ctx.arcTo(x + w, y, x + w, y + h, r);
    ctx.arcTo(x + w, y + h, x, y + h, r);
    ctx.arcTo(x, y + h, x, y, r);
    ctx.arcTo(x, y, x + w, y, r);
    ctx.closePath();
    if (fill) ctx.fill();
    else ctx.stroke();
  };

  let startData = 0;
  const getByteValue = (dataType) => {
    if (dataType === "int8") {
      return data[startData++];
    } else if (dataType === "int16") {
      let value = (data[startData] << 8) | data[startData + 1];
      startData += 2;
      return value;
    } else if (dataType.startsWith("s")) {
      let strLength = parseInt(dataType.substring(1));
      let strBytes = data.slice(startData, startData + strLength);
      startData += strLength;
      return new TextDecoder().decode(strBytes);
    }
  };

  const byteToObject = (fn, size) => {
    let keysMap = {
      0: ["fg"], // FILLSCREEN
      1: ["x", "y", "w", "h", "fg"], // DRAWRECT
      2: ["x", "y", "w", "h", "fg"], // FILLRECT
      3: ["x", "y", "w", "h", "r", "fg"], // DRAWROUNDRECT
      4: ["x", "y", "w", "h", "r", "fg"], // FILLROUNDRECT
      5: ["x", "y", "r", "fg"], // DRAWCIRCLE
      6: ["x", "y", "r", "fg"], // FILLCIRCLE
      7: ["x", "y", "x2", "y2", "x3", "y3", "fg"], // DRAWTRIANGLE
      8: ["x", "y", "x2", "y2", "x3", "y3", "fg"], // FILLTRIANGLE
      9: ["x", "y", "rx", "ry", "fg"], // DRAWELLIPSE
      10: ["x", "y", "rx", "ry", "fg"], // FILLELLIPSE
      11: ["x", "y", "x1", "y1", "fg"], // DRAWLINE
      12: ["x", "y", "r", "ir", "startAngle", "endAngle", "fg", "bg"], // DRAWARC
      13: ["x", "y", "bx", "by", "wd", "fg", "bg"], // DRAWWIDELINE
      14: ["x", "y", "size", "fg", "bg", "txt"], // DRAWCENTRESTRING
      15: ["x", "y", "size", "fg", "bg", "txt"], // DRAWRIGHTSTRING
      16: ["x", "y", "size", "fg", "bg", "txt"], // DRAWSTRING
      17: ["x", "y", "size", "fg", "bg", "txt"], // PRINT
      18: ["x", "y", "center", "ms", "fs", "file"], // DRAWIMAGE
      19: ["x", "y", "fg"], // DRAWPIXEL
      20: ["x", "y", "h", "fg"], // DRAWFASTVLINE
      21: ["x", "y", "w", "fg"], // DRAWFASTHLINE
      22: ["x", "y", "w", "h", "fg", "bg", "align", "scroll", "txt"], // ARABICTEXT
      99: ["w", "h", "rotation"], // SCREEN_INFO
    };

    if (!keysMap[fn]) return null;
    let r = {};
    let lengthLeft = size - 3;
    for (let key of keysMap[fn]) {
      if (["txt", "file"].includes(key)) {
        r[key] = getByteValue(`s${lengthLeft}`);
      } else if (["rotation", "fs"].includes(key)) {
        lengthLeft -= 1;
        r[key] = getByteValue("int8");
        if (key === "fs") {
          r[key] = r[key] === 0 ? "SD" : "FS"; // 0 for SD, 1 for FS
        }
      } else {
        lengthLeft -= 2;
        r[key] = getByteValue("int16");
      }
    }
    return r;
  };

  let offset = 0;
  ctx.clearRect(0, 0, canvas.width, canvas.height);
  let screenText = []; // Collect all text rendered on screen

  while (offset < data.length) {
    ctx.beginPath();
    if (data[offset] !== 0xaa) {
      console.warn("Invalid header at offset", offset);
      break;
    }

    startData = offset + 1;
    let size = getByteValue("int8");
    let fn = getByteValue("int8");
    if (size < 3 || offset + size > data.length) break;
    offset += size;

    let input = byteToObject(fn, size);
    if (!input) continue;
    // reset to default before drawing again
    ctx.lineWidth = 1;
    ctx.fillStyle = "black";
    ctx.strokeStyle = "black";
    switch (fn) {
      case 99: // SCREEN_INFO
        canvas.width = input.w;
        canvas.height = input.h;
        break;
      case 0: // FILLSCREEN
        ctx.fillStyle = color565toCSS(input.fg);
        ctx.fillRect(0, 0, canvas.width, canvas.height);
        break;

      case 1: // DRAWRECT
        ctx.strokeStyle = color565toCSS(input.fg);
        ctx.strokeRect(input.x, input.y, input.w, input.h);
        break;

      case 2: // FILLRECT
        ctx.fillStyle = color565toCSS(input.fg);
        ctx.fillRect(input.x, input.y, input.w, input.h);
        break;

      case 3: // DRAWROUNDRECT
        ctx.strokeStyle = color565toCSS(input.fg);
        drawRoundRect(ctx, input, false);
        break;

      case 4: // FILLROUNDRECT
        ctx.fillStyle = color565toCSS(input.fg);
        drawRoundRect(ctx, input, true);
        break;

      case 5: // DRAWCIRCLE
        ctx.strokeStyle = color565toCSS(input.fg);
        ctx.arc(input.x, input.y, input.r, 0, Math.PI * 2);
        ctx.stroke();
        break;

      case 6: // FILLCIRCLE
        ctx.fillStyle = color565toCSS(input.fg);
        ctx.arc(input.x, input.y, input.r, 0, Math.PI * 2);
        ctx.fill();
        break;
      case 7: // DRAWTRIANGLE
        ctx.strokeStyle = color565toCSS(input.fg);
        ctx.beginPath();
        ctx.moveTo(input.x, input.y);
        ctx.lineTo(input.x2, input.y2);
        ctx.lineTo(input.x3, input.y3);
        ctx.closePath();
        ctx.stroke();
        break;

      case 8: // FILLTRIANGLE
        ctx.fillStyle = color565toCSS(input.fg);
        ctx.beginPath();
        ctx.moveTo(input.x, input.y);
        ctx.lineTo(input.x2, input.y2);
        ctx.lineTo(input.x3, input.y3);
        ctx.closePath();
        ctx.fill();
        break;
      case 9: // DRAWELLIPSE
        ctx.strokeStyle = color565toCSS(input.fg);
        ctx.beginPath();
        ctx.ellipse(input.x, input.y, input.rx, input.ry, 0, 0, Math.PI * 2);
        ctx.stroke();
        break;

      case 10: // FILLELLIPSE
        ctx.fillStyle = color565toCSS(input.fg);
        ctx.beginPath();
        ctx.ellipse(input.x, input.y, input.rx, input.ry, 0, 0, Math.PI * 2);
        ctx.fill();
        break;

      case 11: // DRAWLINE
        ctx.strokeStyle = color565toCSS(input.fg);
        ctx.moveTo(input.x, input.y);
        ctx.lineTo(input.x1, input.y1);
        ctx.stroke();
        break;

      case 12: // DRAWARC
        ctx.strokeStyle = color565toCSS(input.fg);
        ctx.lineWidth = input.r - input.ir || 1;
        const sa = ((input.startAngle + 90 || 0) * Math.PI) / 180;
        const ea = ((input.endAngle + 90 || 0) * Math.PI) / 180;
        const radius = (input.r + input.ir) / 2;
        ctx.beginPath();
        ctx.arc(input.x, input.y, radius, sa, ea);
        ctx.stroke();
        break;

      case 13: // DRAWWIDELINE
        ctx.strokeStyle = color565toCSS(input.fg);
        ctx.lineWidth = input.wd || 1;
        ctx.moveTo(input.x, input.y);
        ctx.lineTo(input.bx, input.by);
        ctx.stroke();
        break;

      case 14: // DRAWCENTRESTRING
      case 15: // DRAWRIGHTSTRING
      case 16: // DRAWSTRING
      case 17: // PRINT
        // This must be enhanced to make font width be multiple of 6px, the font used here is multiple of 4.5px,
        // "\n" are not treated, and long lines do not split into multi lines..
        if (input.bg == input.fg) {
          input.bg = 0;
        }
        ctx.fillStyle = color565toCSS(input.bg);

        input.txt = input.txt.replaceAll("\\n", ""); // remove new lines
        screenText.push(input.txt); // Collect text for WiFi detection

        var fw = input.size === 3 ? 13.5 : input.size === 2 ? 9 : 4.5;
        var o = 0;
        if (fn === 15) o = input.txt.length * fw;
        if (fn === 14) o = (input.txt.length * fw) / 2;
        // draw a rectangle at the text area, to avoid overlapping texts
        ctx.fillRect(
          input.x - o,
          input.y,
          input.txt.length * fw,
          input.size * 8,
        );

        ctx.fillStyle = color565toCSS(input.fg);
        ctx.font = `${input.size * 8}px monospace`;
        ctx.textBaseline = "top";
        ctx.textAlign = fn === 14 ? "center" : fn === 15 ? "right" : "left";
        ctx.fillText(input.txt, input.x, input.y);
        break;

      case 18: // DRAWIMAGE
        let url = `/file?fs=${input.fs}&name=${encodeURIComponent(input.file)}&action=image`;
        await drawImageCached(url, input);
        break;

      case 19: // DRAWPIXEL
        ctx.fillStyle = color565toCSS(input.fg);
        ctx.fillRect(input.x, input.y, 1, 1);
        break;
      case 20: // DRAWFASTVLINE
        ctx.fillStyle = color565toCSS(input.fg);
        ctx.fillRect(input.x, input.y, 1, input.h);
        break;

      case 21: // DRAWFASTHLINE
        ctx.fillStyle = color565toCSS(input.fg);
        ctx.fillRect(input.x, input.y, input.w, 1);
        break;
      case 22: { // Logical Unicode preview; the physical screen uses the embedded font.
        screenText.push(input.txt);
        const x = input.x > 32767 ? input.x - 65536 : input.x;
        const y = input.y > 32767 ? input.y - 65536 : input.y;
        ctx.save();
        ctx.beginPath(); ctx.rect(x, y, input.w, input.h); ctx.clip();
        ctx.fillStyle = color565toCSS(input.bg); ctx.fillRect(x,y,input.w,input.h);
        ctx.fillStyle = color565toCSS(input.fg);
        ctx.font = `${input.h}px Tahoma, Arial, sans-serif`;
        ctx.direction = "rtl"; ctx.textBaseline = "top";
        ctx.textAlign = input.align === 0 ? "right" : input.align === 1 ? "center" : "left";
        let anchor = input.align === 0 ? x + input.w : input.align === 1 ? x + input.w / 2 : x;
        if (input.scroll !== 65535) { ctx.textAlign = "left"; anchor = x - input.scroll; }
        ctx.fillText(input.txt, anchor, y);
        ctx.restore();
        break;
      }
    }
  }

  // Check if WiFi menu is present on screen and show/hide warning
  const wifiWarning = $("#wifi-warning");
  const allText = screenText.join(" ").toLowerCase();
  const isWiFiMenu =
    allText.includes("wifi") ||
    allText.includes("evil portal") ||
    allText.includes("deauth") ||
    allText.includes("handshake");

  if (isWiFiMenu) {
    wifiWarning.classList.remove("hidden");
  } else {
    wifiWarning.classList.add("hidden");
  }
}
function drawCanvasLoading() {
  if (loadingDrawn || !showNavigating) return;
  loadingDrawn = true;
  const canvas = $("#navigator-screen");
  const ctx = canvas.getContext("2d");
  const width = canvas.width;
  const height = canvas.height;

  // Draw semi-transparent black background
  ctx.save();
  ctx.globalAlpha = 0.8;
  ctx.fillStyle = "#000";
  ctx.fillRect(0, 0, width, height);
  ctx.globalAlpha = 1.0;

  // Draw "جارٍ التحميل" text in the center
  ctx.fillStyle = "#fff";
  ctx.font = "bold 14px 'DejaVu Sans Mono', Consolas, Menlo";
  ctx.textAlign = "center";
  ctx.textBaseline = "middle";
  ctx.fillText("جارٍ التنقل…", width / 2, height / 2);
  ctx.restore();
}

let oldTimerSession = sessionStorage.getItem("autoReload") || "0";
if (![...eConfigAutoReload.options].some((option) => option.value === oldTimerSession)) oldTimerSession = "0";
eConfigAutoReload.value = oldTimerSession;
sessionStorage.setItem("autoReload", oldTimerSession);
eConfigAutoReload.addEventListener("change", async (e) => {
  e.preventDefault();
  autoReloadScreen();
  sessionStorage.setItem("autoReload", eConfigAutoReload.value);
});

btnForceReload.addEventListener("click", async (e) => {
  e.preventDefault();
  drawCanvasLoading();
  await reloadScreen();
});

window.ondragenter = () => $(".upload-area").classList.remove("hidden");
$(".upload-area").ondragleave = () => $(".upload-area").classList.add("hidden");
$(".upload-area").ondragover = (e) => e.preventDefault();
$(".upload-area").ondrop = async (e) => {
  e.preventDefault();
  $(".upload-area").classList.add("hidden");
  const items = e.dataTransfer.items;
  if (!items || items.length === 0) return;
  if (Dialog.show("upload") === false) return;
  try {
    for (const item of items) {
      const entry = item.webkitGetAsEntry?.();
      if (entry) await appendDroppedFiles(entry);
    }
    if (!_runningUpload && _queueUpload.length) await uploadFile();
  } catch (error) {
    _queueUpload.length = 0;
    Dialog.hide();
    alert("تعذر قراءة الملفات المسحوبة: " + error.message);
  }
};

document.querySelectorAll(".inp-uploader").forEach((el) => {
  el.addEventListener("change", async (e) => {
    let files = Array.from(e.target.files || []);
    e.target.value = "";
    if (!files || files.length === 0) return;
    if (Dialog.show("upload") === false) return;

    appendFileToQueue(files);
    _queueUpload.push(...files);
    if (!_runningUpload) uploadFile();


  });
});

$(".container").addEventListener("click", async (e) => {
  let browseAction = e.target.closest(".act-browse");
  if (browseAction) {
    e.preventDefault();
    let drive =
      browseAction.getAttribute("data-drive") || currentDrive || "LittleFS";
    let path =
      browseAction.getAttribute("data-path") ||
      browseAction.closest("tr").getAttribute("data-path") ||
      "/";
    if (drive === currentDrive && path === currentPath) return;

    fetchFiles(drive, path);
    return;
  }

  let editFileAction = e.target.closest(".act-edit-file");
  if (editFileAction) {
    e.preventDefault();
    const file = editFileAction.closest("tr").getAttribute("data-file");
    if (file) await openEditor(file);
    return;
  }


  let oActionOInput = e.target.closest(".act-oinput");
  if (oActionOInput) {
    e.preventDefault();
    let action = oActionOInput.getAttribute("data-action");
    if (!action) return;

    let value = "",
      data = "";
    if (action.startsWith("rename")) {
      let row = oActionOInput.closest("tr");
      let filePath =
        row.getAttribute("data-file") || row.getAttribute("data-path");

      if (filePath != "") {
        value = filePath.substring(filePath.lastIndexOf("/") + 1);
        data = `${action}|${filePath}`;
      }
    } else if (action.startsWith("create")) {
      data = `${action}|${currentPath}`;
    } else {
      data = `${action}`;
    }
    Dialog.showOneInput(action, value, data);
    return;
  }

  let actDeleteFile = e.target.closest(".act-delete");
  if (actDeleteFile) {
    e.preventDefault();
    let file =
      actDeleteFile.closest(".file-row").getAttribute("data-file") ||
      actDeleteFile.closest(".file-row").getAttribute("data-path");
    if (!file) return;

    if (
      !confirm(
        `هل تريد حذف ${file}؟\n\nلا يمكن التراجع عن الحذف.`,
      )
    )
      return;

    Dialog.loading.show("جارٍ الحذف…");
    try {
      requireSuccess(await requestGet("/file", { fs: currentDrive, action: "delete", name: file }));
      await fetchSystemInfo();
      await fetchFiles(currentDrive, currentPath);
    } catch (error) {
      alert("تعذر حذف الملف: " + error.message);
    } finally {
      Dialog.loading.hide();
    }
    return;
  }


  let actPlay = e.target.closest(".act-play");
  if (actPlay) {
    e.preventDefault();
    let cmd = actPlay.getAttribute("data-cmd");
    if (!cmd) return;

    actPlay.blur();
    await runCommand(cmd);
    return;
  }
});

$(".dialog-background").addEventListener("click", async (e) => {
  if (e.target.matches(".act-dialog-close")) {
    e.preventDefault();
    Dialog.hide();
    return;
  }
});

$(".act-save-oinput-file").addEventListener("click", async (e) => {
  const button = e.currentTarget;
  if (button.disabled) return;
  const dialog = $(".dialog.oinput");
  const fileName = $("#oinput-input").value.trim();
  if (!fileName) return alert("أدخل اسم الملف.");
  const action = dialog.getAttribute("data-cache");
  if (!action) return alert("لم يحدد الإجراء.");
  const split = action.indexOf("|");
  const actionType = split < 0 ? action : action.slice(0, split);
  const path = split < 0 ? "" : action.slice(split + 1);
  if (actionType !== "serial" && /[\/\x00-\x1f]/.test(fileName)) return alert("اسم الملف غير صالح.");
  button.disabled = true;
  Dialog.loading.show("جارٍ تنفيذ العملية…");
  try {
    if (actionType.startsWith("rename")) {
      requireSuccess(await requestPost("/rename", { fs: currentDrive, filePath: path, fileName }));
    } else if (actionType === "createFolder" || actionType === "createFile") {
      requireSuccess(await requestGet("/file", { fs: currentDrive,
        action: actionType === "createFolder" ? "create" : "createfile",
        name: path.replace(/\/+$/, "") + "/" + fileName }));
    } else if (actionType === "serial") {
      if (!await runCommand(fileName)) return;
    }
    if (actionType !== "serial") await fetchFiles(currentDrive, currentPath);
    Dialog.hide();
  } catch (error) {
    alert("تعذر تنفيذ العملية: " + error.message);
  } finally {
    button.disabled = false;
    Dialog.loading.hide();
  }
});

$(".act-save-credential").addEventListener("click", async (e) => {
  const button = e.currentTarget;
  if (button.disabled) return;
  const username = $("#cred-username").value.trim();
  const password = $("#cred-password").value;
  if (!username || !password) return alert("أدخل اسم المستخدم وكلمة المرور.");
  button.disabled = true;
  Dialog.loading.show("جارٍ حفظ بيانات الدخول…");
  try {
    requireSuccess(await requestPost("/wifi", { usr: username, pwd: password }));
    $("#cred-password").value = "";
    alert("حُفظت بيانات الدخول.");
  } catch (error) {
    alert("تعذر حفظ بيانات الدخول: " + error.message);
  } finally {
    button.disabled = false;
    Dialog.loading.hide();
  }
});

$(".act-save-edit-file").addEventListener("click", async (e) => {
  await saveEditorFile();
});

const runEditorBtn = $(".act-run-edit-file");
runEditorBtn.addEventListener("click", async (e) => {
  await saveEditorFile(true);
  runEditorBtn.blur(); // remove focus
});

let showNavigating = localStorage.getItem("showNavigating") === "true";
updateShowHideNavigatingButton();
$(".act-hide-show-navigating").addEventListener("click", async (e) => {
  e.preventDefault();
  showNavigating = !showNavigating;
  localStorage.setItem("showNavigating", showNavigating);
  updateShowHideNavigatingButton();
});

function updateShowHideNavigatingButton() {
  document.querySelector(".act-hide-show-navigating").innerHTML =
    "طبقة حالة التنقل<br>" +
    (showNavigating ? "ظاهر" : "مخفي") +
    "<br>(اضغط للتبديل)";
}

let REBOOT_PENDING = false;
async function reconnectAfterReboot() {
  // Wait for the server to return instead of reloading into the middle of boot.
  for (let attempt = 0; attempt < 8; attempt++) {
    await new Promise((resolve) => setTimeout(resolve, 1000));
    const controller = new AbortController();
    const timeout = setTimeout(() => controller.abort(), 1200);
    try {
      const response = await fetch((IS_DEV ? "/bruce" : "") + "/systeminfo", {
        cache: "no-store", signal: controller.signal,
      });
      if (response.ok || response.status === 401) {
        location.reload();
        return;
      }
    } catch (_) {
      // A restarting device can temporarily refuse the connection.
    } finally {
      clearTimeout(timeout);
    }
  }
  REBOOT_PENDING = false;
  alert("لم يعد الاتصال بالجهاز بعد. تأكد من تشغيله ثم أعد تحميل الصفحة.");
}

$(".act-reboot").addEventListener("click", async (e) => {
  e.preventDefault();
  if (REBOOT_PENDING) return;
  if (!confirm("هل تريد إعادة تشغيل الجهاز؟")) return;
  REBOOT_PENDING = true;
  Dialog.loading.show("جارٍ إعادة التشغيل…");
  let reconnect = false;
  try {
    requireSuccess(await requestGet("/reboot"));
    reconnect = true;
  } catch (error) {
    reconnect = error.connection === true;
    if (!reconnect) alert("تعذر إعادة التشغيل: " + error.message);
  } finally {
    Dialog.loading.hide();
  }
  if (reconnect) void reconnectAfterReboot();
  else REBOOT_PENDING = false;
});

$(".navigator-canvas").addEventListener("click", async (e) => {
  let nav = e.target.matches(".nav") ? e.target : e.target.closest(".nav");
  if (nav === null) return;

  let direction = nav.getAttribute("data-direction");
  if (direction === "Menu") {
    direction = "Sel 500";
  }

  await runNavigation(direction.toLowerCase());
});

window.addEventListener("keydown", async (e) => {
  let key = e.key.toLowerCase();
  if ($(".dialog.editor:not(.hidden)")) {
    // means editor tab is open
    if ((e.ctrlKey || e.metaKey) && key === "s") {
      e.preventDefault();
      e.stopImmediatePropagation();

      await saveEditorFile();
    } else if (e.altKey && key === "enter") {
      e.preventDefault();
      e.stopImmediatePropagation();

      await saveEditorFile(true);
    }
  }

  if ($(".dialog.navigator:not(.hidden)")) {
    const map_navigator = {
      arrowup: "Up",
      arrowdown: "Down",
      arrowleft: "Prev",
      arrowright: "Next",
      enter: "Sel",
      backspace: "Esc",
      m: "Menu",
      pageup: "PrevPage",
      pagedown: "NextPage",
    };

    if (key === "r") {
      e.preventDefault();
      e.stopImmediatePropagation();
      reloadScreen();
      return;
    }

    if (key in map_navigator) {
      e.preventDefault();
      e.stopImmediatePropagation();
      $(
        `.navigator-canvas .nav[data-direction="${map_navigator[key]}"]`,
      ).click();
      return;
    }
  }

  if (key === "escape" && $(".dialog-background:not(.hidden)")) {
    let btnEscape = $(".dialog:not(.hidden) .act-escape");
    if (btnEscape) btnEscape.click();
    return;
  }
});

$(".file-content").addEventListener("keydown", function (e) {
  if (!$(".dialog.editor:not(.hidden)")) return;
  if (e.key === "Enter" && (e.altKey || e.ctrlKey || e.metaKey)) return;

  const textarea = this;
  const start = textarea.selectionStart;
  const end = textarea.selectionEnd;
  const TAB_SIZE = 2;
  const tabSpaces = " ".repeat(TAB_SIZE);

  const leadingSpacesRegex = /^ */;
  const closingCharRegex = /^[\}\)\]]/;

  const insertText = (text, newStart, newEnd, preserveSelection = true) => {
    textarea.setSelectionRange(start, end);
    document.execCommand("insertText", false, text);
    if (preserveSelection) {
      textarea.setSelectionRange(newStart, newEnd);
    } else {
      textarea.setSelectionRange(newStart, newStart);
    }
  };

  const getCurrentLine = (pos) => {
    const lineStart = textarea.value.lastIndexOf("\n", pos - 1) + 1;
    const lineEnd = textarea.value.indexOf("\n", pos);
    const line = textarea.value.slice(
      lineStart,
      lineEnd === -1 ? undefined : lineEnd,
    );
    return {
      line,
      lineStart,
      lineEnd: lineEnd === -1 ? textarea.value.length : lineEnd,
    };
  };

  const handleTab = (shift) => {
    if (start === end) {
      const { line, lineStart, lineEnd } = getCurrentLine(start);
      if (shift) {
        const remove = Math.min(
          line.match(leadingSpacesRegex)[0].length,
          TAB_SIZE,
        );
        textarea.setSelectionRange(lineStart, lineEnd);
        document.execCommand("insertText", false, line.slice(remove));
        textarea.setSelectionRange(start - remove, start - remove);
      } else {
        insertText(tabSpaces, start + TAB_SIZE, start + TAB_SIZE, false);
      }
      return;
    }

    // Expand selection to full first and last lines
    const { lineStart: firstLineStart } = getCurrentLine(start);
    const { lineEnd: lastLineEnd } = getCurrentLine(
      end === start ? end : end - 1,
    );

    const selectedFullText = textarea.value.slice(firstLineStart, lastLineEnd);
    const fullLines = selectedFullText.split("\n");

    let totalChange = 0;
    const newTextLines = fullLines.map((line, idx) => {
      const isLast = idx === fullLines.length - 1;
      const skipLast = isLast && /^\s*$/.test(line);

      if (skipLast) return line;

      const leadingSpaces = line.match(leadingSpacesRegex)[0].length;

      if (shift) {
        const remove = Math.min(leadingSpaces, TAB_SIZE);
        totalChange -= remove;
        return line.slice(remove);
      } else {
        const add = TAB_SIZE - (leadingSpaces % TAB_SIZE);
        totalChange += add;
        return " ".repeat(add) + line;
      }
    });

    // Replace the expanded selection using execCommand to preserve undo
    // This may become an issue when execCommand is removed since it's deprecated but only way to preserve undo for now
    textarea.setSelectionRange(firstLineStart, lastLineEnd);
    document.execCommand("insertText", false, newTextLines.join("\n"));
    textarea.setSelectionRange(
      firstLineStart,
      firstLineStart + newTextLines.join("\n").length,
    );
  };

  const handleEnter = () => {
    const { line } = getCurrentLine(start);
    const indentation = line.match(leadingSpacesRegex)[0] || "";

    const nextChar = start < textarea.value.length ? textarea.value[start] : "";
    const prevChar = start > 0 ? textarea.value[start - 1] : "";
    const pairs = { "{": "}", "(": ")", "[": "]" };

    if (pairs[prevChar] === nextChar) {
      const extraIndent = " ".repeat(TAB_SIZE);
      const insert = `\n${indentation + extraIndent}\n${indentation}`;
      insertText(
        insert,
        start + indentation.length + extraIndent.length + 1,
        start + indentation.length + extraIndent.length + 1,
      );
    } else {
      const closingLine = closingCharRegex.test(nextChar)
        ? "\n" + indentation
        : "";
      insertText(
        "\n" + indentation + closingLine,
        start + indentation.length + 1,
        start + indentation.length + 1,
      );
    }
  };

  const handleAutoPair = (key) => {
    const pairs = {
      "(": ")",
      "{": "}",
      "[": "]",
      '"': '"',
      "'": "'",
      "`": "`",
      "<": ">",
    };

    if (start === end) {
      // No selection - insert pair at cursor
      insertText(key + pairs[key], start + 1, start + 1, false);
    } else {
      // Has selection - wrap selected text with pair
      const selectedText = textarea.value.slice(start, end);
      const wrappedText = key + selectedText + pairs[key];
      insertText(wrappedText, start + 1, start + 1 + selectedText.length, true);
    }
  };

  const handleSkipCloser = () => {
    textarea.setSelectionRange(start + 1, start + 1);
  };

  const handleComment = (commentStr) => {
    const toggleComment = (line) => {
      const indentation = line.match(leadingSpacesRegex)[0] || "";
      const content = line.slice(indentation.length);

      if (content.startsWith(commentStr + " ")) {
        return {
          line: indentation + content.slice(commentStr.length + 1),
          offset: -(commentStr.length + 1),
        };
      } else if (content.startsWith(commentStr)) {
        return {
          line: indentation + content.slice(commentStr.length),
          offset: -commentStr.length,
        };
      } else {
        return {
          line: indentation + commentStr + " " + content,
          offset: commentStr.length + 1,
        };
      }
    };

    const isCommented = (line) => {
      const content = line.slice(
        (line.match(leadingSpacesRegex)[0] || "").length,
      );
      return (
        content.startsWith(commentStr + " ") || content.startsWith(commentStr)
      );
    };

    if (start === end) {
      // Single line - toggle comment
      const { line, lineStart, lineEnd } = getCurrentLine(start);
      const { line: newLine, offset: cursorOffset } = toggleComment(line);

      textarea.setSelectionRange(lineStart, lineEnd);
      document.execCommand("insertText", false, newLine);
      textarea.setSelectionRange(start + cursorOffset, start + cursorOffset);
      return;
    }

    // Multiple lines - toggle comment for all lines
    const { lineStart: firstLineStart } = getCurrentLine(start);
    const { lineEnd: lastLineEnd } = getCurrentLine(
      end === start ? end : end - 1,
    );
    const fullLines = textarea.value
      .slice(firstLineStart, lastLineEnd)
      .split("\n");

    // Find the minimum indentation level (excluding empty lines)
    const nonEmptyLines = fullLines.filter((line) => line.trim().length > 0);
    if (nonEmptyLines.length === 0) return;
    const minIndentation = Math.min(
      ...nonEmptyLines.map(
        (line) => (line.match(leadingSpacesRegex)[0] || "").length,
      ),
    );
    const commentIndent = " ".repeat(minIndentation);

    const allCommented = nonEmptyLines.every(isCommented);

    const newTextLines = fullLines.map((line, idx) => {
      const isLast = idx === fullLines.length - 1;
      const skipLast = isLast && /^\s*$/.test(line);

      if (skipLast || line.trim().length === 0) return line;

      const indentation = line.match(leadingSpacesRegex)[0] || "";
      const content = line.slice(indentation.length);

      if (allCommented) {
        // Remove comments
        if (content.startsWith(commentStr + " ")) {
          return indentation + content.slice(commentStr.length + 1);
        } else if (content.startsWith(commentStr)) {
          return indentation + content.slice(commentStr.length);
        }
        return line;
      } else {
        // Add comments at minimum indentation level
        return commentIndent + commentStr + " " + line.slice(minIndentation);
      }
    });

    textarea.setSelectionRange(firstLineStart, lastLineEnd);
    document.execCommand("insertText", false, newTextLines.join("\n"));
    textarea.setSelectionRange(
      firstLineStart,
      firstLineStart + newTextLines.join("\n").length,
    );
  };

  switch (e.key) {
    case "Tab":
      e.preventDefault();
      handleTab(e.shiftKey);
      return;
    case "Enter":
      e.preventDefault();
      handleEnter();
      return;
    case "/":
      if (e.ctrlKey || e.metaKey) {
        e.preventDefault();
        handleComment("//");
        return;
      }
      break;
    case "#":
      if (e.ctrlKey || e.metaKey) {
        e.preventDefault();
        handleComment("#");
        return;
      }
      break;
  }

  const nextChar = start < textarea.value.length ? textarea.value[start] : "";
  const closers = [")", "}", "]", ">", '"', "'", "`"];
  if (closers.includes(e.key) && nextChar === e.key) {
    e.preventDefault();
    handleSkipCloser();
    return;
  }

  const pairs = {
    "(": ")",
    "{": "}",
    "[": "]",
    '"': '"',
    "'": "'",
    "`": "`",
    "<": ">",
  };
  if (e.key in pairs) {
    e.preventDefault();
    handleAutoPair(e.key);
    return;
  }
});

$(".file-content").addEventListener("keyup", function (e) {
  if ($(".dialog.editor:not(.hidden)")) {
    $(".act-save-edit-file").disabled = EDITOR_SAVING || !isModified(e.target);
    // Update line numbers when content changes
    updateLineNumbers();
  }
});

$(".file-content").addEventListener("scroll", function (e) {
  if ($(".dialog.editor:not(.hidden)")) {
    // Sync scrolling between textarea and line numbers
    syncScrolling();
  }
});

$(".file-content").addEventListener("input", function (e) {
  if ($(".dialog.editor:not(.hidden)")) {
    $(".act-save-edit-file").disabled = EDITOR_SAVING || !isModified(e.target);
    updateLineNumbers();
  }
});

document.querySelectorAll(".oinput-text-submit").forEach((input) => {
  input.addEventListener("keydown", function (e) {
    if (e.key !== "Enter" || e.isComposing) return;
    e.preventDefault();
    const button = this.closest(".dialog")?.querySelector(".btn-default");
    if (button && !button.disabled) button.click();
  });
});

window.addEventListener("beforeunload", (event) => {
  if ($(".dialog.editor:not(.hidden)") && isModified($(".file-content"))) {
    event.preventDefault();
    event.returnValue = "";
  }
});

// Restore one coherent location; a rejected discard leaves the editor and URL intact.
window.addEventListener("popstate", async () => {
  const params = getURLParams();
  if (!canLeaveEditor()) {
    updateURL(currentDrive, currentPath, $(".editor-file-name").textContent);
    return;
  }
  // The confirmation above owns this transition; clear the old edit before showing another view.
  Dialog._bg(false);
  await fetchFiles(params.drive, params.path);
  if (params.editFile) await openEditor(params.editFile);
});

(async function () {
  await fetchSystemInfo();
  const params = getURLParams();
  await fetchFiles(params.drive, params.path);
  if (params.editFile) await openEditor(params.editFile);
})();
