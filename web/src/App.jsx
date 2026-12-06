import { useEffect, useRef, useState } from "react";
import Editor from "@monaco-editor/react";
import "./dashboard.css";

const API = "http://127.0.0.1:8000";

async function call(path, body) {
  const res = await fetch(API + path, {
    method: body === undefined ? "GET" : "POST",
    headers: { "Content-Type": "application/json" },
    body: body === undefined ? undefined : JSON.stringify(body),
  });
  const data = await res.json().catch(() => ({}));
  if (!res.ok) {
    const d = data.error || data.detail;
    throw new Error(
      typeof d === "string" ? d : d ? JSON.stringify(d) : `HTTP ${res.status}`
    );
  }
  return data;
}

const show = (v) => (typeof v === "string" ? v : JSON.stringify(v));
const parseByte = (v) => {
  if (typeof v === "number") return v;
  if (typeof v === "string") return parseInt(v, v.startsWith("0x") ? 16 : 10) || 0;
  return 0;
};
const hex2 = (n) => "0x" + (n & 0xff).toString(16).toUpperCase().padStart(2, "0");

function Chronogram({ trace, currentCycles }) {
  const edges = trace?.edges || [];
  const pins = [0, 1, 2, 3];
  const maxCyc = Math.max(
    Number(currentCycles) || 0,
    edges.length ? edges[edges.length - 1].cycle : 0,
    20
  );

  const W = 560;
  const H = 156;
  const leftPad = 42;
  const rightPad = 14;
  const plotW = W - leftPad - rightPad;
  const rowH = 32;
  const topPad = 12;
  const xOf = (c) => leftPad + (Math.min(c, maxCyc) / maxCyc) * plotW;

  const buildPath = (pin) => {
    const pinEdges = edges.filter((e) => e.pin === pin);
    let level = (parseByte(trace?.initial) >> pin) & 1;
    let x = leftPad;
    const yHigh = topPad + pin * rowH + 6;
    const yLow = topPad + pin * rowH + 22;
    let d = `M ${x.toFixed(1)} ${level ? yHigh : yLow}`;

    for (const e of pinEdges) {
      const nx = xOf(e.cycle);
      const nextLevel = e.level ? 1 : 0;
      const curY = level ? yHigh : yLow;
      const nxtY = nextLevel ? yHigh : yLow;
      d += ` L ${nx.toFixed(1)} ${curY} L ${nx.toFixed(1)} ${nxtY}`;
      level = nextLevel;
      x = nx;
    }
    const endY = level ? yHigh : yLow;
    d += ` L ${(leftPad + plotW).toFixed(1)} ${endY}`;
    return d;
  };

  const ticks = [0, 0.25, 0.5, 0.75, 1].map((r) => Math.round(r * maxCyc));

  return (
    <div className="chrono-wrap">
      <div className="chrono-meta mono">
        <span>Fronts : {edges.length}</span>
        {trace?.dropped > 0 && (
          <span className="msg-warn">⚠ trace pleine ({trace.dropped} fronts perdus)</span>
        )}
        <span>Fenêtre : 0 → {maxCyc} cycles</span>
      </div>
      <svg viewBox={`0 0 ${W} ${H}`} className="chrono-svg">
        {ticks.map((t, idx) => {
          const x = xOf(t);
          return (
            <g key={idx}>
              <line x1={x} y1={topPad} x2={x} y2={topPad + 4 * rowH} stroke="#283142" strokeDasharray="2 2" />
              <text x={x} y={H - 4} textAnchor="middle" fill="#7c8ea8" fontSize="9" fontFamily="monospace">
                {t}
              </text>
            </g>
          );
        })}
        {pins.map((pin) => (
          <g key={pin}>
            <line
              x1={leftPad}
              y1={topPad + pin * rowH + 22}
              x2={leftPad + plotW}
              y2={topPad + pin * rowH + 22}
              stroke="#202736"
            />
            <text
              x={8}
              y={topPad + pin * rowH + 18}
              fill={pin === 3 ? "#e6c07b" : "#8fa3bf"}
              fontSize="11"
              fontFamily="monospace"
            >
              GP{pin}
            </text>
            <path d={buildPath(pin)} fill="none" stroke={pin === 3 ? "#e6c07b" : "#5ccfe6"} strokeWidth="1.8" />
          </g>
        ))}
      </svg>
    </div>
  );
}

function PicCard({ st, onTogglePin, busy }) {
  if (!st) {
    return <div className="placeholder">Assemble ou charge un programme pour inspecter le PIC10F200.</div>;
  }

  const statusVal = parseByte(st.status);
  const gpioVal = parseByte(st.gpio_pins ?? st.gpio);
  const trisVal = parseByte(st.tris ?? 0x0f);
  const flags = [
    { name: "GPWUF", bit: (statusVal >> 7) & 1 },
    { name: "TO", bit: (statusVal >> 4) & 1 },
    { name: "PD", bit: (statusVal >> 3) & 1 },
    { name: "Z", bit: (statusVal >> 2) & 1 },
    { name: "DC", bit: (statusVal >> 1) & 1 },
    { name: "C", bit: statusVal & 1 },
  ];

  const stack = Array.isArray(st.stack) ? st.stack : [];
  const ram = Array.isArray(st.ram) ? st.ram : [];

  return (
    <div className="pic-card">
      <div className="pic-grid">
        <div className="pic-box">
          <h3>Registres</h3>
          <div className="kv mono">
            <span>PC</span><span>{show(st.pc)}</span>
            <span>W</span><span>{show(st.w)}</span>
            <span>STATUS</span><span>{show(st.status)}</span>
            <span>FSR</span><span>{show(st.fsr ?? "0x00")}</span>
            <span>TMR0</span><span>{show(st.tmr0 ?? "0x00")}</span>
            <span>OPTION</span><span>{show(st.option ?? "0xFF")}</span>
            <span>TRIS</span><span>{hex2(trisVal)}</span>
            <span>GPIO</span><span>{hex2(gpioVal)}</span>
          </div>
        </div>

        <div className="pic-box">
          <h3>Flags STATUS</h3>
          <div className="flags-row mono">
            {flags.map((f) => (
              <div key={f.name} className={`flag-pill ${f.bit ? "on" : ""}`}>
                <span>{f.name}</span>
                <strong>{f.bit}</strong>
              </div>
            ))}
          </div>

          <h3>Pile matérielle (2 niveaux)</h3>
          <div className="stack-row mono">
            {[0, 1].map((lvl) => (
              <div key={lvl} className="stack-slot">
                <span>Niv {lvl}</span>
                <strong>{stack[lvl] !== undefined ? show(stack[lvl]) : "vide"}</strong>
              </div>
            ))}
          </div>
        </div>
      </div>

      <div className="pic-box">
        <h3>Broches GP0–GP3 (cliquer pour forcer 0 / 1 / libre)</h3>
        <div className="pins-row mono">
          {[0, 1, 2, 3].map((pin) => {
            const isInput = pin === 3 || ((trisVal >> pin) & 1) === 1;
            const val = (gpioVal >> pin) & 1;
            const forced = Array.isArray(st.forced) ? st.forced[pin] : -1;
            return (
              <button
                key={pin}
                type="button"
                className={`pin-btn ${val ? "high" : "low"} ${forced !== -1 ? "forced" : ""}`}
                disabled={busy || (!isInput && forced === -1)}
                onClick={() => onTogglePin(pin, forced)}
                title={
                  pin === 3 ? "GP3 (entrée seule)"
                  : isInput ? "Entrée (TRIS=1) : clic = 1 → 0 → libre"
                  : "Sortie (TRIS=0) : forçage sans effet tant que la broche est en sortie"
                }
              >
                <span className="pin-name">
                  GP{pin} {pin === 3 ? "(IN)" : isInput ? "(I)" : "(O)"}
                  {forced !== -1 ? " 🔒" : ""}
                </span>
                <span className="pin-val">{val}</span>
              </button>
            );
          })}
        </div>
      </div>

      {ram.length > 0 && (
        <div className="pic-box">
          <h3>RAM (0x10–0x1F)</h3>
          <div className="ram-grid mono">
            {ram.slice(0, 16).map((val, idx) => (
              <div key={idx} className="ram-cell">
                <span>0x{(0x10 + idx).toString(16).toUpperCase()}</span>
                <strong>{typeof val === "number" ? hex2(val) : show(val)}</strong>
              </div>
            ))}
          </div>
        </div>
      )}
    </div>
  );
}

const INITIAL_SOURCE = "; choisis un exemple ou ecris ton code\n";

export default function App() {
  const [source, setSource] = useState(INITIAL_SOURCE);
  const [examples, setExamples] = useState([]);
  const [snap, setSnap] = useState(null);
  const [events, setEvents] = useState([]);
  const [diag, setDiag] = useState({ errors: [], warnings: [], raw: "" });
  const [msg, setMsg] = useState({ kind: "", text: "" });
  const [cycles, setCycles] = useState(200);
  const [busy, setBusy] = useState(false);

  const [tab, setTab] = useState("chrono");
  const [chatInput, setChatInput] = useState("");
  const [chatLog, setChatLog] = useState([
    { role: "bot", text: "Pose une question sur le programme, demande un débogage ou fais générer du code PIC10F200." },
  ]);
  const [chatBusy, setChatBusy] = useState(false);
  const [pending, setPending] = useState(null);

  const editorRef = useRef(null);
  const monacoRef = useRef(null);
  const chatEndRef = useRef(null);
  const sourceRef = useRef(INITIAL_SOURCE);
  const baselineRef = useRef(INITIAL_SOURCE);
  const answeredRef = useRef(0);

  useEffect(() => {
    call("/api/examples")
      .then((d) => setExamples(d.examples))
      .catch((e) => setMsg({ kind: "err", text: "Serveur injoignable : " + e.message }));
    call("/api/state")
      .then((d) => apply(d))
      .catch(() => {});
  }, []);

  useEffect(() => {
    chatEndRef.current?.scrollIntoView({ behavior: "smooth" });
  }, [chatLog, tab]);

  useEffect(() => {
    const ed = editorRef.current, monaco = monacoRef.current;
    if (!ed || !monaco) return;
    const model = ed.getModel();
    const max = model.getLineCount();
    const mk = (d, severity) => {
      const line = Math.min(Math.max(d.line, 1), max);
      return {
        severity, message: `[${d.code}] ${d.text}`,
        startLineNumber: line, endLineNumber: line,
        startColumn: 1, endColumn: model.getLineMaxColumn(line),
      };
    };
    monaco.editor.setModelMarkers(model, "gpasm", [
      ...diag.errors.map((d) => mk(d, monaco.MarkerSeverity.Error)),
      ...diag.warnings.map((d) => mk(d, monaco.MarkerSeverity.Warning)),
    ]);
  }, [diag]);

  useEffect(() => {
    const timer = setInterval(() => {
      call("/api/chat/pending")
        .then((d) => {
          const cur = d.pending;
          setPending(cur && cur.id !== answeredRef.current ? cur : null);
        })
        .catch(() => {});
    }, 700);
    return () => clearInterval(timer);
  }, []);

  const answerPending = async (approve) => {
    if (!pending) return;
    const id = pending.id;
    answeredRef.current = id;
    setPending(null);
    await call("/api/chat/confirm", { id, approve }).catch(() => {});
  };

  const apply = (d) => {
    setSnap({ state: d.state, trace: d.trace, next: d.next });
    if (d.events && d.events.length) setEvents((prev) => [...prev, ...d.events]);
  };

  const act = async (fn) => {
    setBusy(true);
    try { await fn(); }
    catch (e) { setMsg({ kind: "err", text: e.message }); }
    finally { setBusy(false); }
  };

  const setEditor = (text) => {
    sourceRef.current = text;
    baselineRef.current = text;
    setSource(text);
  };

  const loadExample = (name) => {
    if (!name) return;
    act(async () => {
      const d = await call(`/api/examples/${name}`);
      sourceRef.current = d.source;
      setSource(d.source);
      setMsg({ kind: "", text: `Exemple ${name} charge. Clique Assembler.` });
    });
  };

  const assemble = () => act(async () => {
    const d = await call("/api/assemble", { source });
    setDiag({ errors: d.errors, warnings: d.warnings, raw: d.raw });
    if (d.ok) {
      baselineRef.current = source;
      setEvents([]);
      apply(d);
      setMsg({ kind: "ok", text: "Assemblage OK, programme charge." });
    } else {
      setMsg({ kind: "err", text: `${d.errors.length} erreur(s) d'assemblage.` });
    }
  });

  const run = () => act(async () => {
    const d = await call("/api/run", { cycles: Number(cycles) || 200 });
    apply(d);
    setMsg({ kind: "ok", text: `Execution terminee (${d.stop}).` });
  });

  const step = () => act(async () => {
    const d = await call("/api/step", { n: 1 });
    apply(d);
    setMsg({ kind: "ok", text: `Pas a pas : ${d.cycles_used} cycle(s).` });
  });

  const reset = () => act(async () => {
    const d = await call("/api/reset", {});
    setEvents([]);
    apply(d);
    setMsg({ kind: "ok", text: "Reset effectue." });
  });

  const togglePin = (pin, forced) => act(async () => {
    const nextLevel = forced === -1 ? 1 : forced === 1 ? 0 : -1;
    const d = await call("/api/pin", { pin, level: nextLevel });
    apply(d);
    setMsg({
      kind: "ok",
      text: nextLevel === -1 ? `GP${pin} libéré.` : `GP${pin} forcé à ${nextLevel}.`,
    });
  });

  const sendChat = async (e) => {
    e.preventDefault();
    const text = chatInput.trim();
    if (!text || chatBusy) return;
    setChatInput("");
    setChatLog((prev) => [...prev, { role: "user", text }]);
    setChatBusy(true);
    try {
      const d = await call("/api/chat", { message: text });
      setChatLog((prev) => [...prev, { role: "bot", text: d.reply }]);
      apply(d);
      if (d.source) {
        if (d.source === sourceRef.current) {
          baselineRef.current = d.source;            
        } else if (
          sourceRef.current === baselineRef.current ||
          window.confirm("L'éditeur contient du code non assemblé. Le remplacer par le code de l'agent ?")
        ) {
          setEditor(d.source);
          setDiag({ errors: [], warnings: [], raw: "" });
          setMsg({ kind: "ok", text: "Code de l'agent chargé dans l'éditeur (déjà actif dans le simulateur)." });
        } else {
          setMsg({ kind: "err", text: "Code de l'agent non copié : le simulateur exécute son programme, pas celui de l'éditeur. Clique Assembler pour recharger le tien." });
        }
      }
    } catch (err) {
      setChatLog((prev) => [...prev, { role: "err", text: `Erreur : ${err.message}` }]);
    } finally {
      setChatBusy(false);
    }
  };

  const resetChat = async () => {
    await call("/api/chat/reset", {}).catch(() => {});
    setChatLog([{ role: "bot", text: "Session IA réinitialisée." }]);
  };
  const locked = busy || chatBusy;
  const st = snap?.state;
  const clearMarkers = () => {
    const ed = editorRef.current, monaco = monacoRef.current;
    if (ed && monaco) monaco.editor.setModelMarkers(ed.getModel(), "gpasm", []);
  };

  return (
    <div className="app">
      <div className="col left">
        <section className="zone">
          <h2>1. Editeur assembleur</h2>
          <div className="toolbar">
            <select value="" onChange={(e) => loadExample(e.target.value)}>
              <option value="" disabled>Exemples...</option>
              {examples.map((n) => <option key={n} value={n}>{n}</option>)}
            </select>
            <button onClick={assemble} disabled={locked}>Assembler</button>
            {source !== baselineRef.current && (
              <span className="msg-warn mono" title="Le simulateur exécute encore la version précédente">● non assemblé</span>
            )}
            <input type="number" min="1" value={cycles} onChange={(e) => setCycles(e.target.value)} title="cycles" />
            <button onClick={run} disabled={locked}>Lancer</button>
            <button onClick={step} disabled={locked}>Pas a pas</button>
            <button onClick={reset} disabled={locked}>Reset</button>
          </div>
          <div className="editor">
            <Editor
              height="100%" theme="vs-dark" language="plaintext"
              value={source}
              onChange={(v) => { sourceRef.current = v ?? ""; setSource(v ?? ""); clearMarkers(); }}
              onMount={(ed, monaco) => { editorRef.current = ed; monacoRef.current = monaco; }}
              options={{ minimap: { enabled: false }, fontSize: 14, scrollBeyondLastLine: false, automaticLayout: true }}
            />
          </div>
        </section>

        <section className="zone">
          <h2>2. Sortie</h2>
          <div className="out">
            {msg.text && <div className={msg.kind ? `msg-${msg.kind}` : ""}>{msg.text}</div>}
            {diag.errors.map((d, i) => (
              <div key={"e" + i} className="msg-err mono">ligne {d.line} [{d.code}] {d.text}</div>
            ))}
            {diag.warnings.map((d, i) => (
              <div key={"w" + i} className="msg-warn mono">ligne {d.line} [{d.code}] {d.text}</div>
            ))}
            {!diag.errors.length && diag.raw && msg.kind === "err" && <pre className="mono">{diag.raw}</pre>}
            {st && (
              <>
                <h3>Etat</h3>
                <div className="kv mono">
                  <span>cycles</span><span>{show(st.cycles)}</span>
                  <span>pc</span><span>{show(st.pc)}</span>
                  <span>w</span><span>{show(st.w)}</span>
                  <span>status</span><span>{show(st.status)}</span>
                  <span>gpio_pins</span><span>{show(st.gpio_pins)}</span>
                </div>
                <h3>Instruction suivante</h3>
                <div className="mono">{snap.next ? show(snap.next) : "-"}</div>
              </>
            )}
            <h3>Evenements ({events.length})</h3>
            {events.length === 0 && <div className="mono">aucun</div>}
            {events.map((e, i) => <div key={i} className="mono">{show(e)}</div>)}
          </div>
        </section>
      </div>

      <div className="col right">
        <section className="zone">
          <h2>3. Carte PIC10F200</h2>
          <div className="zone-body">
            <PicCard st={st} onTogglePin={togglePin} busy={locked} />
          </div>
        </section>

        <section className="zone">
          <div className="zone-header-tabs">
            <h2>4. Chronogramme et assistant IA</h2>
            <div className="tabs">
              <button
                type="button"
                className={tab === "chrono" ? "active" : ""}
                onClick={() => setTab("chrono")}
              >
                Chronogramme
              </button>
              <button
                type="button"
                className={tab === "chat" ? "active" : ""}
                onClick={() => setTab("chat")}
              >
                Assistant IA
              </button>
            </div>
          </div>

          {tab === "chrono" ? (
            <div className="zone-body">
              <Chronogram trace={snap?.trace} currentCycles={st?.cycles} />
            </div>
          ) : (
            <div className="chat-panel">
              <div className="chat-messages">
                {chatLog.map((m, i) => (
                  <div key={i} className={`chat-msg ${m.role}`}>
                    <pre>{m.text}</pre>
                  </div>
                ))}
                {chatBusy && <div className="chat-msg bot">Réflexion / appel des outils...</div>}
                <div ref={chatEndRef} />
              </div>
              <form className="chat-form" onSubmit={sendChat}>
                <input
                  type="text"
                  value={chatInput}
                  onChange={(e) => setChatInput(e.target.value)}
                  placeholder="Ex: Explique ce programme ou fais clignoter GP0..."
                  disabled={chatBusy}
                />
                <button type="submit" disabled={chatBusy || !chatInput.trim()}>Envoyer</button>
                <button type="button" onClick={resetChat} disabled={chatBusy} title="Nouvelle conversation">
                  Reset
                </button>
              </form>
            </div>
          )}
        </section>
      </div>

      {pending && (
        <div className="modal-backdrop">
          <div className="modal">
            <h3>L'assistant IA demande une autorisation</h3>
            <pre className="modal-body mono">{pending.question}</pre>
            <div className="modal-actions">
              <button type="button" onClick={() => answerPending(false)}>Refuser</button>
              <button type="button" className="primary" onClick={() => answerPending(true)}>Autoriser</button>
            </div>
          </div>
        </div>
      )}
    </div>
  );
}