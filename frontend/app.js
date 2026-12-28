// Pages: sign in, rooms, progress. The pages inside a room are in room.js.
import { $, h, api, field, form, plural, sentence, session, setSession, toast, when } from "./ui.js";
import { roomPage } from "./room.js";

/* ---------- sign in ---------- */

function demoQuestion() {
  const line = h("p", { class: "stem" });
  const reply = h("p", { class: "reply", role: "status" });
  const show = (word) => {
    line.replaceChildren(...sentence("A _____ follows the last in, first out rule.", word));
    reply.textContent = !word ? "Pick a word to fill the blank."
      : word === "stack" ? "Correct. The last plate you put on a pile is the first one you take off."
      : `Not quite. A ${word} removes ${word === "queue" ? "the oldest item first" : "the largest or smallest item first"}. Try another word.`;
  };
  show("");
  return h("section", { class: "demo", "aria-label": "Example question" },
    h("h1", {}, "Turn your notes into questions you can answer"),
    line,
    h("div", { class: "words" }, ["queue", "stack", "heap"].map((w) =>
      h("button", { type: "button", onclick: () => show(w) }, w))),
    reply,
    h("p", {}, "Upload your course notes, ask about them, and take quizzes that return to the topics you get wrong."));
}

async function signinPage(main) {
  let creating = false;
  const box = h("div", { class: "auth" });

  const login = async (username, password) => {
    setSession(await api("POST", "/auth/login", { username, password }));
    location.hash = "#/rooms";
  };
  const draw = (focus) => {
    box.replaceChildren(
      h("h2", {}, creating ? "Create an account" : "Sign in"),
      form({}, [
        field("Username", { name: "username", required: true, autocomplete: "username", autocapitalize: "none", minlength: creating && 3, maxlength: 31 },
          creating && "3 to 31 letters, digits, dots, dashes or underscores"),
        field("Password", { name: "password", type: "password", required: true, minlength: creating && 6, maxlength: 128,
          autocomplete: creating ? "new-password" : "current-password" }, creating && "At least 6 characters"),
      ], creating ? "Create account" : "Sign in", async (f) => {
        const name = f.username.value.trim();
        if (creating) await api("POST", "/auth/signup", { username: name, password: f.password.value });
        await login(name, f.password.value);
      }),
      h("p", {}, creating ? "Already have an account? " : "New here? ",
        h("button", { class: "link", onclick: () => { creating = !creating; draw(true); } },
          creating ? "Sign in" : "Create an account")));
    if (focus) box.querySelector("input").focus();
  };
  draw();
  main.replaceChildren(h("div", { class: "signin" }, demoQuestion(), box));
}

/* ---------- rooms ---------- */

async function roomsPage(main) {
  const list = h("div", { "aria-live": "polite" });
  let asked = 0;

  const joinForm = (room) => {
    const li = h("li", {}, h("strong", {}, room.name), h("span", { class: "meta" }, plural(room.memberCount, "member")));
    const open = h("button", {
      onclick: () => {
        open.replaceWith(form({ class: "inline" }, [
          field("Join code for " + room.name, { name: "code" + room.roomId, required: true, autocomplete: "off", autocapitalize: "characters" }),
        ], "Join room", async (f) => {
          await api("POST", `/rooms/${room.roomId}/join`, { code: f["code" + room.roomId].value.trim().toUpperCase() });
          location.hash = `#/room/${room.roomId}/ask`;
        }));
        li.querySelector("input").focus();
      },
    }, "Enter code", h("span", { class: "sr" }, " for " + room.name));
    li.append(open);
    return li;
  };

  const load = async (q) => {
    const mine = ++asked;
    const { rooms } = await api("GET", "/rooms?q=" + encodeURIComponent(q));
    if (mine !== asked) return;   // a newer search has already started
    const joined = rooms.filter((r) => r.member), others = rooms.filter((r) => !r.member);
    list.replaceChildren(
      h("h2", {}, "Your rooms"),
      joined.length ? h("ul", { class: "rows" }, joined.map((r) => h("li", {},
        h("a", { class: "name", href: `#/room/${r.roomId}/ask` }, r.name),
        h("span", { class: "meta" }, plural(r.memberCount, "member")))))
        : h("p", { class: "empty" }, q ? "None of your rooms start with that." : "You are not in a room yet. Create one, or join a classmate's room with its code."),
      others.length ? h("h2", {}, "Rooms you can join") : "",
      others.length ? h("ul", { class: "rows" }, others.map(joinForm)) : "");
  };

  let timer;
  const search = field("Find a room", { name: "q", type: "search", autocomplete: "off", oninput: (e) => {
    clearTimeout(timer);
    timer = setTimeout(() => load(e.target.value.trim()).catch((err) => toast(err.message)), 250);
  } }, "Type the start of its name");

  await load("");
  main.replaceChildren(
    h("h1", {}, "Rooms"),
    h("div", { class: "split" },
      h("div", {}, search, list),
      h("aside", {},
        h("h2", {}, "Create a room"),
        h("p", {}, "One room per course works well. Everyone in it shares the same notes."),
        form({}, field("Room name", { name: "name", required: true, minlength: 3, maxlength: 47, autocomplete: "off" }), "Create room", async (f) => {
          const made = await api("POST", "/rooms", { name: f.name.value.trim() });
          // The server shows a join code only once, so keep it in this browser.
          localStorage.setItem("code-" + made.roomId, made.joinCode);
          location.hash = `#/room/${made.roomId}/notes`;
          toast("Room created. Its join code is " + made.joinCode + ".");
        }))));
}

/* ---------- progress ---------- */

const actions = {
  upload: (e) => `Uploaded ${e.detail}`,
  question: (e) => `Asked “${e.detail}”`,
  quiz: (e) => `Finished a quiz for ${plural(e.value, "point")}`,
  delete: (e) => `Deleted ${e.detail}`,
  restore: (e) => `Restored ${e.detail}`,
};

async function progressPage(main) {
  const { rooms } = await api("GET", "/me/progress");
  main.replaceChildren(
    h("h1", {}, "Your progress"),
    rooms.length ? "" : h("p", { class: "empty" }, "Join a room and take a quiz to see your progress here. ",
      h("a", { href: "#/rooms" }, "Go to rooms")),
    ...rooms.map((r) => {
      const topics = r.mastery.filter((t) => t.attempts > 0).sort((a, b) => a.mastery - b.mastery);
      const recent = r.history.slice(-8).reverse();
      return h("section", { class: "course" },
        h("h2", {}, h("a", { href: `#/room/${r.roomId}/quiz` }, r.room)),
        h("p", { class: "meta" }, r.leaderboard.rank
          ? `${plural(r.leaderboard.points, "point")}, rank ${r.leaderboard.rank} in this room`
          : "No points in this room yet"),
        h("div", { class: "split" },
          h("div", {},
            h("h3", {}, "Topics, weakest first"),
            topics.length ? h("ul", { class: "topics" }, topics.map((t) => {
              const percent = Math.round(t.mastery * 100);
              return h("li", {},
                h("span", { class: "topic" }, t.path),
                h("span", {}, `${t.label[0].toUpperCase() + t.label.slice(1)}, ${percent}%`),
                h("span", { class: "bar", "aria-hidden": "true" }, h("span", { class: t.label, style: `width:${percent}%` })),
                h("span", { class: "meta" }, `${t.correct} of ${t.attempts} answers correct`));
            })) : h("p", { class: "empty" }, "Take a quiz in this room and your topics will appear here. ",
              h("a", { href: `#/room/${r.roomId}/quiz` }, "Take a quiz"))),
          h("div", {},
            h("h3", {}, "What you did"),
            recent.length ? h("ul", { class: "log" }, recent.map((e) => h("li", {},
              (actions[e.type] || (() => e.type))(e), h("span", { class: "meta" }, when(e.ts)))))
              : h("p", { class: "empty" }, "Nothing yet."))));
    }));
}

/* ---------- header and page switching ---------- */

function drawHeader(page) {
  const link = (href, text, on) => h("a", { href, "aria-current": on && "page" }, text);
  $("top").replaceChildren(
    h("a", { class: "brand", href: session.user ? "#/rooms" : "#/signin" }, "StudyRAG"),
    session.user ? h("nav", { "aria-label": "Main" },
      link("#/rooms", "Rooms", page === "rooms" || page === "room"),
      link("#/progress", "Progress", page === "progress"),
      h("span", { class: "who" }, session.user.username),
      h("button", { class: "link", onclick: async () => {
        await api("POST", "/auth/logout", {}).catch(() => {});
        setSession(null);
        sessionStorage.clear();
        location.hash = "#/signin";
      } }, "Sign out")) : "");
}

let current = 0, firstPage = true;

async function show() {
  const mine = ++current;
  $("reader").close();
  window.scrollTo(0, 0);
  let [, page, id, tab] = location.hash.split("/");
  if (!session.user) page = "signin";
  else if (!["rooms", "room", "progress"].includes(page)) page = "rooms";
  drawHeader(page);

  // Each page draws into its own box, so a slow old page can never replace a new one.
  const box = h("div", { class: "page" }, h("p", { class: "meta" }, "Loading…"));
  $("main").replaceChildren(box);
  const alive = () => mine === current;
  try {
    if (page === "signin") await signinPage(box);
    else if (page === "rooms") await roomsPage(box);
    else if (page === "progress") await progressPage(box);
    else await roomPage(box, Number(id), tab || "ask", alive);
  } catch (err) {
    if (alive()) box.replaceChildren(h("h1", {}, "This page did not load"), h("p", { class: "error", role: "alert" }, err.message),
      h("button", { class: "primary", onclick: show }, "Try again"));
  }
  if (!alive()) return;
  const title = box.querySelector("h1");
  document.title = title ? title.textContent + " | StudyRAG" : "StudyRAG";
  if (!firstPage && !box.contains(document.activeElement)) $("main").focus({ preventScroll: true });
  firstPage = false;
}

window.addEventListener("hashchange", () => { if (location.hash !== "#main") show(); });
document.querySelector(".skip").addEventListener("click", (e) => { e.preventDefault(); $("main").focus(); });
show();
