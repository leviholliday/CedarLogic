// node web.mjs <site checkout> <files dir>
import { createRequire } from "node:module"; import { readFileSync, readdirSync, writeFileSync } from "node:fs";
const [site, dir, out] = process.argv.slice(2); const require = createRequire(site + "/scripts/x.mjs");
const { loadEngine } = await import(site + "/scripts/engine_node.mjs");
for (const f of ["draw-codec","cdl-export","sim-files"]) require(site + "/public/assets/js/" + f + ".js");
const { defs } = await loadEngine(); const n = (t, re) => (t.match(re) || []).length;
const go = f => { const t = readFileSync(dir + "/" + f, "latin1"); const d = globalThis.clFromCdl(t, defs); const s = globalThis.clToCdlV3(d, defs); writeFileSync(out + "/web-" + f, s); return [t, d, s]; };
const strip = s => s.replace(/\s*\(gparam "COLOR" ".*"\)(?=\)*\n)/g, "");
const base = {};
for (const f of ["plain.cdl", "xml-plain.cdl"]) { try { base[f] = go(f)[2]; } catch (e) { console.log(f, e.message); } }
for (const f of readdirSync(dir).filter(x => x.endsWith(".cdl"))) { try { const [t, d, s] = go(f), b = base[f.startsWith("xml") ? "xml-plain.cdl" : "plain.cdl"];
  console.log(f.padEnd(20), "opens;", "circuit", strip(s) === strip(b) ? "same" : "DIFFERENT", "; COLOR", n(t, /COLOR /g) + n(t, /"COLOR"/g), "->", n(s, /"COLOR"/g), "; wire", n(t, /[(<](wire)?color/g), "->", n(s, /\((wire)?color/g)); } catch (e) { console.log(f.padEnd(20), "REFUSED", e.message); } }
process.exit(0);
