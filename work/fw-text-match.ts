// fw-text-match.ts - find the native XMB's hard-coded UI strings that the firmware already has, so they
// can be read from dev_flash (Assets::text) instead of being our own wording.
//   bun work/fw-text-match.ts [--index out/fw-text/index.json] [--out out/fw-text/match.md] [--all]
// Literals: tr("..."), QObject::tr("..."), QStringLiteral("...") and plain "..." with a space or a capital,
// from native-xmb/src/*.cpp. A line that already calls .text( / firmwareText( / captionText( is reported as
// firmware-backed. Match classes: exact (whitespace, ™/® and a trailing full stop ignored), case-insensitive,
// near (word-set Jaccard >= 0.75 on strings of 3+ words). Output is a Markdown table under out/ (gitignored).
import {readdirSync} from 'node:fs';
const arg=(k:string,d:string)=>{const i=process.argv.indexOf(k);return i>0?process.argv[i+1]:d;};
type Row={container:string;key:string;text:string};
const index:Row[]=JSON.parse(await Bun.file(arg('--index','out/fw-text/index.json')).text());
const norm=(s:string)=>s.replace(/\\n|\n/g,' ').replace(/[™®]/g,'').replace(/\s+/g,' ').trim().replace(/[.。]$/,'');
const words=(s:string)=>new Set(norm(s).toLowerCase().replace(/%\d|%[a-z]|\[|\]/g,' ').split(/[^a-z0-9']+/).filter(Boolean));
const exact=new Map<string,Row[]>(),lower=new Map<string,Row[]>();
for(const r of index){const n=norm(r.text);if(!n)continue;(exact.get(n)??exact.set(n,[]).get(n)!).push(r);(lower.get(n.toLowerCase())??lower.set(n.toLowerCase(),[]).get(n.toLowerCase())!).push(r);}
const long=[...exact.entries()].filter(([n])=>n.split(' ').length>=2).map(([n,rs])=>({n,rs,w:words(n)}));
const src='native-xmb/src';
// --fuzzy <j>: also report word-set matches down to Jaccard j as 'loose' candidates for a human to judge.
const fuzzy=Number(arg('--fuzzy','1'));
type Hit={file:string;line:number;ours:string;kind:string;fw:Row[];backed:boolean};
const hits:Hit[]=[];let literals=0;
for(const f of readdirSync(src).filter(f=>f.endsWith('.cpp')).sort()) {
  const lines=(await Bun.file(`${src}/${f}`).text()).split(/\r?\n/);
  lines.forEach((line,i)=>{
    if(/^\s*\/\//.test(line)||/qInfo|qWarning|qDebug|qCritical|<<\s*"/.test(line))return;
    const backed=/\.text\(|firmwareText\(|captionText\(/.test(line);
    for(const m of line.matchAll(/"((?:[^"\\]|\\.){3,})"/g)) {
      const s=m[1];if(!/[A-Z]/.test(s)||!/[a-z]/.test(s)||/^[a-z_]+$/.test(s)||/[{}<>=]|^\w+:\/\/|\.(png|json|ini|exe|rco|qrc)$/i.test(s))continue;
      literals++;const n=norm(s);
      let fw=exact.get(n),kind='exact';
      if(!fw){fw=lower.get(n.toLowerCase());kind='case';}
      if(!fw&&n.split(' ').length>=3){const w=words(n);let best=0,bestRs:Row[]|undefined;
        for(const c of long){let inter=0;for(const x of w)if(c.w.has(x))inter++;const j=inter/(w.size+c.w.size-inter);if(j>best){best=j;bestRs=c.rs;}}
        if(best>=0.75){fw=bestRs;kind='near '+best.toFixed(2);}
        else if(best>=fuzzy&&fuzzy<0.75){fw=bestRs;kind='loose '+best.toFixed(2);}}
      if(fw)hits.push({file:f,line:i+1,ours:s,kind,fw,backed});
    }
  });
}
const todo=hits.filter(h=>!h.backed);
const esc=(s:string)=>s.replace(/\|/g,'\\|').replace(/\n/g,' / ');
let md=`# Firmware text matches\n\n${literals} UI-looking literals scanned; ${hits.length} match firmware text, ${hits.length-todo.length} already read from dev_flash, ${todo.length} still hard-coded.\n\n| where | kind | ours | firmware (container:key) | firmware text |\n|---|---|---|---|---|\n`;
for(const h of (process.argv.includes('--all')?hits:todo)){const r=h.fw.find(r=>r.key.startsWith('msg_'))??h.fw[0];md+=`| ${h.file}:${h.line} | ${h.kind} | ${esc(h.ours)} | ${r.container}:${r.key}${h.fw.length>1?` (+${h.fw.length-1})`:''} | ${esc(r.text)} |\n`;}
await Bun.write(arg('--out','out/fw-text/match.md'),md);
console.log(md.split('\n')[2]);
const by=new Map<string,number>();for(const h of todo)by.set(h.file,(by.get(h.file)??0)+1);console.log([...by].sort((a,b)=>b[1]-a[1]).map(([f,n])=>f+' '+n).join(', '));
const kinds=new Map<string,number>();for(const h of todo){const k=h.kind.split(' ')[0];kinds.set(k,(kinds.get(k)??0)+1);}console.log([...kinds]);
