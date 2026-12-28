// The four pages inside a room: ask, notes, quiz, leaderboard.
import { $, h, api, field, form, plural, sentence, session, toast, when } from "./ui.js";

const tabs = { ask: "Ask", notes: "Notes", quiz: "Quiz", leaderboard: "Leaderboard" };

export async function roomPage(box, roomId, tab, alive) {
  const { rooms } = await api("GET", "/rooms");
  const room = rooms.find((r) => r.roomId === roomId && r.member);
  if (!room) throw new Error("You are not in this room. Open Rooms and join it with its code.");
  if (!tabs[tab]) tab = "ask";

  const canDelete = room.ownerId === session.user.userId || session.user.role === "admin";
  const body = h("div", { class: "tab" }, h("p", { class: "meta" }, "Loading…"));
  box.replaceChildren(
    h("div", { class: "roomhead" },
      h("h1", {}, room.name),
      h("p", { class: "meta" }, plural(room.memberCount, "member"),
        room.joinCode && [". Join code: ", h("strong", { class: "code" }, room.joinCode)]),
      canDelete && deleteBox(room)),
    h("nav", { class: "tabs", "aria-label": "Room" }, Object.entries(tabs).map(([key, name]) =>
      h("a", { href: `#/room/${roomId}/${key}`, "aria-current": key === tab && "page" }, name))),
    body);
  await { ask: askTab, notes: notesTab, quiz: quizTab, leaderboard: boardTab }[tab](body, roomId, alive);
}

// Deleting a room cannot be undone, so the button asks once more first.
function deleteBox(room) {
  const box = h("div", { class: "deleteroom" });
  const closed = () => box.replaceChildren(h("button", { class: "danger", onclick: () => { open(); box.querySelector(".link").focus(); } }, "Delete room"));
  const open = () => box.replaceChildren(
    form({}, h("p", {}, `Delete ${room.name} and all its notes for ${plural(room.memberCount, "member")}? This cannot be undone.`),
      "Delete room", async () => {
        await api("DELETE", `/rooms/${room.roomId}`);
        location.hash = "#/rooms";
        toast(`Deleted ${room.name}.`);
      }),
    h("button", { class: "link", onclick: () => { closed(); box.querySelector("button").focus(); } }, "Keep the room"));
  closed();
  return box;
}

/* ---------- reading a passage ---------- */

const firstChunks = new Map();   // document id -> id of its first passage

async function firstChunkOf(doc) {
  if (!firstChunks.has(doc.docId))
    firstChunks.set(doc.docId, (await api("GET", `/docs/${doc.docId}/chunks/0`)).chunkId);
  return firstChunks.get(doc.docId);
}

async function openPassage(roomId, chunkId) {
  try {
    const { docs } = await api("GET", `/rooms/${roomId}/docs`);
    for (const doc of docs) {
      if (!doc.chunkCount) continue;
      const n = chunkId - await firstChunkOf(doc);
      if (n >= 0 && n < doc.chunkCount) return await readDoc(roomId, doc, n, true);
    }
    toast("That passage is no longer in this room's notes.");
  } catch (err) { toast(err.message); }
}

async function readDoc(roomId, doc, n, marked) {
  const reader = $("reader");
  const passage = await api("GET", `/docs/${doc.docId}/chunks/${n}`);
  const { related } = await api("GET", `/chunks/${passage.chunkId}/related?max=3`).catch(() => ({ related: [] }));
  const go = (to) => readDoc(roomId, doc, to).catch((err) => toast(err.message));
  reader.replaceChildren(
    h("div", { class: "readerhead" },
      h("h2", { tabindex: "-1" }, doc.title),
      h("button", { onclick: () => reader.close() }, "Close")),
    h("p", { class: "meta" }, `Passage ${n + 1} of ${doc.chunkCount}, uploaded by ${doc.owner}`),
    h("p", { class: "passage" }, marked ? h("mark", {}, passage.text) : passage.text),
    doc.chunkCount > 1 && h("div", { class: "pager" },
      h("button", { disabled: n === 0, onclick: () => go(n - 1) }, "Previous"),
      h("button", { disabled: n + 1 >= doc.chunkCount, onclick: () => go(n + 1) }, "Next")) || "",
    related.length ? h("section", {}, h("h3", {}, "Related passages"),
      h("ul", { class: "sources" }, related.map((s) => sourceItem(roomId, s, true)))) : "");
  if (!reader.open) reader.showModal();
  reader.scrollTop = 0;
  reader.querySelector("h2").focus();
}

function sourceItem(roomId, s, plain) {
  return h("li", {}, h("button", { class: "source", onclick: () => openPassage(roomId, s.chunkId) },
    h(plain ? "span" : "mark", {}, s.snippet.trim()),
    h("span", { class: "meta" }, s.title || s.topicPath || "Open passage")));
}

/* ---------- ask ---------- */

async function askTab(body, roomId) {
  const key = `chat-${session.user.userId}-${roomId}`;
  let turns = [];
  try { turns = JSON.parse(sessionStorage.getItem(key)) || []; } catch { /* start empty */ }

  const log = h("div", { class: "chat", role: "log", "aria-label": "Questions and answers" });
  const limit = h("p", { class: "meta" });
  const empty = h("p", { class: "empty" }, "Answers come only from the notes in this room, and each one shows the passages it used. ",
    h("a", { href: `#/room/${roomId}/notes` }, "See the notes"));

  const add = (turn) => {
    empty.remove();
    const answer = h("div", { class: "answer" });
    const item = h("article", {}, h("h2", { class: "question" }, turn.question), answer);
    log.append(item);
    const fill = (t) => answer.replaceChildren(
      h("p", {}, t.answer),
      t.sources.length ? h("h3", {}, "From the notes") : "",
      t.sources.length ? h("ul", { class: "sources" }, t.sources.map((s) => sourceItem(roomId, s))) : "");
    if (turn.answer) fill(turn);
    else answer.append(h("p", { class: "meta" }, "Reading the notes…"));
    return { item, fill };
  };

  const ask = form({ class: "askbar" },
    field("Ask about these notes", { name: "question", required: true, maxlength: 1000, autocomplete: "off", placeholder: "What is a deadlock?" }),
    "Ask", async (f) => {
      const question = f.question.value.trim();
      if (!question) return;
      const row = add({ question });
      row.item.scrollIntoView({ block: "nearest" });
      f.question.value = "";
      try {
        const reply = await api("POST", `/rooms/${roomId}/ask`, { question });
        const turn = { question, answer: reply.answer, sources: reply.sources };
        row.fill(turn);
        turns.push(turn);
        sessionStorage.setItem(key, JSON.stringify(turns.slice(-30)));
        limit.textContent = `${reply.limit.left} of ${plural(reply.limit.total, "question")} left`
          + (reply.limit.left === 0 ? `. You can ask again in ${plural(Math.max(1, Math.ceil(reply.limit.resetsIn / 60)), "minute")}.` : "");
      } catch (err) {
        row.item.remove();
        if (!turns.length) log.append(empty);
        if (!f.question.value) f.question.value = question;   // nothing typed is lost
        throw err.code === "rate_limited" ? new Error("You have used all your questions for now. Quizzes still work while you wait.") : err;
      } finally {
        f.question.focus();
      }
      row.item.scrollIntoView({ block: "nearest" });
    });

  log.append(empty);
  turns.forEach(add);
  body.replaceChildren(log, h("div", { class: "askbox" }, ask, limit));
  if (turns.length) log.lastElementChild.scrollIntoView({ block: "nearest" });
}

/* ---------- notes ---------- */

async function notesTab(body, roomId) {
  const list = h("div", {});
  let sort = "date";

  const load = async () => {
    const { docs } = await api("GET", `/rooms/${roomId}/docs?sort=${sort}`);
    list.replaceChildren(docs.length ? h("ul", { class: "rows" }, docs.map((d) => h("li", {},
      h("button", { class: "link name", onclick: () => readDoc(roomId, d, 0).catch((err) => toast(err.message)) }, d.title),
      h("span", { class: "meta" }, `${d.owner}, ${when(d.uploadedAt)}, ${Math.max(1, Math.round(d.sizeBytes / 1024))} KB`),
      (d.ownerId === session.user.userId || session.user.role === "admin") &&
        h("button", { class: "danger", onclick: () => remove(d) }, "Delete", h("span", { class: "sr" }, " " + d.title)))))
      : h("p", { class: "empty" }, "No notes yet. Upload a text file or paste your notes to get started."));
  };
  const remove = async (d) => {
    try {
      await api("DELETE", `/docs/${d.docId}`);
      await load();
      toast(`Deleted ${d.title}.`, "Undo", async () => {
        try { await api("POST", "/docs/undo-delete", {}); await load(); toast(`Restored ${d.title}.`); }
        catch (err) { toast(err.message); }
      });
    } catch (err) { toast(err.message); }
  };
  const upload = (title, text) => api("POST", `/rooms/${roomId}/docs`, { title, text });

  const fileForm = form({}, field("Text files", { name: "files", type: "file", accept: ".txt,.md", multiple: true, required: true }, "Files ending in .txt or .md"),
    "Upload files", async (f, el) => {
      const failed = [];
      let done = 0;
      for (const file of f.files.files) {
        try { await upload(file.name, await file.text()); done++; }
        catch (err) { failed.push(`${file.name}: ${err.message}`); }
      }
      el.reset();
      await load();
      if (done) toast(`Uploaded ${plural(done, "file")}.`);
      if (failed.length) throw new Error(failed.join(" "));
    });
  const pasteForm = form({}, [
    field("Title", { name: "title", required: true, maxlength: 59, autocomplete: "off" }),
    field("Notes", { name: "text", rows: 8, required: true }, "Leave an empty line between topics. Full sentences make better quiz questions."),
  ], "Add notes", async (f, el) => {
    const title = f.title.value.trim();
    await upload(/\.(txt|md)$/i.test(title) ? title : title + ".txt", f.text.value);
    el.reset();
    await load();
    toast("Notes added.");
  });

  await load();
  body.replaceChildren(h("div", { class: "split" },
    h("section", {},
      h("div", { class: "listhead" }, h("h2", {}, "Notes in this room"),
        h("label", {}, "Sort by ", h("select", { onchange: (e) => { sort = e.target.value; load().catch((err) => toast(err.message)); } },
          h("option", { value: "date" }, "date"), h("option", { value: "name" }, "name"), h("option", { value: "size" }, "size")))),
      list),
    h("aside", {}, h("h2", {}, "Add notes"), fileForm,
      h("details", {}, h("summary", {}, "Paste text instead"), pasteForm))));
}

/* ---------- quiz ---------- */

const openQuizzes = new Map();   // an unfinished quiz survives switching tabs

async function quizTab(body, roomId) {
  const key = `${session.user.userId}-${roomId}`;

  const start = async (count) => {
    try {
      const quiz = await api("POST", `/rooms/${roomId}/quiz`, { count });
      quiz.chosen = quiz.questions.map(() => null);
      openQuizzes.set(key, quiz);
      paper(quiz);
    } catch (err) {
      throw err.code === "no_material"
        ? new Error("There is not enough text to make a quiz. Add longer notes with full sentences.") : err;
    }
  };

  const setup = () => body.replaceChildren(h("div", { class: "narrow" },
    h("h2", {}, "Take a quiz"),
    h("p", {}, "Fill in the blanks from this room's notes. Topics you often get wrong come up more often."),
    form({ class: "inline" }, field("Number of questions", { name: "count", type: "number", min: 1, max: 20, value: 5, required: true }),
      "Start quiz", (f) => start(Number(f.count.value)))));

  const paper = (quiz) => {
    const left = h("p", { class: "meta", role: "status" });
    const count = () => {
      const n = quiz.chosen.filter((c) => c === null).length;
      left.textContent = n ? `${plural(n, "blank")} left. Empty blanks count as wrong.` : "Every blank is filled.";
    };
    const items = quiz.questions.map((q, i) => {
      const stem = h("legend", { class: "stem" });
      const draw = () => stem.replaceChildren(...sentence(q.stem, q.options[quiz.chosen[i]]));
      draw();
      return h("li", {}, h("fieldset", {}, stem, h("div", { class: "words" }, q.options.map((option, k) =>
        h("label", {}, h("input", { type: "radio", name: "q" + i, checked: quiz.chosen[i] === k,
          onchange: () => { quiz.chosen[i] = k; draw(); count(); } }), option)))));
    });
    count();
    body.replaceChildren(form({ class: "paperform" }, [h("h2", { class: "sr" }, "Quiz"), h("ol", { class: "paper" }, items), left],
      "Submit quiz", async () => {
        const graded = await api("POST", `/quiz/${quiz.quizId}/submit`, { answers: quiz.chosen });
        openQuizzes.delete(key);
        results(quiz, graded);
      }));
  };

  const results = (quiz, graded) => {
    const title = h("h2", { tabindex: "-1" }, `${graded.score} of ${graded.total} correct, ${plural(graded.points, "point")} earned`);
    const again = form({}, [], "Take another quiz", () => start(quiz.questions.length));
    body.replaceChildren(title,
      h("ol", { class: "paper marked" }, graded.results.map((r, i) => {
        const options = quiz.questions[i].options;
        return h("li", {},
          h("p", { class: "stem" }, sentence(r.stem, options[r.correctOption], r.correct ? "right" : "fixed")),
          h("p", { class: r.correct ? "right" : "wrong" }, r.correct ? "✓ Correct"
            : r.chosen === null ? "✗ You left this blank" : ["✗ You wrote ", h("s", {}, options[r.chosen])]),
          h("button", { class: "link", onclick: () => openPassage(roomId, r.chunkId) }, "Read the passage",
            h("span", { class: "sr" }, ` for question ${i + 1}`)));
      })),
      again, h("p", {}, h("a", { href: "#/progress" }, "See your progress")));
    title.focus();
    window.scrollTo(0, 0);
  };

  const unfinished = openQuizzes.get(key);
  if (unfinished) paper(unfinished); else setup();
}

/* ---------- leaderboard ---------- */

async function boardTab(body, roomId, alive) {
  const board = h("div", {});
  const feed = h("ul", { class: "log" });
  const quiet = h("p", { class: "empty" }, "Uploads and finished quizzes will appear here.");
  let last = 0;

  const loadBoard = async () => {
    const { players, me } = await api("GET", `/rooms/${roomId}/leaderboard?top=20`);
    const row = (p, mine) => h("tr", { class: mine && "me" },
      h("td", {}, p.rank), h("th", { scope: "row" }, p.username, mine && " (you)"), h("td", {}, p.score));
    const mine = (p) => p.userId === session.user.userId;
    board.replaceChildren(players.length ? h("table", {},
      h("thead", {}, h("tr", {}, ["Rank", "Student", "Points"].map((t) => h("th", { scope: "col" }, t)))),
      h("tbody", {}, players.map((p) => row(p, mine(p))),
        me && !players.some(mine) && row({ ...me, username: session.user.username }, true)))
      : h("p", { class: "empty" }, "Nobody has points yet. ", h("a", { href: `#/room/${roomId}/quiz` }, "Take the first quiz")));
  };
  const loadFeed = async () => {
    const news = await api("GET", `/rooms/${roomId}/feed?since=${last}`);
    last = news.last;
    for (const e of news.events) feed.prepend(h("li", {}, h("span", {}, h("strong", {}, e.user),
      e.type === "quiz" ? ` earned ${plural(e.value, "point")} in a quiz` : ` uploaded ${e.detail}`),
      h("span", { class: "meta" }, when(e.ts))));
    quiet.hidden = feed.children.length > 0;
    return news.events.length > 0;
  };

  await Promise.all([loadBoard(), loadFeed()]);
  body.replaceChildren(h("div", { class: "split" },
    h("section", {}, h("h2", {}, "Leaderboard"), board),
    h("section", {}, h("h2", {}, "Activity"), quiet, feed)));

  // Check for new activity every 10 seconds while this page is open.
  const timer = setInterval(async () => {
    if (!alive()) return clearInterval(timer);
    if (document.hidden) return;
    try { if (await loadFeed()) await loadBoard(); } catch { /* try again next time */ }
  }, 10000);
}
