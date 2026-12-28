// Shared helpers: building elements, calling the server, small messages.
export const API = window.STUDYRAG_API || `http://${location.hostname || "localhost"}:8080`;

export const $ = (id) => document.getElementById(id);

// h("p", { class: "note" }, "text") builds an element. Text is never read as
// HTML, so notes and usernames cannot inject code into the page.
export function h(tag, props, ...kids) {
  const el = document.createElement(tag);
  for (const [key, value] of Object.entries(props || {})) {
    if (value === false || value == null) continue;
    if (key.startsWith("on")) el.addEventListener(key.slice(2), value);
    else if (key === "value") el.value = value;
    else el.setAttribute(key, value === true ? "" : value);
  }
  el.append(...kids.flat().filter((k) => k !== null && k !== undefined && k !== false));
  return el;
}

function readSession() {
  try { return JSON.parse(localStorage.getItem("session")); } catch { return null; }
}
export const session = { user: readSession() };

export function setSession(user) {
  session.user = user;
  if (user) localStorage.setItem("session", JSON.stringify(user));
  else localStorage.removeItem("session");
}

// Sends one request. Returns the JSON reply, or throws an Error with a message
// the student can read. Error.code holds the server's short error name.
export async function api(method, path, body) {
  const headers = {};
  if (session.user) headers.Authorization = "Bearer " + session.user.token;
  if (body) headers["Content-Type"] = "application/json";

  let res;
  try {
    res = await fetch(API + path, { method, headers, body: body && JSON.stringify(body) });
  } catch {
    throw new Error(`Cannot reach the server at ${API}. Check that studyrag_server is running.`);
  }
  const data = await res.json().catch(() => ({}));
  if (res.ok) return data;

  if (res.status === 401 && session.user) {
    setSession(null);
    toast("You were signed out. Sign in again to continue.");
    location.hash = "#/signin";
  }
  const text = data.message || `The server replied with error ${res.status}.`;
  const error = new Error(text[0].toUpperCase() + text.slice(1) + (/[.!?]$/.test(text) ? "" : "."));
  error.code = data.error;
  throw error;
}

let toastTimer;
export function toast(text, actionName, action) {
  const box = $("toast");
  clearTimeout(toastTimer);
  const hide = () => box.replaceChildren();
  box.replaceChildren(h("div", {}, text,
    action && h("button", { class: "link", onclick: () => { hide(); action(); } }, actionName)));
  toastTimer = setTimeout(hide, action ? 10000 : 5000);
}

// A form that disables its button while working and shows errors under itself.
export function form(props, fields, buttonText, onsubmit) {
  const error = h("p", { class: "error", role: "alert" });
  const button = h("button", { class: "primary" }, buttonText);
  return h("form", {
    ...props,
    onsubmit: async (e) => {
      e.preventDefault();
      if (button.disabled) return;
      error.textContent = "";
      button.disabled = true;
      try { await onsubmit(e.target.elements, e.target); }
      catch (err) { error.textContent = err.message; }
      button.disabled = false;
    },
  }, fields, button, error);
}

export function field(label, props, hint) {
  const id = "f-" + props.name;
  return h("div", { class: "field" },
    h("label", { for: id }, label),
    h(props.rows ? "textarea" : "input", { id, "aria-describedby": hint && id + "-hint", ...props }),
    hint && h("small", { id: id + "-hint" }, hint));
}

export const plural = (n, word) => `${n} ${word}${n === 1 ? "" : "s"}`;

export function when(seconds) {
  const minutes = Math.floor((Date.now() / 1000 - seconds) / 60);
  if (minutes < 1) return "just now";
  if (minutes < 60) return plural(minutes, "minute") + " ago";
  if (minutes < 1440) return plural(Math.floor(minutes / 60), "hour") + " ago";
  return new Date(seconds * 1000).toLocaleDateString(undefined, { day: "numeric", month: "short", year: "numeric" });
}

// Puts the chosen word on the blank line of a quiz sentence.
export function sentence(stem, word, state) {
  const slot = h("span", { class: "blank " + (state || "") }, word || h("span", { class: "sr" }, "blank"));
  const parts = stem.split(/_{3,}/);
  if (parts.length === 1) return [stem, " ", slot];
  return [parts[0], slot, parts.slice(1).join("_____")];
}
