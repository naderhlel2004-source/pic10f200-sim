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
  if (!res.ok) throw new Error(data.error || data.detail || `HTTP ${res.status}`);
  return data;
}

const show = (v) => (typeof v === "string" ? v : JSON.stringify(v));

export default function App() {
  const [source, setSource] = useState("; choisis un exemple ou ecris ton code\n");
  const [examples, setExamples] = useState([]);
  const [snap, setSnap] = useState(null);
  const [events, setEvents] = useState([]);
  const [diag, setDiag] = useState({ errors: [], warnings: [], raw: "" });
  const [msg, setMsg] = useState({ kind: "", text: "" });
  const [cycles, setCycles] = useState(200);
  const [busy, setBusy] = useState(false);
  const editorRef = useRef(null);
  const monacoRef = useRef(null);

  useEffect(() => {
    call("/api/examples")
      .then((d) => setExamples(d.examples))
      .catch((e) => setMsg({ kind: "err", text: "Serveur injoignable : " + e.message }));
  }, []);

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

  const loadExample = (name) => {
    if (!name) return;
    act(async () => {
      const d = await call(`/api/examples/${name}`);
      setSource(d.source);
      setMsg({ kind: "", text: `Exemple ${name} charge. Clique Assembler.` });
    });
  };

  const assemble = () => act(async () => {
    const d = await call("/api/assemble", { source });
    setDiag({ errors: d.errors, warnings: d.warnings, raw: d.raw });
    if (d.ok) {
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

  const st = snap?.state;

  return (
    <div className="app">
      <div className="col left">
        <section className="zone">
          <h2>1. Editeur assembleur</h2>
          <div className="toolbar">
            <select defaultValue="" onChange={(e) => loadExample(e.target.value)}>
              <option value="" disabled>Exemples...</option>
              {examples.map((n) => <option key={n} value={n}>{n}</option>)}
            </select>
            <button onClick={assemble} disabled={busy}>Assembler</button>
            <input type="number" min="1" value={cycles} onChange={(e) => setCycles(e.target.value)} title="cycles" />
            <button onClick={run} disabled={busy}>Lancer</button>
            <button onClick={step} disabled={busy}>Pas a pas</button>
            <button onClick={reset} disabled={busy}>Reset</button>
          </div>
          <div className="editor">
            <Editor
              height="100%" theme="vs-dark" language="plaintext"
              value={source} onChange={(v) => setSource(v ?? "")}
              onMount={(ed, monaco) => { editorRef.current = ed; monacoRef.current = monaco; }}
              options={{ minimap: { enabled: false }, fontSize: 14, scrollBeyondLastLine: false }}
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
        <section className="zone"><h2>4. Carte PIC10F200</h2><div className="placeholder">A venir : registres, flags, broches, pile.</div></section>
        <section className="zone"><h2>3 et 5. Chronogramme et chat</h2><div className="placeholder">A venir.</div></section>
      </div>
    </div>
  );
}
